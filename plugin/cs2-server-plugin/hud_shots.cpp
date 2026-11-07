#include "hud_shots.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "hud_ticks.h"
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
    previousShotTime_ = counted != nullptr ? counted->lastShotTime : -1.f;
    // Older than a shot already counted: TrueView put back the state from before it (kHudCountedWeapons). Skipped, so
    // the magazine stays where the counted shot left it.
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

void HudShotDetector::Reset() { hasBaseline_ = false; }

HudShotDetector::Counted* HudShotDetector::FindCounted(uint32_t weapon) {
    for (int i = 0; i < countedCount_; i++) {
        if (counted_[i].weapon == weapon) {
            return &counted_[i];
        }
    }
    return nullptr;
}

void HudShotDetector::NoteCounted(uint32_t weapon, float lastShotTime) {
    Counted* existing = FindCounted(weapon);
    int found = existing != nullptr ? (int)(existing - counted_) : countedCount_;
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
    switch (HudSpeedAccuracyFor(speed, threshold)) {
        case HudSpeedAccuracy::Accurate:
            return HudShotVerdict::Accurate;
        case HudSpeedAccuracy::Borderline:
            return HudShotVerdict::Borderline;
        default:
            return HudShotVerdict::Moving;
    }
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
        case HudShotVerdict::Borderline:
            return "borderline";
        case HudShotVerdict::Recovering:
            return "recovering";
    }
    return "";
}

void HudShotTracker::Update(int tick, float speed, float threshold, bool hasThreshold, int isOnGround, int shots) {
    Update(tick, speed, threshold, hasThreshold, isOnGround, shots, {hasThreshold, threshold});
}

