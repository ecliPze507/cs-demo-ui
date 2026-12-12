#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <string>

#include "hud_shots.h"
#include "hud_speed_history.h"
#include "hud_weapon.h"
#include "hud_weapon_speeds.generated.h"

TEST_CASE("Detector: a magazine going down is shots") {
    HudShotDetector detector;
    CHECK(detector.Update(100, 5, 0x1234, 30) == 0);
    CHECK(detector.Update(101, 5, 0x1234, 29) == 1);
    CHECK(detector.Update(102, 5, 0x1234, 29) == 0);
    CHECK(detector.Update(104, 5, 0x1234, 27) == 2);
}

TEST_CASE("Detector: reloads, switches and jumps aren't shots") {
    HudShotDetector detector;
    detector.Update(100, 5, 0x1234, 3);
    CHECK(detector.Update(101, 5, 0x1234, 30) == 0);
    CHECK(detector.Update(102, 5, 0x1234, 29) == 1);
    CHECK(detector.Update(103, 5, 0x9999, 7) == 0);
    CHECK(detector.Update(104, 5, 0x9999, 6) == 1);
    CHECK(detector.Update(105, 6, 0x9999, 5) == 0);
    CHECK(detector.Update(140, 6, 0x9999, 4) == 0);
    CHECK(detector.Update(120, 6, 0x9999, 3) == 0);
    CHECK(detector.Update(121, 6, 0x9999, 2) == 1);
}

TEST_CASE("Detector: an update spanning many ticks at fast playback still counts its shots") {
    HudShotDetector detector;
    detector.Update(1000, 5, 0x1234, 20, true, 10.f);
    CHECK(detector.Update(1020, 5, 0x1234, 18, true, 10.3f) == 2);
    CHECK(detector.Update(1052, 5, 0x1234, 9, true, 10.8f) == 9);
    CHECK(detector.Update(1085, 5, 0x1234, 8, true, 11.3f) == 0);
    CHECK(detector.Update(1093, 5, 0x1234, 0, true, 11.4f) == 0);
}

TEST_CASE("Detector: too large a drop is a state jump, not shots") {
    HudShotDetector detector;
    detector.Update(100, 5, 0x1234, 30);
    CHECK(detector.Update(101, 5, 0x1234, 30 - kHudMaxShotsPerUpdate) == kHudMaxShotsPerUpdate);
    CHECK(detector.Update(102, 5, 0x1234, 30 - kHudMaxShotsPerUpdate - 6) == 0);
}

TEST_CASE("Detector: no magazine, nothing to follow") {
    HudShotDetector detector;
    detector.Update(100, 5, 0x1234, -1);
    CHECK(detector.Update(101, 5, 0x1234, -1) == 0);
    CHECK(detector.Update(102, 5, 0x1234, 1) == 0);
    CHECK(detector.Update(103, 5, 0x1234, 0) == 1);
    detector.Reset();
    CHECK(detector.Update(104, 5, 0x1234, 0) == 0);
}

TEST_CASE("Detector: a shot on the tick a reload ends counts, by the last shot time") {
    HudShotDetector detector;
    CHECK(detector.Update(100, 5, 0x1234, 1, true, 10.f) == 0);
    CHECK(detector.Update(101, 5, 0x1234, 0, true, 11.f) == 1);
    CHECK(detector.Update(102, 5, 0x1234, 4, true, 12.f) == 1);
    CHECK(detector.Update(103, 5, 0x1234, 3, true, 13.f) == 1);
    CHECK(detector.Update(104, 5, 0x1234, 5, true, 13.f) == 0);
    CHECK(detector.Update(105, 5, 0x1234, 4) == 1);
    CHECK(detector.Update(106, 5, 0x1234, 5) == 0);
    CHECK(detector.Update(107, 5, 0x9999, 30, true, 20.f) == 0);
}

TEST_CASE("Detector: TrueView's predicted shot, rolled back, then the demo's, counts once") {
    HudShotDetector detector;
    CHECK(detector.Update(100, 5, 0x1234, 20, true, 10.f) == 0);
    CHECK(detector.Update(101, 5, 0x1234, 19, true, 11.f) == 1);
    CHECK(detector.Update(102, 5, 0x1234, 20, true, 10.f) == 0);
    CHECK(detector.Update(103, 5, 0x1234, 19, true, 11.f) == 0);
    CHECK(detector.Update(104, 5, 0x1234, 18, true, 12.f) == 1);
    CHECK(detector.Update(105, 5, 0x1234, 17, true, 13.f) == 1);
    CHECK(detector.Update(106, 5, 0x1234, 18, true, 12.f) == 0);
    CHECK(detector.Update(107, 5, 0x1234, 16, true, 14.f) == 1);
    CHECK(detector.Update(108, 5, 0x1234, 15, true, 15.f) == 1);
    CHECK(detector.Update(108, 5, 0x5678, -1) == 0);
    CHECK(detector.Update(109, 5, 0x1234, 16, true, 14.f) == 0);
    CHECK(detector.Update(110, 5, 0x1234, 15, true, 15.f) == 0);
    CHECK(detector.Update(50, 5, 0x1234, 20, true, 5.f) == 0);
    CHECK(detector.Update(51, 5, 0x1234, 19, true, 6.f) == 1);
    CHECK(detector.Update(52, 6, 0x1234, 20, true, 5.f) == 0);
    CHECK(detector.Update(53, 6, 0x1234, 19, true, 6.f) == 1);
}

