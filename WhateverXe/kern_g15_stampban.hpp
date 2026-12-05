// G15 (27/11): decision logic for completing an orphan stamp in the GPU restart livelock (pure C++, no kernel
// dependencies; CPU test in tests/g15_stampban.cpp).
//
// Symptom (G15 5530, AppleIntelTGLGraphics 16.0.0 / IOAcceleratorFamily2 487.4.4): after a real GPU hang the engine is
// idle (ring HEAD == TAIL) but one stamp index stays behind (submitted N, memory slot N-1). Nobody writes it any more:
// IOAF2 calls IGAccelEventMachine::eventTimeout for that index every ~5 s, alternating GPURestartSkipped ("no channel
// associated") and useless resets, while waitForStamp holds the client teardown until the WindowServer watchdog or a
// full freeze (27/11 00:22, Safari: idx 9 and 20, RCS, until a forced power-off).
//
// Basis: the native eventTimeout already does this for display stamps (0x15FC7): value = getStamp(idx) (vtable+0x208,
// IOAccelEventMachineFast2::getStamp = *(em+0xFC+idx*24)) and IntelAccelerator::signalDisplayStampUpdate, which writes
// getStamps()+idx*64, sfence, and wakes waiters (cache accel+0x1478, IOAF2 vtable+0x228, signalStampsUpdated) from inside
// eventTimeout. signalStampUpdate uses the same callees. Rule adapted from gupaixao (b00t0x/WhateverXe#44, Fix 1/2).
// finishStamp is NOT used: inside eventTimeout it deadlocks (24/11 12:36), outside it re-enters restart_channel and
// panicked in checkForProgress (24/11 13:05).
#ifndef kern_g15_stampban_hpp
#define kern_g15_stampban_hpp
#include <stdint.h>

namespace G15StampBan {
constexpr unsigned Indices = 64;
constexpr uint32_t MinTimeouts = 3;              // consecutive eventTimeouts with the same pair and an idle ring
constexpr uint64_t MaxIntervalUs = 15000000ULL;  // each timeout within 15 s of the previous one (IOAF2 period ~5 s)
constexpr uint32_t MaxGap = 4;                   // submitted - slot
constexpr uint32_t MaxPerBoot = 64;

inline bool ringIdle(uint32_t head, uint32_t tail) { return (head & 0x1FFFFC) == (tail & 0x1FFFF8); }

// One episode = the same (submitted, slot) pair of one index, ring idle, timeouts close together.
struct Loop {
	uint32_t n {}, sent {}, done {};
	uint64_t tUs {};
};
inline uint32_t observe(Loop &l, bool idle, uint32_t sent, uint32_t done, uint64_t nowUs) {
	if (!idle) { l = Loop {}; return 0; }
	const bool same = l.n && l.sent == sent && l.done == done && nowUs >= l.tUs && nowUs - l.tUs < MaxIntervalUs;
	l.n = same ? l.n + 1 : 1;
	l.sent = sent; l.done = done; l.tUs = nowUs;
	return l.n;
}

enum Block : uint32_t {
	Display      = 1 << 0,  // display stamp range or simulation: the native eventTimeout handles it
	RingBusy     = 1 << 1,  // engine ring not idle by MMIO (or unreadable)
	Young        = 1 << 2,  // fewer than MinTimeouts in this episode
	NoSlot       = 1 << 3,  // stamp slot pointer missing
	SlotMismatch = 1 << 4,  // em+0x28 slot differs from getStamps()+idx*64 (layout not as verified)
	Gap          = 1 << 5,  // submitted - slot outside 1..MaxGap (nothing pending, or too much lost work)
	Budget       = 1 << 6,  // MaxPerBoot completions already done
	Index        = 1 << 7,
};
struct Inputs {
	int idx {};
	bool display {}, ringReadable {}, ringIdle {};
	uint32_t timeouts {};
	const void *slot {}, *expectedSlot {};
	uint32_t sent {}, done {}, completed {};
};
inline uint32_t blockers(const Inputs &i) {
	uint32_t b = 0;
	if (i.idx < 0 || i.idx >= static_cast<int>(Indices)) b |= Index;
	if (i.display) b |= Display;
	if (!i.ringReadable || !i.ringIdle) b |= RingBusy;
	if (i.timeouts < MinTimeouts) b |= Young;
	if (!i.slot) b |= NoSlot;
	else if (i.slot != i.expectedSlot) b |= SlotMismatch;
	const int32_t gap = static_cast<int32_t>(i.sent - i.done);
	if (gap < 1 || gap > static_cast<int32_t>(MaxGap)) b |= Gap;
	if (i.completed >= MaxPerBoot) b |= Budget;
	return b;
}
}
#endif
