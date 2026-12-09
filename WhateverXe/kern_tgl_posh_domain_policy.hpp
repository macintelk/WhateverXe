//
//  kern_tgl_posh_domain_policy.hpp
//  WhateverXe
//
//  Opt-in policies for preventing post-reset GPU slowdown on TGL/ADL-S
//  (AppleIntelTGLGraphics 16.0.32):
//   1. -wex-tgl-no-posh: disable POSH/POCS pairing on runtime graphics contexts
//      (0xB0BC0 0x1C -> 0x0C, leaving startup/golden 0xB09A4 intact) and repair
//      restored LRC POSH fields (CTX_CTRL bit 4, POSH_LRCA) on init & beginReset.
//   2. -wex-tgl-domain-restore: snapshot render-domain registers cleared by
//      GDRST mask 2 (0x2050 RING_PSMI_CTL, 0x2054 RING_MAX_IDLE, 0x20B4 RCS EMR,
//      plus CCS counterparts when CCS is enabled) after boot init and restore
//      them before context replay after a render-domain reset.
//

#ifndef kern_tgl_posh_domain_policy_hpp
#define kern_tgl_posh_domain_policy_hpp

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace TGLPOSHOff {

constexpr size_t QueueCopyOffset     = 0xB0BC0;
constexpr size_t InitCopyOffset      = 0xB09A4;
constexpr size_t QueueLoadOffset     = 0x2FD76;
constexpr size_t InitLoadOffsets[2]  = {0x25D95, 0x25DB9};
constexpr size_t MinImageSize        = 0xB0BD0;

inline constexpr uint8_t BeforeBytes[12] {0, 0, 0x1C, 0, 0, 0, 0, 0, 0, 0, 0, 0};
inline constexpr uint8_t AfterBytes[12]  {0, 0, 0x0C, 0, 0, 0, 0, 0, 0, 0, 0, 0};

constexpr unsigned EngineOffset      = 0x6C;
constexpr unsigned FlagsOffset       = 0x6E;
constexpr uint8_t  POSHFlag          = 0x10;
constexpr uint64_t MinLRCSize        = 0x2000;
constexpr uint32_t ControlRegMagic   = 0x2244;
constexpr uint32_t ControlRegOffset  = 0x1008;
constexpr uint32_t ControlValOffset  = 0x100C;
constexpr uint32_t LRCARegMagic      = 0x21B0;
constexpr uint32_t LRCARegOffset     = 0x10D4;
constexpr uint32_t LRCAValOffset     = 0x10D8;
constexpr uint32_t ControlKeepMask   = 0xFFEFFFEFu;
constexpr uint32_t ControlClearBit4  = 0x00100000u;

enum RepairOutcome : uint32_t {
	RelinkedPOSH = 0,
	ResetNonPOSH = 1,
	NewNonPOSH   = 2,
	Declined     = 3,
	KeptPOSH     = 4
};

inline bool resolveLeaTarget(const uint8_t *image, size_t size, size_t site, size_t &targetOut) {
	if (!image || size < site + 7)
		return false;
	if (image[site] != 0x48 || image[site + 1] != 0x8D || image[site + 2] != 0x35)
		return false;
	int32_t disp = 0;
	memcpy(&disp, image + site + 3, sizeof(disp));
	const int64_t resolved = static_cast<int64_t>(site) + 7 + static_cast<int64_t>(disp);
	if (resolved < 0 || static_cast<uint64_t>(resolved) >= size)
		return false;
	targetOut = static_cast<size_t>(resolved);
	return true;
}

inline bool qualifyQueuePatch(const uint8_t *image, size_t size) {
	if (!image || size <= MinImageSize)
		return false;
	if (memcmp(image + QueueCopyOffset, BeforeBytes, sizeof(BeforeBytes)) != 0)
		return false;
	if (memcmp(image + InitCopyOffset, BeforeBytes, sizeof(BeforeBytes)) != 0)
		return false;
	size_t target = 0;
	if (!resolveLeaTarget(image, size, QueueLoadOffset, target) || target != QueueCopyOffset)
		return false;
	for (size_t i = 0; i < 2; ++i) {
		if (!resolveLeaTarget(image, size, InitLoadOffsets[i], target) || target != InitCopyOffset)
			return false;
	}
	return true;
}

inline bool lrcLayoutValid(const volatile uint32_t *img, uint64_t length) {
	if (!img || length < MinLRCSize)
		return false;
	return img[ControlRegOffset / 4] == ControlRegMagic &&
	       img[LRCARegOffset / 4] == LRCARegMagic;
}

inline RepairOutcome applyRepair(volatile uint32_t *img, uint64_t length, uint8_t flagsByte, bool isReset, uint32_t savedLRCA) {
	if (!lrcLayoutValid(img, length))
		return Declined;
	if ((flagsByte & POSHFlag) != 0) {
		if (!isReset || savedLRCA == 0)
			return KeptPOSH;
		img[LRCAValOffset / 4] = savedLRCA;
		return RelinkedPOSH;
	}
	if (isReset) {
		const uint32_t cur = img[ControlValOffset / 4];
		img[ControlValOffset / 4] = (cur & ControlKeepMask) | ControlClearBit4;
	}
	img[LRCAValOffset / 4] = 0;
	return isReset ? ResetNonPOSH : NewNonPOSH;
}

}  // namespace TGLPOSHOff

namespace TGLDomainRestore {

struct RegisterSpec {
	uint32_t reg;
	bool masked;
};

// First RcsCount entries belong to RCS (always recorded/restored on render-domain reset).
// Remaining entries belong to CCS (only recorded/restored when CCS is enabled).
inline constexpr RegisterSpec Registers[9] {
	{0x2050, true},   // RCS RING_PSMI_CTL
	{0x2054, false},  // RCS RING_MAX_IDLE (boot 0x0a; GDRST resets to 0x40)
	{0x20B4, false},  // RCS EMR (boot 0xfffffffa; GDRST resets to 0xffffffff)
	{0x1A050, true},  // CCS RING_PSMI_CTL
	{0x1A054, false}, // CCS RING_MAX_IDLE
	{0x1A0A8, false}, // CCS IMR
	{0x1A058, false}, // CCS INDIRECT_CTX WA pointer
	{0x1A4D4, false}, // CCS FORCE_TO_NONPRIV
	{0x1A0D4, true}   // CCS CSFE chicken
};

constexpr unsigned RcsCount   = 3;
constexpr unsigned TotalCount = 9;
constexpr unsigned LiveWords  = 15;

inline unsigned activeCount(bool ccsEnabled) {
	return ccsEnabled ? TotalCount : RcsCount;
}

inline bool isRenderDomainEngine(uint32_t engine) {
	return engine == 0 || engine == 1;
}

inline bool recordValue(uint32_t raw, bool masked, uint32_t &out) {
	if (raw == UINT32_MAX)
		return false;
	out = masked ? (raw & 0xFFFFu) : raw;
	return true;
}

inline uint32_t encodeWriteValue(uint32_t saved, bool masked) {
	return masked ? (saved | 0xFFFF0000u) : saved;
}

}  // namespace TGLDomainRestore

#endif /* kern_tgl_posh_domain_policy_hpp */