TEST_CASE("Detector: the weapon put away can be read once more on a switch") {
    HudShotDetector detector;
    CHECK_FALSE(detector.IsFollowing(5));
    detector.Update(100, 5, 0x1234, 30);
    CHECK(detector.IsFollowing(5));
    CHECK_FALSE(detector.IsFollowing(6));
    CHECK(detector.Weapon() == 0x1234);
    CHECK(detector.Update(101, 5, detector.Weapon(), 29) == 1);
    CHECK(detector.Update(101, 5, 0x5678, -1) == 0);
    CHECK_FALSE(detector.IsFollowing(5));
}

TEST_CASE("Verdict: in air first, then the threshold, borderline within the slack of it") {
    CHECK(HudShotVerdictFor(10.f, 73.1f, true) == HudShotVerdict::Accurate);
    CHECK(HudShotVerdictFor(73.04f, 73.1f, true) == HudShotVerdict::Accurate);
    CHECK(HudShotVerdictFor(73.1f, 73.1f, true) == HudShotVerdict::Borderline);
    CHECK(HudShotVerdictFor(73.100006f, 73.1f, true) == HudShotVerdict::Borderline);
    CHECK(HudShotVerdictFor(76.508f, 76.5f, true) == HudShotVerdict::Borderline);
    CHECK(HudShotVerdictFor(73.06f, 73.1f, true) == HudShotVerdict::Borderline);
    CHECK(HudShotVerdictFor(73.14f, 73.1f, true) == HudShotVerdict::Borderline);
    CHECK(HudShotVerdictFor(73.111f, 73.1f, true) == HudShotVerdict::Borderline);
    CHECK(HudShotVerdictFor(73.16f, 73.1f, true) == HudShotVerdict::Moving);
    CHECK(HudShotVerdictFor(76.61f, 76.5f, true) == HudShotVerdict::Moving);
    CHECK(HudShotVerdictFor(73.5f, 73.1f, true) == HudShotVerdict::Moving);
    CHECK(HudShotVerdictFor(0.f, 73.1f, false) == HudShotVerdict::InAir);
    CHECK(std::string(HudShotVerdictName(HudShotVerdict::InAir)) == "in_air");
    CHECK(std::string(HudShotVerdictName(HudShotVerdict::Borderline)) == "borderline");
    CHECK(HudShotVerdictFor(73.1f, 73.1f, false) == HudShotVerdict::InAir);
    CHECK(HudShotVerdictFor(73.1f, 73.1f, -1) == HudShotVerdict::Unknown);
}

static std::string Timing(const HudBurst& summary);

static void Run(HudShotTracker& tracker, int firstTick, int lastTick, float speed, bool isOnGround = true) {
    for (int tick = firstTick; tick <= lastTick; tick++) {
        tracker.Update(tick, speed, 70.f, true, isOnGround, 0);
    }
}

TEST_CASE("Tracker: an accurate shot knows how long the player had been accurate") {
    HudShotTracker tracker;
    Run(tracker, 1, 10, 200.f);
    Run(tracker, 11, 13, 40.f);
    tracker.Update(14, 30.f, 70.f, true, true, 1);
    const HudBurst& shot = tracker.LatestBurst();
    REQUIRE(shot.hasShot);
    CHECK(shot.verdict == HudShotVerdict::Accurate);
    CHECK(shot.tick == 14);
    CHECK(shot.speed == 30.f);
    CHECK(shot.ticksAccurateBefore == 3);
    CHECK(shot.burstShots == 1);
    REQUIRE(tracker.MarkerCount() == 1);
    CHECK(tracker.Marker(0).tick == 14);
}

TEST_CASE("Tracker: accurate since before tracking began is unknown") {
    HudShotTracker tracker;
    Run(tracker, 1, 20, 0.f);
    tracker.Update(21, 0.f, 70.f, true, true, 1);
    CHECK(tracker.LatestBurst().ticksAccurateBefore == -1);
}

TEST_CASE("Tracker: a shot that hurt an enemy keeps that, whatever its verdict, for the graph's white line") {
    HudShotTracker tracker;
    Run(tracker, 1, 10, 200.f);
    HudShotGame game;
    game.hitsEnemy = 1;
    tracker.Update(11, 150.f, 70.f, true, true, 1, {true, 70.f}, false, {}, &game);
    REQUIRE(tracker.MarkerCount() == 1);
    CHECK(tracker.Marker(0).verdict == HudShotVerdict::Moving);
    CHECK(tracker.Marker(0).hitsEnemy == 1);
    CHECK(tracker.LastAdded().hitsEnemy == 1);
    game.hitsEnemy = 0;
    tracker.Update(12, 150.f, 70.f, true, true, 1, {true, 70.f}, false, {}, &game);
    CHECK(tracker.Marker(1).hitsEnemy == 0);
    tracker.Update(13, 150.f, 70.f, true, true, 1);
    CHECK(tracker.Marker(2).hitsEnemy == -1);
    CHECK(tracker.LastAdded().hitsEnemy == -1);
}

