#include "hud_speed_history.h"

#include <algorithm>
#include <cstring>

#include "hud_ticks.h"

float HudBarFraction(float speed, float maxSpeed) {
    if (!(maxSpeed > 0.f) || !(speed > 0.f)) {
        return 0.f;
    }

    float fraction = speed / maxSpeed;
    return fraction > 1.f ? 1.f : fraction;
}

void HudSpeedHistory::Clear() {
    memset(isFilled_, 0, sizeof(isFilled_));
    newestTick_ = -1;
}

void HudSpeedHistory::Push(int tick, float speed, float maxSpeed, bool showsThreshold, uint64_t buttons,
                           bool hasButtons, int isOnGround, HudSpeedAccuracy accuracy, bool isHit, int hitPunchMs,
                           int hitImpactBack) {
    Store({tick, speed, HudBarFraction(speed, maxSpeed), maxSpeed, showsThreshold, hasButtons,
           (int8_t)(isOnGround < 0 ? -1 : isOnGround > 0), buttons, accuracy, true, isHit,
           (int16_t)(isHit && hitPunchMs >= 0 ? std::min(hitPunchMs, 32767) : -1),
           (int8_t)(hitImpactBack == 0 ? 0 : 1)});
}

void HudSpeedHistory::PushUndrawn(int tick, uint64_t buttons, bool hasButtons) {
    Store({tick, 0.f, 0.f, 0.f, false, hasButtons, -1, buttons, HudSpeedAccuracy::Moving, false, false, -1});
}

void HudSpeedHistory::Store(const HudHistorySample& sample) {
    int tick = sample.tick;
    if (tick < 0) {
        return;
    }

    if (newestTick_ >= 0 && (tick < newestTick_ || tick - newestTick_ > kHudMaxTickJump)) {
        Clear();
    }

    if (newestTick_ >= 0) {
        for (int skipped = newestTick_ + 1; skipped < tick; skipped++) {
            isFilled_[skipped % kHudHistoryTicks] = false;
        }
    }

    int slot = tick % kHudHistoryTicks;
    // The first frame's: a later one can already hold the next tick's keys and weapon (finding 35).
    if (isFilled_[slot] && samples_[slot].tick == tick && samples_[slot].isDrawn && sample.isDrawn) {
        return;
    }
    samples_[slot] = sample;
    isFilled_[slot] = true;
    if (tick > newestTick_) {
        newestTick_ = tick;
    }
}

const HudHistorySample* HudSpeedHistory::At(int tick) const {
    if (tick < 0 || newestTick_ < 0 || tick > newestTick_ || newestTick_ - tick >= kHudHistoryTicks) {
        return nullptr;
    }

    int slot = tick % kHudHistoryTicks;
    return isFilled_[slot] && samples_[slot].tick == tick ? &samples_[slot] : nullptr;
}
