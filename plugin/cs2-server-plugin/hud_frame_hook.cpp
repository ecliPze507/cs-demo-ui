#include "hud_frame_hook.h"

#include <atomic>

#include "cdll_interfaces.h"
#include "hud_contract.h"
#include "hud_events.h"
#include "hud_frame_stage.h"
#include "log.h"
#include "vtable.h"

// Defined in main.cpp.
typedef void (*FrameStageNotifyFn)(void* thisptr, ClientFrameStage_t curStage);
extern FrameStageNotifyFn originalFrameStageNotify;
void NewFrameStageNotify(void* thisptr, ClientFrameStage_t stage);

static void** hookedVtable = NULL;
static int hookedIndex = -1;
static std::atomic<bool> isDisabled{false};
static bool hasLoggedFirstFrame = false;

// Puts the original back rather than reading garbage through a slot that isn't FrameStageNotify.
static void DisableFrameHook(int stage) {
    if (isDisabled.exchange(true)) {
        return;
    }

    Log("FrameStageNotify received stage %d, outside %d..%d: vtable slot %d is not FrameStageNotify. Unhooking, the "
        "%s.",
        stage, kMinFrameStage, kMaxFrameStage, hookedIndex, kHudLogInactive);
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

    // Game thread only, so no lock. Shows in csdm.log that the game loop runs, not just that the slot was patched.
    if (stage == ClientFrameStage_t::FRAME_START && !hasLoggedFirstFrame) {
        hasLoggedFirstFrame = true;
        Log("%s", kHudLogFirstFrame);
    }

    NewFrameStageNotify(thisptr, stage);

    if (stage == ClientFrameStage_t::FRAME_START) {
        HudOnFrameStart();
    } else if (stage == ClientFrameStage_t::FRAME_NET_UPDATE_POSTDATAUPDATE_END) {
        HudOnNetworkUpdate();
    } else if (stage == ClientFrameStage_t::FRAME_RENDER_START) {
        HudOnRenderStart();
    }
}

void* HudFrameHook(void** vtable, int index) {
    hookedVtable = vtable;
    hookedIndex = index;
    return (void*)&HudFrameStageNotify;
}
