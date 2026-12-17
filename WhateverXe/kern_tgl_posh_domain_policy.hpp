//
//  kern_tgl_posh_domain_policy.hpp
//  WhateverXe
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

inline constexpr uint8_t BeforeBytes[12] {0, 0, 0x1C, 0, 0, 0, 0, 0, 0, 0, 0, 0};
inline constexpr uint8_t AfterBytes[12]  {0, 0, 0x0C, 0, 0, 0, 0, 0, 0, 0, 0, 0};

// [FIX 2] Exact minimum image size required to read BeforeBytes at QueueCopyOffset
constexpr size_t MinImageSize        = QueueCopyOffset + sizeof(BeforeBytes);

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

// [FIX 4] Keep lower 16 data bits (except bit 4) and set ONLY bit 20 in upper write-mask
constexpr uint32_t ControlDataKeepMask = 0x0000FFEFu;
constexpr uint32_t ControlMaskBit4     = 0x00100000u;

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
    // [FIX 3] Match any 64-bit RIP-relative LEA: REX.W (0x48 or 0x4C), opcode 0x8D, ModRM mod=00 rm=101
    if ((image[site] & 0xFB) != 0x48 || image[site + 1] != 0x8D || (image[site + 2] & 0xC7) != 0x05)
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
    // [FIX 2] Use '<' instead of '<=' against exact MinImageSize
    if (!image || size < MinImageSize)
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
        // [FIX 4] Avoid leaking stale upper-word write-mask bits from cur
        img[ControlValOffset / 4] = (cur & ControlDataKeepMask) | ControlMaskBit4;
    }
    img[LRCAValOffset / 4] = 0;
    return isReset ? ResetNonPOSH : NewNonPOSH;
}

}  // namespace TGLPOSHOff

namespace TGLDomainRestore {

struct RegisterSpec {
    uint32_t reg;
    bool masked;
    bool allowAllOnes; // [FIX 1] EMR/IMR registers legitimately hold 0xFFFFFFFF
};

// First RcsCount entries belong to RCS (always recorded/restored on render-domain reset).
// Remaining entries belong to CCS (only recorded/restored when CCS is enabled).
inline constexpr RegisterSpec Registers[9] {
    {0x2050,  true,  true},  // RCS RING_PSMI_CTL (masked: upper 16 bits may be 0xFFFF)
    {0x2054,  false, false}, // RCS RING_MAX_IDLE (boot 0x0a; GDRST resets to 0x40)
    {0x20B4,  false, true},  // RCS EMR (boot 0xfffffffa; 0xffffffff is valid all-masked state)
    {0x1A050, true,  true},  // CCS RING_PSMI_CTL
    {0x1A054, false, false}, // CCS RING_MAX_IDLE
    {0x1A0A8, false, true},  // CCS IMR (0xffffffff is valid all-masked state)
    {0x1A058, false, false}, // CCS INDIRECT_CTX WA pointer
    {0x1A4D4, false, false}, // CCS FORCE_TO_NONPRIV
    {0x1A0D4, true,  true}   // CCS CSFE chicken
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

// [FIX 1] Respect allowAllOnes so valid 0xFFFFFFFF states in EMR/IMR/masked regs are not dropped
inline bool recordValue(uint32_t raw, const RegisterSpec &spec, uint32_t &out) {
    if (!spec.allowAllOnes && raw == UINT32_MAX)
        return false;
    out = spec.masked ? (raw & 0xFFFFu) : raw;
    return true;
}

// Overload kept for backwards compatibility if callers still pass (raw, masked, out)
inline bool recordValue(uint32_t raw, bool masked, uint32_t &out) {
    if (!masked && raw == UINT32_MAX)
        return false;
    out = masked ? (raw & 0xFFFFu) : raw;
    return true;
}

inline uint32_t encodeWriteValue(uint32_t saved, bool masked) {
    return masked ? (saved | 0xFFFF0000u) : saved;
}

}  // namespace TGLDomainRestore

#endif /* kern_tgl_posh_domain_policy_hpp */