TEST_CASE("Tracker: a moving shot learns later how early it was") {
    HudShotTracker tracker;
    Run(tracker, 1, 10, 200.f);
    tracker.Update(11, 150.f, 70.f, true, true, 1);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Moving);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingPending);
    Run(tracker, 12, 12, 90.f);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingPending);
    Run(tracker, 13, 13, 60.f);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == 2);
    Run(tracker, 14, 20, 200.f);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == 2);
}

TEST_CASE("Tracker: a player who keeps moving gets 'no stop within 0.5 s'") {
    HudShotTracker tracker;
    tracker.Update(1, 250.f, 70.f, true, true, 1);
    Run(tracker, 2, 1 + kHudLateStopTicks, 250.f);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingPending);
    Run(tracker, 2 + kHudLateStopTicks, 2 + kHudLateStopTicks, 250.f);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudKeptMoving);
}

TEST_CASE("Tracker: after a switch the stop is timed by the gun's limit, not the new item's or a knife's none") {
    // An AK's moving shot on 11, then from 12 a Glock (a higher limit) or a knife (none). 78 u/s is over the AK's.
    for (uint16_t other : {(uint16_t)4, (uint16_t)507}) {
        bool hasLimit = other == 4;
        float limit = hasLimit ? 81.6f : 0.f;
        HudRecoveryInput ak;
        ak.itemDef = 7;
        ak.heldItemDef = 7;
        HudRecoveryInput switched = ak;
        switched.heldItemDef = other;
        HudShotTracker tracker;
        for (int tick = 1; tick <= 10; tick++) {
            tracker.Update(tick, 200.f, 73.1f, true, 1, 0, {true, 73.1f}, false, ak);
        }
        tracker.Update(11, 200.f, 73.1f, true, 1, 1, {true, 73.1f}, false, ak);
        tracker.Update(12, 78.f, limit, hasLimit, 1, 0, {hasLimit, limit}, false, switched);
        CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingPending);
        tracker.Update(13, 50.f, limit, hasLimit, 1, 0, {hasLimit, limit}, false, switched);
        CHECK(tracker.LatestBurst().ticksUntilAccurate == 2);
    }
}

TEST_CASE("Tracker: with the gun back in hand, each tick's own limit again") {
    HudRecoveryInput awp;
    awp.itemDef = 9;
    awp.heldItemDef = 9;
    HudRecoveryInput knife = awp;
    knife.heldItemDef = 507;
    HudShotTracker tracker;
    tracker.Update(1, 120.f, 34.f, true, 1, 0, {true, 34.f}, false, awp);
    tracker.Update(2, 120.f, 34.f, true, 1, 1, {true, 34.f}, false, awp);
    tracker.Update(3, 60.f, 0.f, false, 1, 0, {false, 0.f}, false, knife);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingPending);
    // Unscoped, the AWP's own limit is 68: 60 u/s is under it.
    tracker.Update(4, 60.f, 68.f, true, 1, 0, {true, 68.f}, false, awp);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == 2);
}

TEST_CASE("Tracker: at 128 ticks, a CS:GO demo's rate, the windows keep their length in time") {
    CHECK(HudScaledTicks(kHudLateStopTicks, kHudDefaultTickInterval) == kHudLateStopTicks);
    CHECK(HudScaledTicks(kHudLateStopTicks, 0.f) == kHudLateStopTicks);
    CHECK(HudScaledTicks(kHudLateStopTicks, 1.f / 128.f) == 2 * kHudLateStopTicks);

    HudShotTracker moving;
    moving.SetTickInterval(1.f / 128.f);
    moving.Update(1, 250.f, 70.f, true, true, 1);
    Run(moving, 2, 1 + 2 * kHudLateStopTicks, 250.f);
    CHECK(moving.LatestBurst().ticksUntilAccurate == kHudTimingPending);
    Run(moving, 2 + 2 * kHudLateStopTicks, 2 + 2 * kHudLateStopTicks, 250.f);
    CHECK(moving.LatestBurst().ticksUntilAccurate == kHudKeptMoving);

    HudShotTracker bursts;
    bursts.SetTickInterval(1.f / 128.f);
    Run(bursts, 1, 10, 0.f);
    bursts.Update(11, 0.f, 70.f, true, true, 1);
    bursts.Update(11 + 2 * kHudFallbackBurstGapTicks, 150.f, 70.f, true, true, 1);
    CHECK(bursts.LatestBurst().tick == 11);
    CHECK(bursts.LatestBurst().burstShots == 2);
    bursts.Update(12 + 4 * kHudFallbackBurstGapTicks, 150.f, 70.f, true, true, 1);
    CHECK(bursts.LatestBurst().tick == 12 + 4 * kHudFallbackBurstGapTicks);
}

