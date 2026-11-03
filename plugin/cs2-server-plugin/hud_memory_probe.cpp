#include "hud_memory_probe.h"

#include <windows.h>

#include <atomic>
#include <cstdint>

constexpr uintptr_t kPageSize = 0x1000;

static std::atomic<int> probeFaults{0};

static int FilterProbeException(unsigned long code, EXCEPTION_POINTERS* exception) {
    if (code == STATUS_GUARD_PAGE_VIOLATION) {
        // Raising this cleared the page's guard flag. Put it back, so whoever owns the guard still gets its fault.
        void* page = (void*)exception->ExceptionRecord->ExceptionInformation[1];
        MEMORY_BASIC_INFORMATION info;
        DWORD previous = 0;
        if (VirtualQuery(page, &info, sizeof(info)) != 0) {
            VirtualProtect(page, 1, info.Protect | PAGE_GUARD, &previous);
        }
        return EXCEPTION_EXECUTE_HANDLER;
    }

    if (code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_IN_PAGE_ERROR) {
        return EXCEPTION_EXECUTE_HANDLER;
    }

    return EXCEPTION_CONTINUE_SEARCH;
}

bool HudProbeReadable(const void* address, size_t size) {
    uintptr_t start = (uintptr_t)address;
    uintptr_t end = start + (size > 0 ? size : 1);
    if (end < start) {
        return false;
    }

    // No C++ objects in this function: __try can't unwind them.
    __try {
        // One byte in each page the range touches: the first byte, then the start of every following page.
        for (uintptr_t probe = start; probe < end; probe = (probe & ~(kPageSize - 1)) + kPageSize) {
            (void)*(volatile const uint8_t*)probe;
        }
        return true;
    } __except (FilterProbeException(GetExceptionCode(), GetExceptionInformation())) {
        probeFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}

int HudTakeProbeFaultCount() {
    return probeFaults.exchange(0, std::memory_order_relaxed);
}
