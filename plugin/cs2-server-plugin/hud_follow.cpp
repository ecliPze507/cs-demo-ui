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
    if (input.isSeek || !input.canAct) {
        lastSeek_ = input.nowSeconds;
    }
    bool isAfterSeek = lastSeek_ >= 0.0 && input.nowSeconds - lastSeek_ < kHudFollowSeekSettleSeconds;

    if (wasOnTarget_ && !isOnTarget) {
        if (input.spectated == 0) {
            isPaused_ = true;
            isWaiting_ = false;
            event = HudFollowEvent::Paused;
        } else if (wasTargetAlive_ && input.isTargetAlive && !isAfterSeek) {
            target_ = input.spectated;
            isOnTarget = true;
            isWaiting_ = false;
            event = HudFollowEvent::SwitchedByHand;
        } else {
            isWaiting_ = true;
        }
    }
    if (isPaused_ && input.spectated != 0) {
        isPaused_ = false;
        isWaiting_ = false;
        if (input.spectated != target_) {
            target_ = input.spectated;
            event = HudFollowEvent::SwitchedByHand;
        }
        isOnTarget = true;
    }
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