TEST_CASE("Tracker: a stop first seen past 0.5 s is no stop, as on a CS:GO demo with every other tick") {
    HudShotTracker tracker;
    tracker.SetTickInterval(1.f / 128.f);
    tracker.Update(0, 250.f, 70.f, true, true, 1);
    for (int tick = 2; tick <= 2 * kHudLateStopTicks; tick += 2) {
        tracker.Update(tick, 250.f, 70.f, true, true, 0);
    }
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingPending);
    tracker.Update(2 * kHudLateStopTicks + 2, 10.f, 70.f, true, true, 0);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudKeptMoving);

    HudShotTracker inTime;
    inTime.SetTickInterval(1.f / 128.f);
    inTime.Update(0, 250.f, 70.f, true, true, 1);
    inTime.Update(2, 250.f, 70.f, true, true, 0);
    inTime.Update(4, 10.f, 70.f, true, true, 0);
    CHECK(inTime.LatestBurst().ticksUntilAccurate == 4);
}

TEST_CASE("Tracker: a borderline shot has no timing, and borderline ticks aren't accurate") {
    HudShotTracker tracker;
    Run(tracker, 1, 10, 200.f);
    Run(tracker, 11, 20, 70.f);
    tracker.Update(21, 70.f, 70.f, true, true, 1);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Borderline);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingUnknown);
    CHECK(Timing(tracker.LatestBurst()).empty());
    Run(tracker, 22, 30, 70.f);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingUnknown);
    Run(tracker, 31, 33, 40.f);
    tracker.Update(34 + kHudFallbackBurstGapTicks, 30.f, 70.f, true, true, 1);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Accurate);
    CHECK(tracker.LatestBurst().ticksAccurateBefore == 3 + kHudFallbackBurstGapTicks);

    HudShotTracker late;
    late.Update(1, 250.f, 70.f, true, true, 1);
    Run(late, 2, 2 + kHudLateStopTicks, 70.f);
    CHECK(late.LatestBurst().ticksUntilAccurate == kHudKeptMoving);
}

TEST_CASE("Tracker: in the air is never accurate, even standing still") {
    HudShotTracker tracker;
    Run(tracker, 1, 5, 20.f, false);
    tracker.Update(6, 20.f, 70.f, true, false, 1);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::InAir);
    Run(tracker, 7, 9, 20.f, false);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingPending);
    Run(tracker, 10, 10, 20.f, true);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == 4);
}

TEST_CASE("Tracker: shots close together are one burst, described by its first shot") {
    HudShotTracker tracker;
    Run(tracker, 1, 10, 0.f);
    tracker.Update(11, 0.f, 70.f, true, true, 1);
    tracker.Update(17, 50.f, 70.f, true, true, 1);
    tracker.Update(23, 120.f, 70.f, true, true, 1);
    const HudBurst& burst = tracker.LatestBurst();
    CHECK(burst.tick == 11);
    CHECK(burst.verdict == HudShotVerdict::Accurate);
    CHECK(burst.burstShots == 3);
    CHECK(tracker.MarkerCount() == 3);
    CHECK(tracker.Marker(2).verdict == HudShotVerdict::Moving);

    tracker.Update(23 + kHudFallbackBurstGapTicks + 1, 150.f, 70.f, true, true, 1);
    CHECK(tracker.LatestBurst().tick == 23 + kHudFallbackBurstGapTicks + 1);
    CHECK(tracker.LatestBurst().burstShots == 1);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Moving);
}

TEST_CASE("Tracker: weapons without a threshold are ignored, a repeated tick adds its shots") {
    HudShotTracker tracker;
    tracker.Update(1, 0.f, 0.f, false, true, 1);
    CHECK_FALSE(tracker.LatestBurst().hasShot);
    tracker.Update(2, 0.f, 70.f, true, true, 1);
    tracker.Update(2, 0.f, 70.f, true, true, 2);
    CHECK(tracker.LatestBurst().burstShots == 3);
    CHECK(tracker.MarkerCount() == 3);
}

TEST_CASE("Tracker: keeps the newest markers, Clear forgets everything") {
    HudShotTracker tracker;
    for (int tick = 1; tick <= kHudShotMarkers + 10; tick++) {
        tracker.Update(tick, 0.f, 70.f, true, true, 1);
    }
    CHECK(tracker.MarkerCount() == kHudShotMarkers);
    CHECK(tracker.Marker(0).tick == 11);
    CHECK(tracker.Marker(kHudShotMarkers - 1).tick == kHudShotMarkers + 10);
    tracker.Clear();
    CHECK(tracker.MarkerCount() == 0);
    CHECK_FALSE(tracker.LatestBurst().hasShot);
}

