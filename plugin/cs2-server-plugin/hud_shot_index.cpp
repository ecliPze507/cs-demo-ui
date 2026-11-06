#include "hud_shot_index.h"

#include <algorithm>

#include "hud_history_store.h"
#include "hud_velocity.h"

const char* HudMoveKeysName(HudMoveKeys keys) {
    switch (keys) {
        case HudMoveKeys::Holding:
            return "holding";
        case HudMoveKeys::Gliding:
            return "gliding";
        case HudMoveKeys::CounterStrafing:
            return "counter_strafing";
        case HudMoveKeys::Other:
            return "other";
        default:
            return "unknown";
    }
}

HudMoveKeys HudMoveKeysFor(const uint64_t* keys, const bool* known, int count) {
    if (count <= 0) {
        return HudMoveKeys::Unknown;
    }
    for (int i = 0; i < count; i++) {
        if (!known[i]) {
            return HudMoveKeys::Unknown;
        }
    }
    // InputBitMask_t: A and D, W and S. Each pair is one axis of movement.
    constexpr uint64_t kAxes[2][2] = {{0x200, 0x400}, {0x8, 0x10}};
    bool isCounter = false;
    bool isHolding = false;
    bool isGliding = false;
    for (const auto& axis : kAxes) {
        bool hasFirst = false;
        bool hasSecond = false;
        for (int i = 0; i < count; i++) {
            hasFirst = hasFirst || (keys[i] & axis[0]) != 0;
            hasSecond = hasSecond || (keys[i] & axis[1]) != 0;
        }
        uint64_t heldAtShot = keys[count - 1] & (axis[0] | axis[1]);
        // How long the key held at the shot had been held, unbroken.
        int heldTicks = 0;
        for (int i = count - 1; heldAtShot != 0 && i >= 0 && (keys[i] & heldAtShot) == heldAtShot; i--) {
            heldTicks++;
        }
        if (hasFirst && hasSecond && (heldAtShot == 0 || heldTicks <= kHudCounterStrafeTicks)) {
            isCounter = true;  // both ways, the second press still braking or just let go: a counter-strafe
        } else if (heldAtShot != 0) {
            // One way, or the other way held longer than a counter-strafe takes to stop: running again (a strafe
            // back and forth). Checked against the speed: it held or rose on 92% of these shots' last tick.
            isHolding = true;
        } else if (hasFirst || hasSecond) {
            isGliding = true;  // one way, let go before the shot
        }
    }
    return isCounter   ? HudMoveKeys::CounterStrafing
           : isHolding ? HudMoveKeys::Holding
           : isGliding ? HudMoveKeys::Gliding
                       : HudMoveKeys::Other;
}

void HudBurstIndexer::FillContext(HudIndexedBurst* burst, int tick) const {
    uint64_t keys[kHudMoveKeysWindow];
    bool known[kHudMoveKeysWindow];
    for (int i = 0; i < kHudMoveKeysWindow; i++) {
        int t = tick - (kHudMoveKeysWindow - 1) + i;
        const Recent& recent = recent_[((t % kHudMoveKeysWindow) + kHudMoveKeysWindow) % kHudMoveKeysWindow];
        known[i] = recent.tick == t && recent.hasKeys;
        keys[i] = known[i] ? recent.keys : 0;
    }
    burst->keys = HudMoveKeysFor(keys, known, kHudMoveKeysWindow);
    auto speedAt = [&](int t) {
        const Recent& recent = recent_[((t % kHudMoveKeysWindow) + kHudMoveKeysWindow) % kHudMoveKeysWindow];
        return recent.tick == t ? recent.speed : -1.f;
    };
    burst->speedBefore1 = speedAt(tick - 1);
    burst->speedBefore2 = speedAt(tick - 2);
}

void HudBurstIndexer::Restart() {
    tracker_.Clear();
    hasPrevious_ = false;
    pawn_ = -1;
    isLatestOpen_ = false;
}

