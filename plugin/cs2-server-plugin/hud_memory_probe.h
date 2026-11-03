#pragma once

#include <cstddef>

// IsReadableMemory for Windows HUD_MINIMAL builds: touches one byte per page under structured exception handling
// instead of asking VirtualQuery.
//
// Measured in-game (2026-11-03, 1080p, Mirage): VirtualQuery cost about 1 ms per call in CS2's address space, because
// it sizes the whole region it reports on. Called about 10 times per frame between the HUD and the every-frame
// spectated-player lookup, that was ~10 ms per frame. A probe that doesn't fault costs nothing, and there is no gap
// between the check and the read for memory to be freed in.
//
// A probe that hits a guard page (a thread's stack growth guard, usually) consumes the guard; the filter re-arms it.
bool HudProbeReadable(const void* address, size_t size);

// Probes that found unreadable memory since the last call, for the cost log.
int HudTakeProbeFaultCount();