TEST_CASE("Unknown ground state: neither accurate nor not (measurement spec G5)") {
    CHECK(HudShotVerdictFor(10.f, 73.1f, -1) == HudShotVerdict::Unknown);
    CHECK(HudShotVerdictFor(300.f, 73.1f, -1) == HudShotVerdict::Unknown);
    CHECK(std::string(HudShotVerdictName(HudShotVerdict::Unknown)) == "unknown");

    HudShotTracker tracker;
    Run(tracker, 1, 20, 0.f);
    tracker.Update(21, 0.f, 70.f, true, -1, 1);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Unknown);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingUnknown);
    CHECK(Timing(tracker.LatestBurst()).empty());

    tracker.Clear();
    Run(tracker, 1, 10, 0.f);
    tracker.Update(11, 0.f, 70.f, true, -1, 0);
    Run(tracker, 12, 20, 0.f);
    tracker.Update(21, 0.f, 70.f, true, 1, 1);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Accurate);
    CHECK(tracker.LatestBurst().ticksAccurateBefore == -1);
    CHECK(Timing(tracker.LatestBurst()).empty());

    tracker.Clear();
    Run(tracker, 1, 10, 200.f);
    tracker.Update(11, 200.f, 70.f, true, 1, 1);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingPending);
    tracker.Update(12, 200.f, 70.f, true, -1, 0);
    Run(tracker, 13, 20, 0.f);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingUnknown);
    CHECK(Timing(tracker.LatestBurst()).empty());
}

static std::string Timing(const HudBurst& summary) {
    char text[64];
    HudFormatShotTiming(summary, 1.f / 64.f, text, sizeof(text));
    return text;
}

TEST_CASE("Timing text") {
    HudBurst shot;
    CHECK(Timing(shot).empty());
    shot.hasShot = true;
    shot.verdict = HudShotVerdict::Accurate;
    shot.ticksAccurateBefore = 3;
    CHECK(Timing(shot) == "stopped 47 ms before");
    shot.ticksAccurateBefore = 0;
    CHECK(Timing(shot) == "stopped just before");
    shot.ticksAccurateBefore = 96;
    CHECK(Timing(shot) == "stopped 1.5 s before");
    shot.ticksAccurateBefore = -1;
    CHECK(Timing(shot).empty());

    shot.verdict = HudShotVerdict::Moving;
    shot.ticksUntilAccurate = kHudTimingPending;
    CHECK(Timing(shot).empty());
    shot.ticksUntilAccurate = 2;
    CHECK(Timing(shot) == "31 ms too early");
    shot.ticksUntilAccurate = kHudKeptMoving;
    CHECK(Timing(shot) == "no stop within 0.5 s");
}

TEST_CASE("Tracker: a shot is judged by the limit it was fired with") {
    HudShotTracker tracker;
    Run(tracker, 1, 10, 50.f);
    tracker.Update(11, 50.f, 68.f, true, 1, 1, HudShotLimit{true, 34.f});
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Moving);
    CHECK(tracker.LatestBurst().threshold == 34.f);
    tracker.Clear();
    Run(tracker, 1, 10, 0.f);
    tracker.Update(11, 0.f, 0.f, false, 1, 1, HudShotLimit{true, 73.1f});
    CHECK(tracker.LatestBurst().hasShot);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Accurate);
}

TEST_CASE("Shot tick: the last shot time rounded up to a tick, one exactly on a tick is that tick (spec G15)") {
    const float interval = 1.f / 64.f;
    CHECK(HudShotTickFromTime(100.f * interval, interval) == 100);
    CHECK(HudShotTickFromTime(100.6f * interval, interval) == 101);
    CHECK(HudShotTickFromTime(100.99f * interval, interval) == 101);
    CHECK(HudShotTickFromTime(100.013f * interval, interval) == 101);
    CHECK(HudShotTickFromTime(1145.55f, interval) == 73316);
    CHECK(HudShotTickFromTime(76124.31f * interval, interval) == 76125);
    CHECK(HudShotTickFromTime(73315.f * interval, interval) == 73315);
    CHECK(HudShotTickFromTime(std::nextafter(73315.f * interval, 2000.f), interval) == 73316);
    CHECK(HudShotTickFromTime(std::nextafter(73315.f * interval, 0.f), interval) == 73315);
    CHECK(HudShotTickFromTime(std::nextafter(288825.f * interval, 9000.f), interval) == 288826);
    CHECK(HudShotTickFromTime(std::nextafter(301842.f * interval, 9000.f), interval) == 301843);
    CHECK(HudShotTickFromTime(std::nextafter(301842.f * interval, 0.f), interval) == 301842);
    CHECK(HudShotTickFromTime(std::nextafter(73315.f * interval, 2000.f), interval, 73315) == 73316);
    CHECK(HudShotTickFromTime(std::nextafter(73315.f * interval, 0.f), interval, 73315) == 73315);
}

TEST_CASE("Shot tick: a time on a tick is the next tick's when a reading of that tick didn't show it") {
    const float interval = 1.f / 64.f;
    CHECK(HudShotTickFromTime(671.375f, interval, 42967) == 42968);
    CHECK(HudShotTickFromTime(671.375f, interval, 42968) == 42969);
    CHECK(HudShotTickFromTime(671.375f, interval) == 42968);
    CHECK(HudShotTickFromTime(42968.4f * interval, interval, 42968) == 42969);
    CHECK(HudShotTickFromTime(42968.4f * interval, interval, 42969) == 42969);
}