void HudShotTracker::Update(int tick, float speed, float threshold, bool hasThreshold, int isOnGround, int shots,
                            HudShotLimit shotLimit, bool isHit, HudRecoveryInput recovery, const HudShotGame* game) {
    if (tick != lastTick_) {
        HudTickState state;
        state.isCrouched = recovery.isCrouched;
        state.isOnGround = (int8_t)(isOnGround > 0 ? 1 : isOnGround == 0 ? 0 : -1);
        state.heldItemDef = recovery.heldItemDef;
        state.heldModeIndex = recovery.heldModeIndex;
        recovery_.Note(tick, state);
        bool isGroundUnknown = hasThreshold && isOnGround < 0;
        // A borderline tick isn't accurate: the stretch starts once the speed is clearly under the threshold.
        bool isAccurate =
            hasThreshold && isOnGround > 0 && HudSpeedAccuracyFor(speed, threshold) == HudSpeedAccuracy::Accurate;
        if (!isAccurate) {
            accurateSinceTick_ = -1;
        } else if (accurateSinceTick_ == -1) {
            accurateSinceTick_ = tick;
            // After a tick of unknown ground state, the stretch may have begun earlier.
            isAccurateSinceKnown_ = lastTick_ != -1 && !wasGroundUnknown_;
            // The hit cut the speed on this very tick: it was over the limit on the tick before, and the game caps it
            // at modifier x max speed from the hit's tick on (hud_hits.h). A stop a tick later is the player's.
            isAccurateSinceHit_ = isHit;
        }
        wasGroundUnknown_ = isGroundUnknown;

        if (summary_.hasShot && summary_.verdict != HudShotVerdict::Accurate &&
            summary_.verdict != HudShotVerdict::Recovering && summary_.ticksUntilAccurate == kHudTimingPending) {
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
    // With the game's record, the limit of the mode it fired in (a scope-in on the shot's tick); an unknown scope
    // stays unknown (finding 49).
    float shotThreshold =
        game != nullptr && game->hasThreshold && !shotLimit.isUnknown ? game->threshold : shotLimit.threshold;
    HudShotVerdict verdict =
        shotLimit.isUnknown ? HudShotVerdict::Unknown : HudShotVerdictFor(speed, shotThreshold, isOnGround);
    AddShots(tick, speed, shotThreshold, verdict, shots, true, shotLimit.isUnknown, recovery.itemDef,
             recovery.weaponMode, game);
}

void HudShotTracker::AddShot(int tick, float speed, float threshold, HudShotVerdict verdict, int shots, bool isTickRead,
                             uint16_t itemDef, int weaponMode, const HudShotGame* game) {
    if (shots > 0) {
        AddShots(tick, speed, threshold, verdict, shots, isTickRead, false, itemDef, weaponMode, game);
    }
}

void HudShotTracker::Apply(const HudTrackerCall& call) {
    const HudShotGame* game = call.hasGame ? &call.game : nullptr;
    switch (call.kind) {
        case HudTrackerCallKind::Gap:
            MarkGap();
            break;
        case HudTrackerCallKind::Update:
            Update(call.tick, call.speed, call.threshold, call.hasThreshold, call.isOnGround, call.shots,
                   call.shotLimit, call.isHit, call.recovery, game);
            break;
        case HudTrackerCallKind::AddShot:
            AddShot(call.tick, call.speed, call.threshold, call.verdict, call.shots, call.isTickRead,
                    call.recovery.itemDef, call.recovery.weaponMode, game);
            break;
    }
}

void HudShotTracker::MarkGap() {
    accurateSinceTick_ = -1;
    wasGroundUnknown_ = true;
    if (summary_.hasShot && summary_.ticksUntilAccurate == kHudTimingPending) {
        summary_.ticksUntilAccurate = kHudTimingUnknown;
    }
}

HudJudgedShot HudJudgeBurstShot(HudRecoveryClock& clock, int tick, HudShotVerdict bySpeed, const HudWeaponSpeed* weapon,
                                int weaponMode, int shots, float tickInterval, const HudShotGame* game,
                                HudBurstStart* start) {
    HudJudgedShot judged;
    judged.tick = tick;
    judged.isFromRecord = game != nullptr && game->isJudged;
    judged.hitsEnemy = game != nullptr ? game->hitsEnemy : -1;
    HudFreshPenalty fresh;
    *start = clock.Shot(tick, weapon, weaponMode, shots, tickInterval, game, &fresh);
    judged.verdict = HudFreshVerdict(HudRecordVerdict(game, bySpeed), *start, fresh);
    if (judged.verdict == HudShotVerdict::Recovering) {
        judged.freshCause = fresh.cause;
        judged.freshTicks = fresh.ticks;
    }
    if (game != nullptr && game->hasPunch) {
        judged.hasPunch = true;
        judged.isPunched = game->isPunched;
        judged.punchDegrees = game->punchDegrees;
        judged.coneDegrees = game->coneDegrees;
        judged.hasPunchTimes = game->isPunched && game->hasPunchTimes;
        if (judged.hasPunchTimes) {
            judged.punchShotTicks = game->punchShotTicks;
            judged.punchCleanTicks = game->punchCleanTicks;
            judged.punchGoneTicks = game->punchGoneTicks;
        }
    }
    return judged;
}

void HudShotTracker::AddShots(int tick, float speed, float threshold, HudShotVerdict verdict, int shots,
                              bool isTickRead, bool isLimitUnknown, uint16_t itemDef, int weaponMode,
                              const HudShotGame* game) {
    const HudWeaponSpeed* weapon = itemDef != 0 ? FindHudWeapon(itemDef) : nullptr;
    HudBurstStart start;
    lastAdded_ = HudJudgeBurstShot(recovery_, tick, verdict, weapon, weaponMode, shots, tickInterval_, game, &start);
    lastShotStart_ = start;
    bool isNewBurst = !summary_.hasShot || start != HudBurstStart::Continues;
    // Rule F is for the first shot only: the shots after it in a spray keep Rule V's verdict.
    HudShotVerdict first = lastAdded_.verdict;
    HudShotVerdict later = HudRecordVerdict(game, verdict);
    for (int i = 0; i < shots; i++) {
        int index = (markerStart_ + markerCount_) % kHudShotMarkers;
        if (markerCount_ < kHudShotMarkers) {
            markerCount_++;
        } else {
            markerStart_ = (markerStart_ + 1) % kHudShotMarkers;
        }
        markers_[index] = {tick, speed, i == 0 ? first : later, game != nullptr ? game->hitsEnemy : -1};
    }

    lastShotTick_ = tick;
    if (!isNewBurst) {
        summary_.burstShots += shots;
        return;
    }

    if (summary_.hasShot) {
        int index = (burstStart_ + burstCount_) % kHudKeptBursts;
        if (burstCount_ < kHudKeptBursts) {
            burstCount_++;
        } else {
            burstStart_ = (burstStart_ + 1) % kHudKeptBursts;
        }
        bursts_[index] = summary_;
    }
    summary_ = HudShotSummary();
    static_cast<HudJudgedShot&>(summary_) = lastAdded_;
    summary_.hasShot = true;
    summary_.speed = speed;
    summary_.threshold = threshold;
    summary_.burstShots = shots;
    summary_.isTickRead = isTickRead;
    summary_.isLimitUnknown = isLimitUnknown;
    if (!isTickRead) {
        summary_.ticksUntilAccurate = kHudTimingUnknown;
    } else if (first == HudShotVerdict::Accurate || first == HudShotVerdict::Recovering) {
        // How long the player had been accurate by speed, kept for a recovering shot too (its row says what was
        // fresh). A shot the game's record calls accurate can be over the limit by speed (AT LIMIT before): unknown.
        bool isKnown = isAccurateSinceKnown_ && accurateSinceTick_ >= 0;
        summary_.ticksAccurateBefore = isKnown ? tick - accurateSinceTick_ : -1;
        summary_.isStopFromHit = isKnown && isAccurateSinceHit_;
        summary_.ticksUntilAccurate = first == HudShotVerdict::Recovering ? kHudTimingUnknown : -1;
    } else if (first == HudShotVerdict::Unknown || first == HudShotVerdict::Borderline) {
        summary_.ticksUntilAccurate = kHudTimingUnknown;
    } else {
        summary_.ticksUntilAccurate = kHudTimingPending;
    }
}

int HudShotTickFromTime(float lastShotTime, float tickInterval, int tickWithout) {
    double interval = HudTickIntervalOrDefault(tickInterval);
    // Exact: the tick interval is a power of two (1/64 s), so the float time divides into ticks without error.
    double ticks = lastShotTime / interval;
    // Rounded up: a shot within a tick shows from that tick's state on, so the whole part is the tick before. A float
    // step above a tick is within the next tick too (110 of 110 shots in 9 demos, 4 Nov 2026), a step below within
    // this one (114 of 114): only a time exactly on a tick is either. Late in a long match a step is 1/32 of a tick,
    // and taking a step above as on the tick put 6 of 66 shots a tick early (Nuke into overtime).
    double whole = std::ceil(ticks - 1e-6);
    int tick = (int)whole;
    // Exactly on a tick (3% of shots), the shot is that tick's or the next's: 787 and 77 of 864 in 9 demos, the same
    // time either way. A reading of that tick without the shot proves the next.
    if (std::fabs(ticks - whole) <= 1e-6 && tickWithout == tick) {
        tick++;
    }
    return tick;
}

// A time worked out from last shot times (a cycle before or after one), in ticks: its float error is up to two of the
// float's steps at that time, against half of one for a time read, so the slack is twice HudShotTickFromTime's.
struct DerivedTicks {
    double ticks;
    double slack;
    bool IsOnTick() const { return std::fabs(ticks - std::round(ticks)) <= slack; }
    // The first tick whose state shows it; on a tick, the earlier of the two (HudShotTickFromTime).
    int Earliest() const { return IsOnTick() ? (int)std::round(ticks) : (int)std::ceil(ticks); }
};

static DerivedTicks Derive(double time, float magnitudeOf, double interval) {
    float magnitude = std::fabs(magnitudeOf);
    double step = (std::nextafter(magnitude, INFINITY) - magnitude) / interval;
    return {time / interval, 2.0 * std::max(0.01, step)};
}

float HudShotCycle(float lastShotTime, int nextAttackTick, float nextAttackRatio, float tickInterval) {
    double interval = HudTickIntervalOrDefault(tickInterval);
    double cycle = ((double)nextAttackTick + nextAttackRatio) * interval - lastShotTime;
    if (!(cycle >= kHudMinShotCycle && cycle <= kHudMaxShotCycle)) {
        return -1.f;
    }
    // Every gun's cycle is a multiple of 0.5 ms (MM_1, 4 Nov 2026), while the last shot time's float error late in a
    // match is about 0.1 ms: snapped, the error is gone. One off the grid keeps its own value.
    double snapped = std::round(cycle / kHudShotCycleGrid) * kHudShotCycleGrid;
    return (float)(std::fabs(cycle - snapped) <= kHudShotCycleGrid / 4 ? snapped : cycle);
}

HudShotSpan HudShotSpanOf(const HudShotUpdate& update, int index, float tickInterval) {
    double interval = HudTickIntervalOrDefault(tickInterval);
    int newest = HudShotTickFromTime(update.newestTime, tickInterval, update.tickWithout);
    if (update.shots <= 1 || index >= update.shots - 1) {
        return {newest, newest, newest};
    }
    int later = update.shots - 1 - index;

    // From the newest shot and the reading before the update only: always true. The earlier shot is on a tick of its
    // own (no gun fires twice in 3 ticks), the newest's at the latest.
    int last = newest - 1;
    int first = update.tickWithout >= 0 ? update.tickWithout + 1 : last - kHudMaxShotGapTicks;
    if (update.previousTime >= 0.f) {
        first = std::max(first, HudShotTickFromTime(update.previousTime, tickInterval) + 1);
    }
    int likely = last;

    // With the cycle: the latest it can be is the time a spray would put it on, the earliest the one after the shot
    // before the update. A cycle that leaves no tick between them is wrong (a reload or switch moved the next attack):
    // the bounds above stand.
    bool hasCycleBounds = false;
    int readyTick = -1;  // the oldest shot's: the tick the gun could fire again after the shot before the update
    if (update.cycle > 0.f) {
        DerivedTicks latest =
            Derive((double)update.newestTime - later * (double)update.cycle, update.newestTime, interval);
        int sprayTick = latest.Earliest();
        // On a tick, the next is possible too (HudShotTickFromTime).
        int cycleLast = std::min(last, sprayTick + (latest.IsOnTick() ? 1 : 0));
        int cycleFirst = first;
        if (update.previousTime >= 0.f) {
            int earliest =
                Derive((double)update.previousTime + (index + 1) * (double)update.cycle, update.newestTime, interval)
                    .Earliest();
            cycleFirst = std::max(cycleFirst, earliest);
            readyTick = index == 0 ? earliest : -1;
        }
        if (update.tickWithout >= 0) {
            cycleFirst =
                std::max(cycleFirst, update.tickWithout + 1 + (int)std::floor(index * (double)update.cycle / interval));
        }
        if (cycleFirst <= cycleLast && sprayTick >= cycleFirst) {
            first = cycleFirst;
            last = cycleLast;
            likely = sprayTick;
            hasCycleBounds = true;
        }
    }
    if (first >= last) {
        return {last, last, last};
    }

    auto fireAt = [&](int tick, bool* isHeld) {
        int bit = tick - update.fireFrom;
        if (bit < 0 || bit >= kHudTickBits || (update.fireKnown >> bit & 1) == 0) {
            return false;
        }
        *isHeld = (update.fireHeld >> bit & 1) != 0;
        return true;
    };
    // Fire held from the earliest tick through the newest shot's: a spray, the shot a cycle per later shot before the
    // newest.
    if (hasCycleBounds) {
        bool isSpray = true;
        for (int tick = first; tick <= newest && isSpray; tick++) {
            bool isHeld = false;
            isSpray = fireAt(tick, &isHeld) && isHeld;
        }
        if (isSpray) {
            return {likely, likely, last};
        }
    }
    // The oldest shot, once the gun is ready again (the shot before the update and the cycle say when): it fires when
    // fire is pressed, or the moment it's ready with fire held. Only a tick with one of those can be the shot's; just
    // one such tick is. Later shots wait for the one before them, whose moment isn't known.
    if (!hasCycleBounds || index != 0 || readyTick < 0 || first < readyTick) {
        return {likely, first, last};
    }
    int found = -1;
    int candidates = 0;
    for (int tick = first; tick <= last; tick++) {
        bool isHeld = false;
        bool wasHeld = false;
        if (!fireAt(tick, &isHeld) || !fireAt(tick - 1, &wasHeld)) {
            return {likely, first, last};
        }
        bool isPress = isHeld && !wasHeld;
        // Held from before: only on the tick it became ready. Held from before a later tick, it would have fired
        // earlier, in the reading without it.
        bool isReady = isHeld && wasHeld && tick == readyTick;
        if (isPress || isReady) {
            found = tick;
            candidates++;
        }
    }
    if (candidates == 1) {
        return {found, found, found};
    }
    return {likely, first, last};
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
    // The speed is this against every limit it may have been fired with.
    auto isForAll = [&](float speed, HudSpeedAccuracy accuracy) {
        for (int i = 0; i < limitCount; i++) {
            if (HudSpeedAccuracyFor(speed, limits[i].threshold) != accuracy) {
                return false;
            }
        }
        return true;
    };

    if (shotTick == after.tick) {
        if (after.isOnGround < 0) {
            return HudShotVerdict::Unknown;
        }
        if (after.isOnGround == 0) {
            return HudShotVerdict::InAir;
        }
        return isForAll(after.speed, HudSpeedAccuracy::Accurate)     ? HudShotVerdict::Accurate
               : isForAll(after.speed, HudSpeedAccuracy::Moving)     ? HudShotVerdict::Moving
               : isForAll(after.speed, HudSpeedAccuracy::Borderline) ? HudShotVerdict::Borderline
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
            if (bit < 0 || bit >= kHudTickBits || (movementTicks >> bit & 1) != 0) {
                total += kHudMaxSpeedRisePerTick;
            }
        }
        return total;
    };
    if (isForAll(before.speed + rise(before.tick, shotTick), HudSpeedAccuracy::Accurate)) {
        return HudShotVerdict::Accurate;
    }
    float lowest = after.speed - rise(shotTick, after.tick);
    if (isForAll(lowest < 0.f ? 0.f : lowest, HudSpeedAccuracy::Moving)) {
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
    float tickInterval = tickInterval_;
    *this = HudShotTracker();
    tickInterval_ = tickInterval;
}

const HudShotMarker& HudShotTracker::Marker(int i) const { return markers_[(markerStart_ + i) % kHudShotMarkers]; }

const HudShotSummary* HudShotTracker::BurstAt(int tick) const {
    if (summary_.hasShot && tick >= summary_.tick) {
        return &summary_;
    }
    for (int i = burstCount_ - 1; i >= 0; i--) {
        const HudShotSummary& burst = bursts_[(burstStart_ + i) % kHudKeptBursts];
        if (tick >= burst.tick) {
            return &burst;
        }
    }
    return nullptr;
}

const HudShotSummary* HudLandedBurst(const HudShotTracker& tracker, int landedShotTick) {
    if (landedShotTick < 0) {
        return nullptr;
    }
    const HudShotSummary* burst = tracker.BurstAt(landedShotTick);
    return burst != nullptr && burst->tick >= landedShotTick - kHudLandedSlackTicks ? burst : nullptr;
}

void HudFormatShotTiming(const HudShotSummary& summary, float tickInterval, char* out, size_t size) {
    if (size == 0) {
        return;
    }
    out[0] = '\0';
    if (!summary.hasShot || summary.verdict == HudShotVerdict::Unknown ||
        summary.verdict == HudShotVerdict::Borderline) {
        return;
    }

    float interval = HudTickIntervalOrDefault(tickInterval);
    auto milliseconds = [&](int ticks) { return (int)std::lround(ticks * interval * 1000.f); };
    bool isRecovering = summary.verdict == HudShotVerdict::Recovering;
    int ticks = HudTimingTicks(summary);
    if (HudIsTimingBefore(summary.verdict)) {
        if (ticks < 0 || (isRecovering && summary.freshCause == HudFreshCause::None)) {
            return;
        }
        // "tagged": the CS word for a hit slowing a player. The hit stopped them, not their keys. Recovering: what
        // put the fresh penalty on the gun ("landed", "drew", "scoped").
        const char* how = isRecovering            ? HudFreshCauseVerb(summary.freshCause)
                          : summary.isStopFromHit ? "tagged"
                                                  : "stopped";
        if (ticks == 0) {
            snprintf(out, size, "%s just before", how);
        } else if (milliseconds(ticks) >= 1000) {
            snprintf(out, size, "%s %.1f s before", how, ticks * interval);
        } else {
            snprintf(out, size, "%s %d ms before", how, milliseconds(ticks));
        }
        return;
    }

    if (ticks == kHudKeptMoving) {
        snprintf(out, size, "no stop within 0.5 s");
    } else if (ticks > 0) {
        snprintf(out, size, "%d ms too early", milliseconds(ticks));
    }
}
