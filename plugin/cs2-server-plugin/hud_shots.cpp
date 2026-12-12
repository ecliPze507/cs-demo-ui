#include "hud_shots.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "hud_ticks.h"
#include "hud_weapon.h"

int HudShotDetector::Update(int demoTick, int pawnIndex, uint32_t weapon, int clip, bool hasLastShotTime,
                            float lastShotTime) {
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
    if (isContinuous && counted != nullptr && lastShotTime < counted->lastShotTime) {
        tick_ = demoTick;
        return 0;
    }
    int shots = 0;
    int maxShots = std::max(kHudMaxShotsPerUpdate, isContinuous ? (demoTick - tick_) / kHudMinShotTicks + 1 : 0);
    if (isContinuous && clip >= 0 && clip < clip_ && clip_ - clip <= maxShots) {
        shots = clip_ - clip;
    } else if (isContinuous && clip > clip_ && hasLastShotTime && hasLastShotTime_ && lastShotTime != lastShotTime_) {
        shots = 1;
    }
    if (shots > 0 && counted != nullptr && lastShotTime <= counted->lastShotTime) {
        shots = 0;
    }
    if (hasLastShotTime && (counted == nullptr || lastShotTime > counted->lastShotTime)) {
        NoteCounted(weapon, lastShotTime);
    }
    hasLastShotTime_ = hasLastShotTime;
    lastShotTime_ = lastShotTime;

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
        bool isAccurate =
            hasThreshold && isOnGround > 0 && HudSpeedAccuracyFor(speed, threshold) == HudSpeedAccuracy::Accurate;
        if (!isAccurate) {
            accurateSinceTick_ = -1;
        } else if (accurateSinceTick_ == -1) {
            accurateSinceTick_ = tick;
            isAccurateSinceKnown_ = lastTick_ != -1 && !isPreviousTickUnknown_;
            isAccurateSinceHit_ = isHit;
        }
        isPreviousTickUnknown_ = isGroundUnknown;
        heldBeforeItemDef_ = heldItemDef_;
        heldItemDef_ = recovery.heldItemDef;

        if (latestBurst_.hasShot && latestBurst_.verdict != HudShotVerdict::Accurate &&
            latestBurst_.verdict != HudShotVerdict::Recovering &&
            latestBurst_.ticksUntilAccurate == kHudTimingPending) {
            // Another item's limit, or a knife's none, says nothing about the gun: time the stop by the gun's.
            bool isOtherItem = burstItemDef_ != 0 && heldItemDef_ != 0 && heldItemDef_ != burstItemDef_;
            bool isStopped =
                isOtherItem ? isOnGround > 0 && HudSpeedAccuracyFor(speed, burstLimit_) == HudSpeedAccuracy::Accurate
                            : isAccurate;
            // Past 0.5 s first: CS:GO demos with a snapshot every other tick can skip the tick at 0.5 s.
            if (tick - latestBurst_.tick > HudScaledTicks(kHudLateStopTicks, tickInterval_)) {
                latestBurst_.ticksUntilAccurate = kHudKeptMoving;
            } else if (isOtherItem ? isOnGround < 0 : isGroundUnknown) {
                latestBurst_.ticksUntilAccurate = kHudTimingUnknown;
            } else if (isStopped) {
                latestBurst_.ticksUntilAccurate = tick - latestBurst_.tick;
            }
        }
        lastTick_ = tick;
    }

    if (shots <= 0 || !shotLimit.hasThreshold) {
        return;
    }
    float shotThreshold =
        game != nullptr && game->hasThreshold && !shotLimit.isUnknown ? game->threshold : shotLimit.threshold;
    HudShotVerdict verdict =
        shotLimit.isUnknown ? HudShotVerdict::Unknown : HudShotVerdictFor(speed, shotThreshold, isOnGround);
    AddShots(tick, speed, shotThreshold, shotLimit.threshold, verdict, shots, true, shotLimit.isUnknown,
             recovery.itemDef, recovery.weaponMode, game);
}