static HudStateSample Sample(int tick, float speed, int isOnGround = 1, float threshold = 73.1f) {
    HudStateSample sample;
    sample.isValid = true;
    sample.tick = tick;
    sample.speed = speed;
    sample.isOnGround = isOnGround;
    sample.limit = {true, threshold};
    return sample;
}

TEST_CASE("Verdict between readings: only what the speed limits on acceleration prove") {
    const uint64_t allKeys = ~0ull;
    const uint64_t noKeys = 0;
    CHECK(HudShotVerdictBetween(Sample(99, 0.f), Sample(100, 50.f), 100, allKeys) == HudShotVerdict::Accurate);
    CHECK(HudShotVerdictBetween(Sample(99, 0.f, 1, 34.f), Sample(100, 50.f, 1, 68.f), 100, allKeys) ==
          HudShotVerdict::Moving);
    CHECK(HudShotVerdictBetween(Sample(94, 0.f, 1, 34.f), Sample(100, 50.f, 1, 68.f), 100, allKeys) ==
          HudShotVerdict::Unknown);
    CHECK(HudShotVerdictBetween(Sample(100, 10.f), Sample(107, 200.f), 102, allKeys) == HudShotVerdict::Accurate);
    CHECK(HudShotVerdictBetween(Sample(100, 10.f), Sample(107, 100.f), 104, allKeys) == HudShotVerdict::Unknown);
    CHECK(HudShotVerdictBetween(Sample(100, 10.f), Sample(107, 10.f), 104, noKeys) == HudShotVerdict::Accurate);
    CHECK(HudShotVerdictBetween(Sample(100, 250.f), Sample(107, 200.f), 104, allKeys) == HudShotVerdict::Moving);
    CHECK(HudShotVerdictBetween(Sample(100, 250.f), Sample(107, 120.f), 103, allKeys) == HudShotVerdict::Unknown);
    CHECK(HudShotVerdictBetween(Sample(100, 250.f, 0), Sample(107, 240.f, 0), 103, allKeys) == HudShotVerdict::InAir);
    CHECK(HudShotVerdictBetween(Sample(100, 0.f, 1), Sample(107, 240.f, 0), 103, allKeys) == HudShotVerdict::Unknown);
    CHECK(HudShotVerdictBetween(HudStateSample(), Sample(107, 0.f), 103, allKeys) == HudShotVerdict::Unknown);
    CHECK(HudShotVerdictBetween(Sample(99, 73.1f), Sample(100, 73.1f), 100, allKeys) == HudShotVerdict::Borderline);
    CHECK(HudShotVerdictBetween(Sample(100, 73.1f), Sample(103, 73.1f), 102, allKeys) == HudShotVerdict::Unknown);
    CHECK(HudShotVerdictBetween(Sample(100, 73.1f), Sample(103, 73.1f), 102, noKeys) == HudShotVerdict::Unknown);
    CHECK(HudShotVerdictBetween(Sample(100, 73.04f), Sample(103, 73.f), 102, noKeys) == HudShotVerdict::Accurate);
}

TEST_CASE("Tracker: a shot on a tick the game skipped has no timing, and a gap forgets the stop") {
    HudShotTracker tracker;
    Run(tracker, 1, 10, 0.f);
    tracker.AddShot(8, 0.f, 70.f, HudShotVerdict::Accurate, 1, false);
    CHECK(tracker.LatestBurst().hasShot);
    CHECK(tracker.LatestBurst().tick == 8);
    CHECK_FALSE(tracker.LatestBurst().isTickRead);
    CHECK(Timing(tracker.LatestBurst()).empty());
    CHECK(tracker.MarkerCount() == 1);

    tracker.Clear();
    Run(tracker, 1, 10, 200.f);
    tracker.Update(11, 200.f, 70.f, true, 1, 1);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingPending);
    tracker.MarkGap();
    Run(tracker, 18, 20, 0.f);
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingUnknown);

    tracker.Clear();
    Run(tracker, 1, 10, 0.f);
    tracker.MarkGap();
    Run(tracker, 17, 20, 0.f);
    tracker.Update(21, 0.f, 70.f, true, 1, 1);
    CHECK(tracker.LatestBurst().ticksAccurateBefore == -1);
}