void HudBurstIndexer::Add(const HudFileRecord& record, int tick, const HudFileShot* shot) {
    // A tick the file has nothing for the player on: the demo skipped it (a server hitch leaves a tick or two out for
    // everyone), or no velocity came. Live, the game never shows such a tick and the panel marks a gap: a burst goes on
    // across it, and the timing around it isn't known (MM_4 has them mid-spray: restarting there split 15 bursts, 5 Nov
    // 2026). So they're skipped here and the next tick sees the gap.
    if (!record.isPresent || (record.isAlive && !record.hasVelocity)) {
        return;
    }
    // A shot fired on the tick its shooter died (version 5: the game's record has it; 105 in the corpus, the shot
    // report counts them): judged on that tick, with the stretch it belongs to, before the death ends it. Live, the
    // HUD never sees these (the weapon is dropped in the same update).
    if (!record.isAlive && shot != nullptr && shot->isShooterDying && record.shots > 0 && hasPrevious_ &&
        tick == previousTick_ + 1 && (pawn_ == -1 || record.pawnIndex == pawn_)) {
        // The tick before's ground, stance and speed: the dead pawn's flags are cleared on its death tick.
        HudFileRecord dying = record;
        dying.isAlive = true;
        dying.hasVelocity = true;
        dying.vx = previousRecord_.vx;
        dying.vy = previousRecord_.vy;
        dying.isOnGround = previousRecord_.isOnGround;
        dying.isCrouched = previousRecord_.isCrouched;
        AddJudged(dying, tick, shot);
    }
    // Dead, or another pawn: the stretch ends, as it does live and in a restore (HudRestoreGraph). A burst still
    // waiting for its stop keeps kHudTimingPending. So does a jump longer than a seek's (HandleSeek in hud_state.cpp).
    if (!record.isAlive || (pawn_ != -1 && record.pawnIndex != pawn_) ||
        (hasPrevious_ && tick - previousTick_ > kHudMaxTickJump)) {
        Restart();
    } else if (hasPrevious_ && tick != previousTick_ + 1) {
        tracker_.MarkGap();
    }
    if (!record.isAlive) {
        return;
    }
    AddJudged(record, tick, shot);
}

void HudBurstIndexer::AddJudged(const HudFileRecord& record, int tick, const HudFileShot* shot) {
    pawn_ = record.pawnIndex;
    Recent& recent = recent_[((tick % kHudMoveKeysWindow) + kHudMoveKeysWindow) % kHudMoveKeysWindow];
    recent.tick = tick;
    recent.hasKeys = record.hasButtons;
    recent.keys = record.buttons;
    recent.speed = HudFileSpeed(record);

    // The record a live frame would have made, its shots judged by the tick before's limit (HudShotLimit), and by the
    // game's own record of them when the file has it.
    HudShotGame game;
    bool hasGame = shot != nullptr && record.shots > 0;
    if (hasGame) {
        bool isBefore = hasPrevious_ && previousTick_ == tick - 1;
        game = HudJudgeFileShot(*shot, record, isBefore ? &previousRecord_ : nullptr, tickInterval_);
    }
    HudTickRecord made = HudRecordFromFile(record, tick, 0, hasPrevious_ ? &previousLimit_ : nullptr,
                                           hasPrevious_ ? &previousGun_ : nullptr, hasGame ? &game : nullptr);
    const HudTrackerCall& call = made.calls[0];
    tracker_.Update(call.tick, call.speed, call.threshold, call.hasThreshold, call.isOnGround, call.shots,
                    call.shotLimit, call.isHit, call.recovery, call.hasGame ? &call.game : nullptr);
    previousLimit_ = made.limit;
    previousGun_ = made.gun;
    previousRecord_ = record;
    hasPrevious_ = true;
    previousTick_ = tick;

    const HudShotSummary& summary = tracker_.Summary();
    if (!summary.hasShot) {
        return;
    }
    bool isNew = !isLatestOpen_ || bursts_.back().fileTick != summary.tick;
    if (isNew) {
        bursts_.push_back(HudIndexedBurst());
        bursts_.back().itemDef = record.itemDef;
        bursts_.back().isInMatch = record.isInMatch;
        FillContext(&bursts_.back(), summary.tick);
        isLatestOpen_ = true;
    }
    // The latest burst as the shot row has it now: its shot count and timing settle over the next ticks.
    HudIndexedBurst& burst = bursts_.back();
    burst.fileTick = summary.tick;
    burst.verdict = summary.verdict;
    burst.shots = summary.burstShots;
    burst.ticksAccurateBefore = summary.ticksAccurateBefore;
    burst.ticksUntilAccurate = summary.ticksUntilAccurate;
    burst.isStopFromHit = summary.isStopFromHit;
    burst.speed = summary.speed;
    burst.threshold = summary.threshold;
    burst.isFromRecord = summary.isFromRecord;
    burst.freshCause = summary.freshCause;
    burst.freshTicks = summary.freshTicks;
    burst.isPunched = summary.isPunched;
    burst.punchDegrees = summary.punchDegrees;
    burst.hasPunchTimes = summary.hasPunchTimes;
    burst.punchShotTicks = summary.punchShotTicks;
    burst.punchCleanTicks = summary.punchCleanTicks;
    burst.punchGoneTicks = summary.punchGoneTicks;
}