void HudShotTracker::AddShot(int tick, float speed, float threshold, HudShotVerdict verdict, int shots, bool isTickRead,
                             uint16_t itemDef, int weaponMode, const HudShotGame* game) {
    if (shots > 0) {
        AddShots(tick, speed, threshold, threshold, verdict, shots, isTickRead, false, itemDef, weaponMode, game);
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
    isPreviousTickUnknown_ = true;
    if (latestBurst_.hasShot && latestBurst_.ticksUntilAccurate == kHudTimingPending) {
        latestBurst_.ticksUntilAccurate = kHudTimingUnknown;
    }
}

HudJudgedShot HudJudgeBurstShot(HudRecoveryClock& clock, int tick, HudShotVerdict bySpeed, const HudWeapon* weapon,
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

void HudShotTracker::AddShots(int tick, float speed, float threshold, float limitBefore, HudShotVerdict verdict,
                              int shots, bool isTickRead, bool isLimitUnknown, uint16_t itemDef, int weaponMode,
                              const HudShotGame* game) {
    const HudWeapon* weapon = itemDef != 0 ? FindHudWeapon(itemDef) : nullptr;
    HudBurstStart start;
    lastAdded_ = HudJudgeBurstShot(recovery_, tick, verdict, weapon, weaponMode, shots, tickInterval_, game, &start);
    lastShotStart_ = start;
    bool isNewBurst = !latestBurst_.hasShot || start != HudBurstStart::Continues;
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
        latestBurst_.burstShots += shots;
        return;
    }

    if (latestBurst_.hasShot) {
        int index = (burstStart_ + burstCount_) % kHudKeptBursts;
        if (burstCount_ < kHudKeptBursts) {
            burstCount_++;
        } else {
            burstStart_ = (burstStart_ + 1) % kHudKeptBursts;
        }
        bursts_[index] = latestBurst_;
    }
    // The tick before's item and limit: the gun can be gone on the shot's own tick (switch, death, dropped scope).
    burstItemDef_ = heldBeforeItemDef_ != 0 ? heldBeforeItemDef_ : heldItemDef_;
    burstLimit_ = limitBefore;
    latestBurst_ = HudBurst();
    static_cast<HudJudgedShot&>(latestBurst_) = lastAdded_;
    latestBurst_.hasShot = true;
    latestBurst_.speed = speed;
    latestBurst_.threshold = threshold;
    latestBurst_.burstShots = shots;
    latestBurst_.isTickRead = isTickRead;
    latestBurst_.isLimitUnknown = isLimitUnknown;
    if (!isTickRead) {
        latestBurst_.ticksUntilAccurate = kHudTimingUnknown;
    } else if (first == HudShotVerdict::Accurate || first == HudShotVerdict::Recovering) {
        bool isKnown = isAccurateSinceKnown_ && accurateSinceTick_ >= 0;
        latestBurst_.ticksAccurateBefore = isKnown ? tick - accurateSinceTick_ : -1;
        latestBurst_.isStopFromHit = isKnown && isAccurateSinceHit_;
        latestBurst_.ticksUntilAccurate = first == HudShotVerdict::Recovering ? kHudTimingUnknown : -1;
    } else if (first == HudShotVerdict::Unknown || first == HudShotVerdict::Borderline) {
        latestBurst_.ticksUntilAccurate = kHudTimingUnknown;
    } else {
        latestBurst_.ticksUntilAccurate = kHudTimingPending;
    }
}

int HudShotTickFromTime(float lastShotTime, float tickInterval, int tickWithout) {
    double interval = HudTickIntervalOrDefault(tickInterval);
    double ticks = lastShotTime / interval;
    double whole = std::ceil(ticks - 1e-6);
    int tick = (int)whole;
    if (std::fabs(ticks - whole) <= 1e-6 && tickWithout == tick) {
        tick++;
    }
    return tick;
}

struct DerivedTicks {
    double ticks;
    double slack;
    bool IsOnTick() const { return std::fabs(ticks - std::round(ticks)) <= slack; }
    int Earliest() const { return IsOnTick() ? (int)std::round(ticks) : (int)std::ceil(ticks); }
};

static constexpr double kDerivedTimeFloatSteps = 2.0;
static constexpr double kMinFloatStepTicks = 0.01;

static DerivedTicks Derive(double time, float magnitudeOf, double interval) {
    float magnitude = std::fabs(magnitudeOf);
    double step = (std::nextafter(magnitude, INFINITY) - magnitude) / interval;
    return {time / interval, kDerivedTimeFloatSteps * std::max(kMinFloatStepTicks, step)};
}

float HudShotCycle(float lastShotTime, int nextAttackTick, float nextAttackRatio, float tickInterval) {
    double interval = HudTickIntervalOrDefault(tickInterval);
    double cycle = ((double)nextAttackTick + nextAttackRatio) * interval - lastShotTime;
    if (!(cycle >= kHudMinShotCycle && cycle <= kHudMaxShotCycle)) {
        return -1.f;
    }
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

    int last = newest - 1;
    int first = update.tickWithout >= 0 ? update.tickWithout + 1 : last - kHudMaxShotGapTicks;
    if (update.previousTime >= 0.f) {
        first = std::max(first, HudShotTickFromTime(update.previousTime, tickInterval) + 1);
    }
    int likely = last;

    bool hasCycleBounds = false;
    int readyTick = -1;
    if (update.cycle > 0.f) {
        DerivedTicks latest =
            Derive((double)update.newestTime - later * (double)update.cycle, update.newestTime, interval);
        int sprayTick = latest.Earliest();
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
    int snapshotTicks = recovery_.SnapshotTicks();
    *this = HudShotTracker();
    tickInterval_ = tickInterval;
    recovery_.SetSnapshotTicks(snapshotTicks);
}

const HudShotMarker& HudShotTracker::Marker(int i) const { return markers_[(markerStart_ + i) % kHudShotMarkers]; }

const HudBurst* HudShotTracker::BurstAt(int tick) const {
    if (latestBurst_.hasShot && tick >= latestBurst_.tick) {
        return &latestBurst_;
    }
    for (int i = burstCount_ - 1; i >= 0; i--) {
        const HudBurst& burst = bursts_[(burstStart_ + i) % kHudKeptBursts];
        if (tick >= burst.tick) {
            return &burst;
        }
    }
    return nullptr;
}

const HudBurst* HudLandedBurst(const HudShotTracker& tracker, int landedShotTick) {
    if (landedShotTick < 0) {
        return nullptr;
    }
    const HudBurst* burst = tracker.BurstAt(landedShotTick);
    return burst != nullptr && burst->tick >= landedShotTick - kHudLandedSlackTicks ? burst : nullptr;
}

void HudFormatShotTiming(const HudBurst& summary, float tickInterval, char* out, size_t size) {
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