TEST_CASE("State history: the readings around a shot, also when its magazine showed an update late") {
    HudStateHistory history;
    CHECK(history.Newest() == nullptr);
    history.Push(Sample(100, 0.f));
    history.Push(Sample(104, 10.f));
    history.Push(Sample(108, 20.f));
    HudStateSample before, after;
    REQUIRE(history.Around(103, &before, &after));
    CHECK(before.tick == 100);
    CHECK(after.tick == 104);
    REQUIRE(history.Around(108, &before, &after));
    CHECK(after.tick == 108);
    CHECK_FALSE(history.Around(100, &before, &after));
    CHECK_FALSE(history.Around(109, &before, &after));
    CHECK_FALSE(history.IsTickByTick());
    history.Push(Sample(109, 25.f));
    CHECK(history.IsTickByTick());
    history.Push(Sample(110, 30.f));
    CHECK_FALSE(history.Around(103, &before, &after));
    history.Push(Sample(110, 31.f));
    CHECK(history.Newest()->speed == 31.f);
    history.Push(Sample(107, 5.f));
    CHECK(history.Newest()->tick == 110);
    CHECK(history.Newest()->speed == 31.f);
    history.Push(Sample(50, 0.f));
    CHECK(history.Newest()->tick == 50);
    CHECK_FALSE(history.Around(105, &before, &after));
}

static void HoldFire(HudShotUpdate& update, int from, int to) {
    for (int tick = from; tick <= to; tick++) {
        update.fireHeld |= 1ull << (tick - update.fireFrom);
    }
}

TEST_CASE("Shots of one update: the earlier one a cycle before the newest, after the one before (G15)") {
    const float dt = 1.f / 64.f;
    HudShotUpdate mac10;
    mac10.shots = 2;
    mac10.newestTime = 1386.25f;
    mac10.cycle = 0.075f;
    mac10.previousTime = 1386.1001f;
    mac10.tickWithout = 88712;
    HudShotSpan earlier = HudShotSpanOf(mac10, 0, dt);
    CHECK(earlier.likeliest == 88716);
    CHECK(earlier.first == 88716);
    CHECK(earlier.last == 88716);
    HudShotSpan newest = HudShotSpanOf(mac10, 1, dt);
    CHECK(newest.likeliest == 88720);
    CHECK(newest.first == 88720);

    HudShotUpdate m4;
    m4.shots = 2;
    m4.newestTime = 1707.5227f;
    m4.cycle = 0.09f;
    m4.previousTime = 1707.3427f;
    m4.tickWithout = 109274;
    earlier = HudShotSpanOf(m4, 0, dt);
    CHECK(earlier.likeliest == 109276);
    CHECK(earlier.first == earlier.last);
}

TEST_CASE("Shots of one update: the start of a spray, exact only with fire held through") {
    const float dt = 1.f / 64.f;
    HudShotUpdate ak;
    ak.shots = 2;
    ak.newestTime = 10.05f;
    ak.cycle = 0.1f;
    ak.tickWithout = 633;
    ak.fireFrom = 620;
    HudShotSpan span = HudShotSpanOf(ak, 0, dt);
    CHECK(span.likeliest == 637);
    CHECK(span.first == 634);
    CHECK(span.last == 637);

    ak.fireKnown = ~0ull;
    HoldFire(ak, 634, 644);
    span = HudShotSpanOf(ak, 0, dt);
    CHECK(span.first == 637);
    CHECK(span.last == 637);

    ak.fireHeld &= ~(1ull << (640 - ak.fireFrom));
    span = HudShotSpanOf(ak, 0, dt);
    CHECK(span.first == 634);
    CHECK(span.last == 637);

    ak.fireHeld = 0;
    HoldFire(ak, 634, 644);
    ak.fireKnown &= ~(1ull << (642 - ak.fireFrom));
    CHECK(HudShotSpanOf(ak, 0, dt).first == 634);
}

TEST_CASE("Shots of one update: a press of the fire key places a tap, once the gun is ready") {
    const float dt = 1.f / 64.f;
    HudShotUpdate glock;
    glock.shots = 2;
    glock.newestTime = 10.5f;
    glock.cycle = 0.15f;
    glock.previousTime = 10.f;
    glock.tickWithout = 652;
    glock.fireFrom = 640;
    glock.fireKnown = ~0ull;
    HoldFire(glock, 658, 660);
    HoldFire(glock, 670, 672);
    HudShotSpan span = HudShotSpanOf(glock, 0, dt);
    CHECK(span.likeliest == 658);
    CHECK(span.first == 658);
    CHECK(span.last == 658);

    HoldFire(glock, 662, 662);
    span = HudShotSpanOf(glock, 0, dt);
    CHECK(span.first == 653);
    CHECK(span.last == 663);
    CHECK(span.likeliest == 663);
}

TEST_CASE("Shots of one update: fire held since before the gun was ready fires when it is") {
    const float dt = 1.f / 64.f;
    HudShotUpdate glock;
    glock.shots = 2;
    glock.newestTime = 10.5f;
    glock.cycle = 0.15f;
    glock.previousTime = 10.f;
    glock.tickWithout = 645;
    glock.fireFrom = 640;
    glock.fireKnown = ~0ull;
    HoldFire(glock, 648, 652);
    HoldFire(glock, 670, 672);
    HudShotSpan span = HudShotSpanOf(glock, 0, dt);
    CHECK(span.first == 650);
    CHECK(span.last == 650);
}