bool HudIndexBursts(const HudHistoryFile& file, int player, std::vector<HudIndexedBurst>* out) {
    out->clear();
    if (!file.IsOpen() || player < 0 || player >= file.PlayerCount()) {
        return false;
    }
    // In chunks: a 66-minute map is 252,000 ticks, 6 MB of one player's records.
    constexpr int kChunkTicks = 8192;
    HudBurstIndexer indexer;
    if (file.TickInterval() > 0.f) {
        indexer.SetTickInterval(file.TickInterval());
    }
    std::vector<HudFileRecord> records;
    for (int from = file.FirstTick(); from <= file.LastTick(); from += kChunkTicks) {
        int to = std::min(from + kChunkTicks - 1, file.LastTick());
        if (!file.Read(player, from, to, &records)) {
            return false;
        }
        for (size_t i = 0; i < records.size(); i++) {
            int tick = from + (int)i;
            const HudFileShot* shot = records[i].shots > 0 ? file.ShotAt(player, tick) : nullptr;
            indexer.Add(records[i], tick, shot);
        }
    }
    *out = indexer.Bursts();
    return true;
}

int HudPreviousBadShot(const std::vector<int>& demoTicks, int tick, int landed) {
    // The last one before the shot landed on; else the last at or before the tick on screen.
    auto end = landed >= 0 ? std::lower_bound(demoTicks.begin(), demoTicks.end(), landed)
                           : std::upper_bound(demoTicks.begin(), demoTicks.end(), tick);
    return end == demoTicks.begin() ? -1 : *(end - 1);
}

int HudNextBadShot(const std::vector<int>& demoTicks, int tick, int landed) {
    auto next = std::upper_bound(demoTicks.begin(), demoTicks.end(), landed >= 0 ? landed : tick);
    return next == demoTicks.end() ? -1 : *next;
}

int HudBadShotPosition(const std::vector<int>& demoTicks, int tick, int landed) {
    return (int)(std::upper_bound(demoTicks.begin(), demoTicks.end(), landed >= 0 ? landed : tick) - demoTicks.begin());
}

HudLanding HudLandingFor(int shotTick) {
    HudLanding landing;
    landing.seekTick = shotTick - kHudLandLeadTicks > 0 ? shotTick - kHudLandLeadTicks : 0;
    landing.pauseTick = shotTick + kHudLateStopTicks;
    return landing;
}

bool HudKeepsLandedShot(int landedShotTick, int tick, bool isLanding) {
    if (landedShotTick < 0) {
        return false;
    }
    return isLanding || (tick >= landedShotTick - kHudLandLeadTicks - 64 && tick <= landedShotTick + 192);
}

void HudLandingTracker::Start(int shotTick, int tickOnScreen) {
    Start(HudLandingFor(shotTick), shotTick, tickOnScreen);
}

void HudLandingTracker::Start(const HudLanding& landing, int anchorTick, int tickOnScreen) {
    *this = HudLandingTracker();
    isActive_ = true;
    shotTick_ = anchorTick;
    landing_ = landing;
    isFresh_ = true;
    needsSeek_ = tickOnScreen > landing_.seekTick;
}

HudLandingStep HudLandingTracker::Update(int tick, bool isSeek, bool isSkipping, bool isPaused,
                                         double secondsSinceStart) {
    if (!isActive_) {
        return HudLandingStep::None;
    }
    if (secondsSinceStart > kHudLandingTimeoutSeconds) {
        isActive_ = false;
        return HudLandingStep::TimedOut;
    }
    if (isFresh_) {
        isFresh_ = false;
        return HudLandingStep::None;
    }
    hasSeenSeek_ = hasSeenSeek_ || isSeek;
    if (isSkipping || isPaused) {
        return HudLandingStep::None;
    }
    if (!hasReachedLeadIn_) {
        // The frames before the seek lands still show the old tick: only a tick in the lead-in counts as arrived.
        if (!needsSeek_ || hasSeenSeek_) {
            hasReachedLeadIn_ = tick >= landing_.seekTick - 8 && tick < landing_.pauseTick;
        }
        return HudLandingStep::None;
    }
    if (tick < landing_.seekTick - 64 || tick > landing_.pauseTick + 64) {
        isActive_ = false;
        return HudLandingStep::Dropped;
    }
    if (tick >= landing_.pauseTick) {
        isActive_ = false;
        return HudLandingStep::Pause;
    }
    return HudLandingStep::None;
}
