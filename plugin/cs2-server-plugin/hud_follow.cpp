#include "hud_follow.h"

void HudFollow::Start(uint64_t target) {
    *this = HudFollow();
    target_ = target;
    isWaiting_ = target != 0;
}

bool HudFollow::Choose(uint64_t player) {
    if (target_ == 0 || player == 0 || player == target_) {
        return false;
    }
    target_ = player;
    // The jump's seek can leave the camera on someone else: back to them, once they're alive.
    isWaiting_ = true;
    isPaused_ = false;
    wasOnTarget_ = false;
    return true;
}

HudFollowEvent HudFollow::Update(const HudFollowInput& input) {
    if (target_ == 0) {
        return HudFollowEvent::None;
    }
    bool isOnTarget = input.spectated == target_;
    HudFollowEvent event = HudFollowEvent::None;
    // A seek, and the fast-forward through it, can move the camera too: a change then isn't the viewer's.
    if (input.isSeek || !input.canAct) {
        lastSeek_ = input.nowSeconds;
    }
    bool isAfterSeek = lastSeek_ >= 0.0 && input.nowSeconds - lastSeek_ < kHudFollowSeekSettleSeconds;

    // The camera left the target this frame.
    if (wasOnTarget_ && !isOnTarget) {
        if (input.spectated == 0) {
            // The free camera: the viewer's choice. Nothing goes back until the camera is on a player again.
            isPaused_ = true;
            isWaiting_ = false;
            event = HudFollowEvent::Paused;
        } else if (wasTargetAlive_ && input.isTargetAlive && !isAfterSeek) {
            // Moved to another player while the target is alive: CS2 doesn't do that by itself, the viewer did.
            target_ = input.spectated;
            isOnTarget = true;
            isWaiting_ = false;
            event = HudFollowEvent::SwitchedByHand;
        } else {
            // The target died and CS2 moved the camera on, or a seek did: back to them once they're alive.
            isWaiting_ = true;
        }
    }
    // Back on a player from the free camera: follow whoever that is.
    if (isPaused_ && input.spectated != 0) {
        isPaused_ = false;
        isWaiting_ = false;
        if (input.spectated != target_) {
            target_ = input.spectated;
            event = HudFollowEvent::SwitchedByHand;
        }
        isOnTarget = true;
    }
    // A seek can land anywhere, on anyone: back to the target.
    if (input.isSeek && !isPaused_ && !isOnTarget) {
        isWaiting_ = true;
    }
    if (isOnTarget) {
        isWaiting_ = false;
    }
    if (isWaiting_ && event == HudFollowEvent::None && input.isTargetPresent && input.isTargetAlive && input.canAct &&
        (lastSpectate_ < 0.0 || input.nowSeconds - lastSpectate_ >= kHudFollowRetrySeconds)) {
        lastSpectate_ = input.nowSeconds;
        event = HudFollowEvent::Spectate;
    }
    wasOnTarget_ = isOnTarget;
    wasTargetAlive_ = input.isTargetAlive;
    return event;
}