TEST_CASE("Shots of one update: without a cycle, or a wrong one, only the readings bound it") {
    const float dt = 1.f / 64.f;
    HudShotUpdate update;
    update.shots = 2;
    update.newestTime = 10.05f;
    update.tickWithout = 633;
    HudShotSpan span = HudShotSpanOf(update, 0, dt);
    CHECK(span.first == 634);
    CHECK(span.last == 643);
    CHECK(span.likeliest == 643);

    update.cycle = 0.5f;
    span = HudShotSpanOf(update, 0, dt);
    CHECK(span.first == 634);
    CHECK(span.last == 643);

    update.cycle = -1.f;
    update.previousTime = 10.f;
    CHECK(HudShotSpanOf(update, 0, dt).first == 641);
}

TEST_CASE("Shots of one update: three in a spray, each a cycle apart") {
    const float dt = 1.f / 64.f;
    HudShotUpdate p90;
    p90.shots = 3;
    p90.newestTime = 20.3f;
    p90.cycle = 0.07f;
    p90.previousTime = 20.09f;
    p90.tickWithout = 1288;
    CHECK(HudShotSpanOf(p90, 0, dt).first == 1291);
    CHECK(HudShotSpanOf(p90, 0, dt).last == 1291);
    CHECK(HudShotSpanOf(p90, 1, dt).first == 1295);
    CHECK(HudShotSpanOf(p90, 1, dt).last == 1295);
    CHECK(HudShotSpanOf(p90, 2, dt).likeliest == 1300);
}

TEST_CASE("Shots of one update: a spray shot on a tick may be that tick's or the next's") {
    const float dt = 1.f / 64.f;
    HudShotUpdate update;
    update.shots = 2;
    update.newestTime = 1.125f;
    update.cycle = 0.0625f;
    update.tickWithout = 65;
    update.fireFrom = 60;
    update.fireKnown = ~0ull;
    HoldFire(update, 60, 72);
    HudShotSpan span = HudShotSpanOf(update, 0, dt);
    CHECK(span.likeliest == 68);
    CHECK(span.first == 68);
    CHECK(span.last == 69);
}

TEST_CASE("Cycle: from the next attack, snapped to the 0.5 ms grid; implausible ones unknown") {
    const float dt = 1.f / 64.f;
    CHECK(HudShotCycle(158.01727f, 10117, 0.585f, dt) == doctest::Approx(0.07f).epsilon(1e-6));
    CHECK(HudShotCycle(158.01727f, 10117, 0.585f, dt) == (float)(140 * kHudShotCycleGrid));
    CHECK(HudShotCycle(158.01727f, 10100, 0.f, dt) == -1.f);
    CHECK(HudShotCycle(158.01727f, 10400, 0.f, dt) == -1.f);
}

TEST_CASE("Cycle: every gun's is plausible, on the 0.5 ms grid and longer than kHudMinShotTicks") {
    for (const HudWeapon& weapon : kHudWeaponSpeeds) {
        if (!HudWeaponShowsThreshold(weapon.category)) {
            continue;
        }
        CAPTURE(weapon.className);
        for (float cycle : weapon.cycle) {
            CHECK(cycle >= kHudMinShotCycle);
            CHECK(cycle <= kHudMaxShotCycle);
            CHECK(cycle / kHudDefaultTickInterval > kHudMinShotTicks);
            double grids = cycle / kHudShotCycleGrid;
            CHECK(std::fabs(grids - std::round(grids)) < 1e-3);
        }
    }
}

TEST_CASE("Tracker: the markers and bursts kept cover the longest graph with the fastest gun") {
    float fastestCycle = kHudMaxShotCycle;
    float shortestBurst = kHudMaxShotCycle;
    for (const HudWeapon& weapon : kHudWeaponSpeeds) {
        if (!HudWeaponShowsThreshold(weapon.category)) {
            continue;
        }
        const HudWeaponRecovery& recovery = weapon.recovery;
        float shortestRecovery = std::min({recovery.stand, recovery.standFinal, recovery.crouch, recovery.crouchFinal});
        for (float cycle : weapon.cycle) {
            fastestCycle = std::min(fastestCycle, cycle);
            shortestBurst = std::min(shortestBurst, std::max(shortestRecovery, cycle));
        }
    }
    double graphSeconds = kHudHistoryTicks * (double)kHudDefaultTickInterval;
    CHECK(kHudShotMarkers >= std::ceil(graphSeconds / fastestCycle));
    CHECK(kHudKeptBursts >= std::ceil(graphSeconds / shortestBurst));
}

TEST_CASE("Detector: the shot counted before an update, for placing that update's shots") {
    HudShotDetector detector;
    detector.Update(100, 5, 0x1234, 30, true, 1.f);
    CHECK(detector.PreviousShotTime() == -1.f);
    CHECK(detector.Update(110, 5, 0x1234, 29, true, 1.1f) == 1);
    CHECK(detector.PreviousShotTime() == 1.f);
    CHECK(detector.Update(130, 5, 0x1234, 27, true, 1.4f) == 2);
    CHECK(detector.PreviousShotTime() == doctest::Approx(1.1f));
}
