#include "hud_shots.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "hud_weapon.h"

int HudShotDetector::Update(int demoTick, int pawnIndex, uint32_t weapon, int clip, bool hasLastShotTime,
                            float lastShotTime) {
    // Another pawn, or a jump in ticks (a seek): the times counted belong to another state.
    if (pawnIndex != countedPawnIndex_ || countedTick_ < 0 || demoTick < countedTick_ ||
        demoTick - countedTick_ > kHudMaxShotGapTicks) {
        countedCount_ = 0;
        countedPawnIndex_ = pawnIndex;
    }
    countedTick_ = demoTick;

    bool isContinuous = hasBaseline_ && pawnIndex == pawnIndex_ && weapon == weapon_ && demoTick >= tick_ &&
                        demoTick - tick_ <= kHudMaxShotGapTicks;
    Counted* counted = hasLastShotTime ? FindCounted(weapon) : nullptr;
    // Older than a shot already counted: TrueView put back the state from before it (above). Skipped, so the magazine
    // stays where the counted shot left it.
    if (isContinuous && counted != nullptr && lastShotTime < counted->lastShotTime) {
        tick_ = demoTick;
        return 0;
    }
    int shots = 0;
    int maxShots = std::max(kHudMaxShotsPerUpdate, isContinuous ? (demoTick - tick_) / kHudMinShotTicks + 1 : 0);
    if (isContinuous && clip >= 0 && clip < clip_ && clip_ - clip <= maxShots) {
        shots = clip_ - clip;
    } else if (isContinuous && clip > clip_ && hasLastShotTime && hasLastShotTime_ && lastShotTime != lastShotTime_) {
        shots = 1;  // a reload that ended in a shot
    }
    // No newer than a shot already counted: the demo's own copy of a predicted shot.
    if (shots > 0 && counted != nullptr && lastShotTime <= counted->lastShotTime) {
        shots = 0;
    }
    if (hasLastShotTime && (counted == nullptr || lastShotTime > counted->lastShotTime)) {
        NoteCounted(weapon, lastShotTime);
    }
    hasLastShotTime_ = hasLastShotTime;
    lastShotTime_ = lastShotTime;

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

HudShotDetector::Counted* HudShotDetector::FindCounted(uint32_t weapon) {
    for (int i = 0; i < countedCount_; i++) {
        if (counted_[i].weapon == weapon) {
            return &counted_[i];
        }
    }
    return nullptr;
}

void HudShotDetector::NoteCounted(uint32_t weapon, float lastShotTime) {
    int found = countedCount_;
    for (int i = 0; i < countedCount_; i++) {
        if (counted_[i].weapon == weapon) {
            found = i;
        }
    }
    // The weapon goes last; the one held longest ago makes room.
    if (found == countedCount_ && countedCount_ == kHudCountedWeapons) {
        found = 0;
    } else if (found == countedCount_) {
        countedCount_++;
    }
    for (int i = found + 1; i < countedCount_; i++) {
        counted_[i - 1] = counted_[i];
    }
    counted_[countedCount_ - 1] = {weapon, lastShotTime};
}

HudShotVerdict HudShotVerdictFor(float speed, float threshold, int isOnGround) {
    if (isOnGround < 0) {
        return HudShotVerdict::Unknown;
    }
    if (isOnGround == 0) {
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
        case HudShotVerdict::Unknown:
            return "unknown";
    }
    return "";
}

void HudShotTracker::Update(int tick, float speed, float threshold, bool hasThreshold, int isOnGround, int shots) {
    Update(tick, speed, threshold, hasThreshold, isOnGround, shots, {hasThreshold, threshold});
}

void HudShotTracker::Update(int tick, float speed, float threshold, bool hasThreshold, int isOnGround, int shots,
                            HudShotLimit shotLimit) {
    if (tick != lastTick_) {
        bool isGroundUnknown = hasThreshold && isOnGround < 0;
        bool isAccurate = hasThreshold && isOnGround > 0 && HudIsAccurateSpeed(speed, threshold);
        if (!isAccurate) {
            accurateSinceTick_ = -1;
        } else if (accurateSinceTick_ == -1) {
            accurateSinceTick_ = tick;
            // After a tick of unknown ground state, the stretch may have begun earlier.
            isAccurateSinceKnown_ = lastTick_ != -1 && !wasGroundUnknown_;
        }
        wasGroundUnknown_ = isGroundUnknown;

        if (summary_.hasShot && summary_.verdict != HudShotVerdict::Accurate &&
            summary_.ticksUntilAccurate == kHudTimingPending) {
            if (isGroundUnknown) {
                summary_.ticksUntilAccurate = kHudTimingUnknown;
            } else if (isAccurate) {
                summary_.ticksUntilAccurate = tick - summary_.tick;
            } else if (tick - summary_.tick > kHudLateStopTicks) {
                summary_.ticksUntilAccurate = kHudKeptMoving;
            }
        }
        lastTick_ = tick;
    }

    if (shots <= 0 || !shotLimit.hasThreshold) {
        return;
    }
    AddShots(tick, speed, shotLimit.threshold, HudShotVerdictFor(speed, shotLimit.threshold, isOnGround), shots, true);
}

void HudShotTracker::AddShot(int tick, float speed, float threshold, HudShotVerdict verdict, int shots,
                             bool isTickRead) {
    if (shots > 0) {
        AddShots(tick, speed, threshold, verdict, shots, isTickRead);
    }
}

void HudShotTracker::MarkGap() {
    accurateSinceTick_ = -1;
    wasGroundUnknown_ = true;
    if (summary_.hasShot && summary_.ticksUntilAccurate == kHudTimingPending) {
        summary_.ticksUntilAccurate = kHudTimingUnknown;
    }
}

void HudShotTracker::AddShots(int tick, float speed, float threshold, HudShotVerdict verdict, int shots,
                              bool isTickRead) {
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

    summary_ = HudShotSummary();
    summary_.hasShot = true;
    summary_.tick = tick;
    summary_.speed = speed;
    summary_.threshold = threshold;
    summary_.verdict = verdict;
    summary_.burstShots = shots;
    summary_.isTickRead = isTickRead;
    if (!isTickRead) {
        summary_.ticksUntilAccurate = kHudTimingUnknown;
    } else if (verdict == HudShotVerdict::Accurate) {
        summary_.ticksAccurateBefore = isAccurateSinceKnown_ ? tick - accurateSinceTick_ : -1;
    } else if (verdict == HudShotVerdict::Unknown) {
        summary_.ticksUntilAccurate = kHudTimingUnknown;
    } else {
        summary_.ticksUntilAccurate = kHudTimingPending;
    }
}

int HudShotTickFromTime(float lastShotTime, float tickInterval, int tickWithout) {
    double interval = tickInterval > 0.f ? tickInterval : 1.0 / 64.0;
    double ticks = lastShotTime / interval;
    // A time on a tick comes out a float step either side of it: up to 0.003 ticks in the demos (1,621 shots), while
    // shots within a tick were at least 0.013 in; later in a long match the step grows past 0.01.
    float magnitude = std::fabs(lastShotTime);
    double step = (std::nextafter(magnitude, INFINITY) - magnitude) / interval;
    double slack = std::max(0.01, step);
    // Rounded up: a shot within a tick shows from that tick's state on (the reference's shot tick on 343 of 343), so
    // the whole part is the tick before.
    int tick = (int)std::ceil(ticks - slack);
    // On a tick (3% of shots), the shot is that tick's or the next's: 95 and 6 of 101 in the demos, the same time
    // either way. A reading of that tick without the shot proves the next.
    if (std::fabs(ticks - std::round(ticks)) <= slack && tickWithout == tick) {
        tick++;
    }
    return tick;
}

HudShotVerdict HudShotVerdictBetween(const HudStateSample& before, const HudStateSample& after, int shotTick,
                                     uint64_t movementTicks) {
    if (!after.isValid || shotTick > after.tick) {
        return HudShotVerdict::Unknown;
    }
    // The shot's limit is the one of the tick before it: the reading before when that's the tick, else either one.
    bool isBeforeTheTickBefore = before.isValid && before.tick == shotTick - 1;
    HudShotLimit limits[2];
    int limitCount = 0;
    if (before.isValid && before.limit.hasThreshold) {
        limits[limitCount++] = before.limit;
    }
    if (!isBeforeTheTickBefore && after.limit.hasThreshold) {
        limits[limitCount++] = after.limit;
    }
    if (limitCount == 0) {
        return HudShotVerdict::Unknown;
    }
    auto verdictFor = [&](float speed, bool isAccurateIfAll) {
        for (int i = 0; i < limitCount; i++) {
            if (HudIsAccurateSpeed(speed, limits[i].threshold) != isAccurateIfAll) {
                return false;
            }
        }
        return true;
    };

    // Read on its own tick.
    if (shotTick == after.tick) {
        if (after.isOnGround < 0) {
            return HudShotVerdict::Unknown;
        }
        if (after.isOnGround == 0) {
            return HudShotVerdict::InAir;
        }
        return verdictFor(after.speed, true)    ? HudShotVerdict::Accurate
               : verdictFor(after.speed, false) ? HudShotVerdict::Moving
                                                : HudShotVerdict::Unknown;
    }

    if (!before.isValid || shotTick <= before.tick || before.isOnGround < 0 || after.isOnGround < 0 ||
        before.isOnGround != after.isOnGround) {
        return HudShotVerdict::Unknown;
    }
    if (after.isOnGround == 0) {
        return HudShotVerdict::InAir;
    }
    // The most the speed can have risen over ticks from + 1 to to.
    auto rise = [&](int from, int to) {
        float total = 0.f;
        for (int tick = from + 1; tick <= to; tick++) {
            int bit = tick - before.tick - 1;
            if (bit < 0 || bit >= 64 || (movementTicks >> bit & 1) != 0) {
                total += kHudMaxSpeedRisePerTick;
            }
        }
        return total;
    };
    if (verdictFor(before.speed + rise(before.tick, shotTick), true)) {
        return HudShotVerdict::Accurate;
    }
    float lowest = after.speed - rise(shotTick, after.tick);
    if (verdictFor(lowest < 0.f ? 0.f : lowest, false)) {
        return HudShotVerdict::Moving;
    }
    return HudShotVerdict::Unknown;
}

void HudStateHistory::Push(const HudStateSample& sample) {
    if (!sample.isValid) {
        return;
    }
    if (count_ > 0 && sample.tick == samples_[count_ - 1].tick) {
        samples_[count_ - 1] = sample;
        return;
    }
    // A few ticks back: TrueView's state going back and forth (CountShots in hud_state.cpp), skipped. Further: a seek.
    if (count_ > 0 && sample.tick < samples_[count_ - 1].tick) {
        if (samples_[count_ - 1].tick - sample.tick <= kHudMaxShotUpdateTicks) {
            return;
        }
        count_ = 0;
    }
    if (count_ == kHudStateHistory) {
        for (int i = 1; i < kHudStateHistory; i++) {
            samples_[i - 1] = samples_[i];
        }
        count_--;
    }
    samples_[count_++] = sample;
}

bool HudStateHistory::Around(int shotTick, HudStateSample* before, HudStateSample* after) const {
    for (int i = 1; i < count_; i++) {
        if (samples_[i - 1].tick < shotTick && samples_[i].tick >= shotTick) {
            *before = samples_[i - 1];
            *after = samples_[i];
            return true;
        }
    }
    return false;
}

bool HudStateHistory::IsTickByTick() const {
    return count_ >= 2 && samples_[count_ - 1].tick == samples_[count_ - 2].tick + 1;
}

void HudShotTracker::Clear() {
    *this = HudShotTracker();
}

const HudShotMarker& HudShotTracker::Marker(int i) const {
    return markers_[(markerStart_ + i) % kHudShotMarkers];
}

void HudFormatShotTiming(const HudShotSummary& summary, float tickInterval, char* out, size_t size) {
    if (size == 0) {
        return;
    }
    out[0] = '\0';
    if (!summary.hasShot || summary.verdict == HudShotVerdict::Unknown) {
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
