#include "hud_shots.h"

#include <cmath>
#include <cstdio>

#include "hud_weapon.h"

int HudShotDetector::Update(int demoTick, int pawnIndex, uint32_t weapon, int clip) {
    bool isContinuous = hasBaseline_ && pawnIndex == pawnIndex_ && weapon == weapon_ && demoTick >= tick_ &&
                        demoTick - tick_ <= kHudMaxShotUpdateTicks;
    int shots = 0;
    if (isContinuous && clip >= 0 && clip < clip_ && clip_ - clip <= kHudMaxShotsPerUpdate) {
        shots = clip_ - clip;
    }

    // Weapons without a magazine (knives, grenades) report -1: nothing to follow.
    hasBaseline_ = clip >= 0;
    tick_ = demoTick;
    pawnIndex_ = pawnIndex;
    weapon_ = weapon;
    clip_ = clip;
    return shots;
}

void HudShotDetector::Reset() {
    hasBaseline_ = false;
}

HudShotVerdict HudShotVerdictFor(float speed, float threshold, bool isOnGround) {
    if (!isOnGround) {
        return HudShotVerdict::InAir;
    }
    return HudIsAccurateSpeed(speed, threshold) ? HudShotVerdict::Accurate : HudShotVerdict::Moving;
}

const char* HudShotVerdictName(HudShotVerdict verdict) {
    switch (verdict) {
        case HudShotVerdict::Accurate:
            return "accurate";
        case HudShotVerdict::Moving:
            return "moving";
        case HudShotVerdict::InAir:
            return "in_air";
    }
    return "";
}

void HudShotTracker::Update(int tick, float speed, float threshold, bool hasThreshold, bool isOnGround, int shots) {
    if (tick != lastTick_) {
        bool isAccurate = hasThreshold && isOnGround && HudIsAccurateSpeed(speed, threshold);
        if (!isAccurate) {
            accurateSinceTick_ = -1;
        } else if (accurateSinceTick_ == -1) {
            accurateSinceTick_ = tick;
            isAccurateSinceKnown_ = lastTick_ != -1;
        }

        if (summary_.hasShot && summary_.verdict != HudShotVerdict::Accurate &&
            summary_.ticksUntilAccurate == kHudTimingPending) {
            if (isAccurate) {
                summary_.ticksUntilAccurate = tick - summary_.tick;
            } else if (tick - summary_.tick > kHudLateStopTicks) {
                summary_.ticksUntilAccurate = kHudKeptMoving;
            }
        }
        lastTick_ = tick;
    }

    if (shots <= 0 || !hasThreshold) {
        return;
    }

    HudShotVerdict verdict = HudShotVerdictFor(speed, threshold, isOnGround);
    for (int i = 0; i < shots; i++) {
        int index = (markerStart_ + markerCount_) % kHudShotMarkers;
        if (markerCount_ < kHudShotMarkers) {
            markerCount_++;
        } else {
            markerStart_ = (markerStart_ + 1) % kHudShotMarkers;
        }
        markers_[index] = {tick, speed, verdict};
    }

    bool isNewBurst = !summary_.hasShot || tick - lastShotTick_ > kHudBurstGapTicks;
    lastShotTick_ = tick;
    if (!isNewBurst) {
        summary_.burstShots += shots;
        return;
    }

    bursts_[burstCount_ % kHudBurstHistory] = verdict;
    burstCount_++;
    if (verdict == HudShotVerdict::Accurate) {
        accurateBurstCount_++;
    }

    summary_ = HudShotSummary();
    summary_.hasShot = true;
    summary_.tick = tick;
    summary_.speed = speed;
    summary_.threshold = threshold;
    summary_.verdict = verdict;
    summary_.burstShots = shots;
    if (verdict == HudShotVerdict::Accurate) {
        summary_.ticksAccurateBefore = isAccurateSinceKnown_ ? tick - accurateSinceTick_ : -1;
    } else {
        summary_.ticksUntilAccurate = kHudTimingPending;
    }
}

void HudShotTracker::Clear() {
    *this = HudShotTracker();
}

const HudShotMarker& HudShotTracker::Marker(int i) const {
    return markers_[(markerStart_ + i) % kHudShotMarkers];
}

HudShotVerdict HudShotTracker::RecentBurst(int i) const {
    int first = burstCount_ - RecentBurstCount();
    return bursts_[(first + i) % kHudBurstHistory];
}

void HudFormatShotTiming(const HudShotSummary& summary, float tickInterval, char* out, size_t size) {
    if (size == 0) {
        return;
    }
    out[0] = '\0';
    if (!summary.hasShot) {
        return;
    }

    float interval = tickInterval > 0.f ? tickInterval : 1.f / 64.f;
    auto milliseconds = [&](int ticks) { return (int)std::lround(ticks * interval * 1000.f); };
    if (summary.verdict == HudShotVerdict::Accurate) {
        int ticks = summary.ticksAccurateBefore;
        if (ticks < 0) {
            return;
        }
        if (ticks == 0) {
            snprintf(out, size, "stopped just before");
        } else if (milliseconds(ticks) >= 1000) {
            snprintf(out, size, "stopped %.1f s before", ticks * interval);
        } else {
            snprintf(out, size, "stopped %d ms before", milliseconds(ticks));
        }
        return;
    }

    if (summary.ticksUntilAccurate == kHudKeptMoving) {
        snprintf(out, size, "no stop within 0.5 s");
    } else if (summary.ticksUntilAccurate > 0) {
        snprintf(out, size, "%d ms too early", milliseconds(summary.ticksUntilAccurate));
    }
}
