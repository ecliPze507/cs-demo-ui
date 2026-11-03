#include "hud_hook_bootstrap.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#include "hud_frame_stage.h"
#ifdef HUD_MINIMAL
#include "hud_state.h"
#endif
#include "log.h"
#include "memory.h"
#include "plugin.h"
#include "vtable.h"

// Defined in main.cpp.
typedef void (*FrameStageNotifyFn)(void* thisptr, ClientFrameStage_t curStage);
extern ISource2Client* client;
extern FrameStageNotifyFn originalFrameStageNotify;
void NewFrameStageNotify(void* thisptr, ClientFrameStage_t stage);
// Setup that used to follow the hook in ClientFullyConnect. Runs on the game thread at the first hooked FRAME_START.
void OnFrameHookFirstFrame();

static std::mutex installMutex;
static std::atomic<bool> isInstalled{false};
static std::atomic<bool> isDisabled{false};
static std::atomic<bool> hasRunFirstFrame{false};
static void** hookedVtable = NULL;
static int hookedIndex = -1;

static std::thread pollThread;
static std::atomic<bool> shouldStopPolling{false};
static std::chrono::steady_clock::time_point connectTime;

static long long MillisecondsSinceConnect() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - connectTime)
        .count();
}

// Self-check: removes the hook if the slot turns out not to be FrameStageNotify, rather than reading garbage.
static void DisableFrameHook(int stage) {
    if (isDisabled.exchange(true)) {
        return;
    }

    Log("FrameStageNotify received stage %d, outside %d..%d: vtable slot %d is not FrameStageNotify. Unhooking, the "
        "plugin is inactive for this session.",
        stage, kMinFrameStage, kMaxFrameStage, hookedIndex);
    if (!PatchVTableEntry(hookedVtable, hookedIndex, (void*)originalFrameStageNotify)) {
        Log("Restoring the original FrameStageNotify failed");
    }
}

static void HudFrameStageNotify(void* thisptr, ClientFrameStage_t stage) {
    if (isDisabled) {
        originalFrameStageNotify(thisptr, stage);
        return;
    }

    if (!IsPlausibleFrameStage((int)stage)) {
        DisableFrameHook((int)stage);
        originalFrameStageNotify(thisptr, stage);
        return;
    }

    if (stage == ClientFrameStage_t::FRAME_START && !hasRunFirstFrame.exchange(true)) {
        Log("First hooked frame, %lld ms after Connect", MillisecondsSinceConnect());
        OnFrameHookFirstFrame();
    }

    NewFrameStageNotify(thisptr, stage);

#ifdef HUD_MINIMAL
    // cs-demo-ui data layer; not part of the #1458 fix sent upstream.
    if (stage == ClientFrameStage_t::FRAME_START) {
        HudOnFrameStart();
    }
#endif
}

bool TryInstallFrameHook(const char* site, int frameStageNotifyVtableIndex) {
    if (isInstalled) {
        return true;
    }

    std::lock_guard<std::mutex> lock(installMutex);
    if (isInstalled) {
        return true;
    }

    if (factory == NULL) {
        return false;
    }

    void* clientInterface = factory("Source2Client002", NULL);
    if (clientInterface == NULL) {
        return false;
    }

    if (!IsObject(clientInterface)) {
        Log("Source2Client002 found via %s but doesn't look like an object, not hooking", site);
        return false;
    }

    void** vtable = *(void***)clientInterface;
    if (!IsReadableMemory(&vtable[frameStageNotifyVtableIndex], sizeof(void*)) ||
        !IsPlausiblePointer(vtable[frameStageNotifyVtableIndex])) {
        Log("Source2Client002 vtable slot %d is unreadable, not hooking", frameStageNotifyVtableIndex);
        return false;
    }

    Log("Hooking FrameStageNotify via %s, %lld ms after Connect", site, MillisecondsSinceConnect());
    // The original must be set before the slot is patched: the game thread can call the hook right after.
    originalFrameStageNotify = (FrameStageNotifyFn)vtable[frameStageNotifyVtableIndex];
    hookedVtable = vtable;
    hookedIndex = frameStageNotifyVtableIndex;
    if (!PatchVTableEntry(vtable, frameStageNotifyVtableIndex, (void*)&HudFrameStageNotify)) {
        Log("Hooking FrameStageNotify failed");
        return false;
    }

    client = (ISource2Client*)clientInterface;
    isInstalled = true;
    Log("Hooked FrameStageNotify");

    return true;
}

static void PollForClient(int frameStageNotifyVtableIndex) {
    while (!shouldStopPolling) {
        std::this_thread::sleep_for(std::chrono::milliseconds(kFrameHookPollIntervalMs));
        if (TryInstallFrameHook("polling", frameStageNotifyVtableIndex)) {
            return;
        }

        if (HasFrameHookPollTimedOut(MillisecondsSinceConnect())) {
            Log("Source2Client002 still unavailable %d s after Connect, giving up: the plugin is inactive for this "
                "session.",
                kFrameHookPollTimeoutMs / 1000);
            return;
        }
    }
}

void StartFrameHookPolling(int frameStageNotifyVtableIndex) {
    connectTime = std::chrono::steady_clock::now();
    if (TryInstallFrameHook("Connect", frameStageNotifyVtableIndex)) {
        return;
    }

    Log("Source2Client002 not available at Connect, polling every %d ms", kFrameHookPollIntervalMs);
    shouldStopPolling = false;
    pollThread = std::thread(PollForClient, frameStageNotifyVtableIndex);
}

void StopFrameHookPolling() {
    shouldStopPolling = true;
    if (pollThread.joinable()) {
        pollThread.join();
    }
}
