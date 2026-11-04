#include <doctest/doctest.h>

#include <cmath>
#include <string>

#include "hud_shots.h"

TEST_CASE("Detector: a magazine going down is shots") {
    HudShotDetector detector;
    CHECK(detector.Update(100, 5, 0x1234, 30) == 0);  // first sight: baseline only
    CHECK(detector.Update(101, 5, 0x1234, 29) == 1);
    CHECK(detector.Update(102, 5, 0x1234, 29) == 0);
    CHECK(detector.Update(104, 5, 0x1234, 27) == 2);  // two shots between updates
}

TEST_CASE("Detector: reloads, switches and jumps aren't shots") {
    HudShotDetector detector;
    detector.Update(100, 5, 0x1234, 3);
    CHECK(detector.Update(101, 5, 0x1234, 30) == 0);  // reload
    CHECK(detector.Update(102, 5, 0x1234, 29) == 1);
    CHECK(detector.Update(103, 5, 0x9999, 7) == 0);   // another weapon
    CHECK(detector.Update(104, 5, 0x9999, 6) == 1);
    CHECK(detector.Update(105, 6, 0x9999, 5) == 0);   // another player
    CHECK(detector.Update(140, 6, 0x9999, 4) == 0);   // updates too far apart (a seek)
    CHECK(detector.Update(120, 6, 0x9999, 3) == 0);   // backwards
    CHECK(detector.Update(121, 6, 0x9999, 2) == 1);
}

TEST_CASE("Detector: an update spanning many ticks at fast playback still counts its shots") {
    // Cache at 4x: two M4 shots 6 ticks apart in one update 20 ticks after the last (4 Nov 2026).
    HudShotDetector detector;
    detector.Update(1000, 5, 0x1234, 20, true, 10.f);
    CHECK(detector.Update(1020, 5, 0x1234, 18, true, 10.3f) == 2);
    // 32 ticks: up to 9 shots (one per 4 ticks, the fastest guns fire every 4.5).
    CHECK(detector.Update(1052, 5, 0x1234, 9, true, 10.8f) == 9);
    // Further apart: a seek, not shots.
    CHECK(detector.Update(1085, 5, 0x1234, 8, true, 11.3f) == 0);
    // Still too large a drop for the ticks: a state jump.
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
    CHECK(detector.Update(102, 5, 0x1234, 1) == 0);  // baseline
    CHECK(detector.Update(103, 5, 0x1234, 0) == 1);  // a Zeus going off
    detector.Reset();
    CHECK(detector.Update(104, 5, 0x1234, 0) == 0);
}

TEST_CASE("Detector: a shot on the tick a reload ends counts, by the last shot time") {
    HudShotDetector detector;
    CHECK(detector.Update(100, 5, 0x1234, 1, true, 10.f) == 0);
    CHECK(detector.Update(101, 5, 0x1234, 0, true, 11.f) == 1);
    // Reloaded and fired in one update: the magazine goes up, the last shot time moves.
    CHECK(detector.Update(102, 5, 0x1234, 4, true, 12.f) == 1);
    // A plain reload: up, the time stays.
    CHECK(detector.Update(103, 5, 0x1234, 3, true, 13.f) == 1);
    CHECK(detector.Update(104, 5, 0x1234, 5, true, 13.f) == 0);
    // Without the field, the magazine alone counts.
    CHECK(detector.Update(105, 5, 0x1234, 4) == 1);
    CHECK(detector.Update(106, 5, 0x1234, 5) == 0);
    // After a switch of weapon, no baseline to compare with.
    CHECK(detector.Update(107, 5, 0x9999, 30, true, 20.f) == 0);
}

TEST_CASE("Detector: TrueView's predicted shot, rolled back, then the demo's, counts once") {
    HudShotDetector detector;
    CHECK(detector.Update(100, 5, 0x1234, 20, true, 10.f) == 0);
    CHECK(detector.Update(101, 5, 0x1234, 19, true, 11.f) == 1);  // predicted
    CHECK(detector.Update(102, 5, 0x1234, 20, true, 10.f) == 0);  // put back: up, the time moved, but older
    CHECK(detector.Update(103, 5, 0x1234, 19, true, 11.f) == 0);  // the demo's own: no newer time
    CHECK(detector.Update(104, 5, 0x1234, 18, true, 12.f) == 1);  // the next shot
    // Two shots in one update after a rollback: only the one not counted yet.
    CHECK(detector.Update(105, 5, 0x1234, 17, true, 13.f) == 1);
    CHECK(detector.Update(106, 5, 0x1234, 18, true, 12.f) == 0);
    CHECK(detector.Update(107, 5, 0x1234, 16, true, 14.f) == 1);
    // Across a predicted switch away and back, the weapon's counted time is kept.
    CHECK(detector.Update(108, 5, 0x1234, 15, true, 15.f) == 1);
    CHECK(detector.Update(108, 5, 0x5678, -1) == 0);
    CHECK(detector.Update(109, 5, 0x1234, 16, true, 14.f) == 0);
    CHECK(detector.Update(110, 5, 0x1234, 15, true, 15.f) == 0);
    // A seek forgets the times: an earlier shot counts again.
    CHECK(detector.Update(50, 5, 0x1234, 20, true, 5.f) == 0);
    CHECK(detector.Update(51, 5, 0x1234, 19, true, 6.f) == 1);
    // So does another player.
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
    // Fired and switched to a grenade on the same tick: the rifle's magazine went down, then the grenade takes over.
    CHECK(detector.Update(101, 5, detector.Weapon(), 29) == 1);
    CHECK(detector.Update(101, 5, 0x5678, -1) == 0);
    CHECK_FALSE(detector.IsFollowing(5));  // grenades have no magazine
}

TEST_CASE("Verdict: in air first, then the threshold (at or below is accurate)") {
    CHECK(HudShotVerdictFor(10.f, 73.1f, true) == HudShotVerdict::Accurate);
    CHECK(HudShotVerdictFor(73.1f, 73.1f, true) == HudShotVerdict::Accurate);
    // Crouch-walking: on the threshold, a few thousandths over (M4 logs), still accurate.
    CHECK(HudShotVerdictFor(76.508f, 76.5f, true) == HudShotVerdict::Accurate);
    CHECK(HudShotVerdictFor(73.5f, 73.1f, true) == HudShotVerdict::Accurate);
    CHECK(HudShotVerdictFor(73.6f, 73.1f, true) == HudShotVerdict::Moving);
    CHECK(HudShotVerdictFor(0.f, 73.1f, false) == HudShotVerdict::InAir);
    CHECK(std::string(HudShotVerdictName(HudShotVerdict::InAir)) == "in_air");
}

static std::string Timing(const HudShotSummary& summary);

// Feeds one tick per call; shots on the last tick.
static void Run(HudShotTracker& tracker, int firstTick, int lastTick, float speed, bool isOnGround = true) {
    for (int tick = firstTick; tick <= lastTick; tick++) {
        tracker.Update(tick, speed, 70.f, true, isOnGround, 0);
    }
}

TEST_CASE("Tracker: an accurate shot knows how long the player had been accurate") {
    HudShotTracker tracker;
    Run(tracker, 1, 10, 200.f);
    Run(tracker, 11, 13, 40.f);  // accurate from tick 11
    tracker.Update(14, 30.f, 70.f, true, true, 1);
    const HudShotSummary& shot = tracker.Summary();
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
    CHECK(tracker.Summary().ticksAccurateBefore == -1);
}

TEST_CASE("Tracker: a moving shot learns later how early it was") {
    HudShotTracker tracker;
    Run(tracker, 1, 10, 200.f);
    tracker.Update(11, 150.f, 70.f, true, true, 1);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Moving);
    CHECK(tracker.Summary().ticksUntilAccurate == kHudTimingPending);
    Run(tracker, 12, 12, 90.f);
    CHECK(tracker.Summary().ticksUntilAccurate == kHudTimingPending);
    Run(tracker, 13, 13, 60.f);
    CHECK(tracker.Summary().ticksUntilAccurate == 2);
    Run(tracker, 14, 20, 200.f);  // later movement doesn't change it
    CHECK(tracker.Summary().ticksUntilAccurate == 2);
}

TEST_CASE("Tracker: a player who keeps moving gets 'no stop within 0.5 s'") {
    HudShotTracker tracker;
    tracker.Update(1, 250.f, 70.f, true, true, 1);
    Run(tracker, 2, 1 + kHudLateStopTicks, 250.f);
    CHECK(tracker.Summary().ticksUntilAccurate == kHudTimingPending);
    Run(tracker, 2 + kHudLateStopTicks, 2 + kHudLateStopTicks, 250.f);
    CHECK(tracker.Summary().ticksUntilAccurate == kHudKeptMoving);
}

TEST_CASE("Tracker: in the air is never accurate, even standing still") {
    HudShotTracker tracker;
    Run(tracker, 1, 5, 20.f, false);
    tracker.Update(6, 20.f, 70.f, true, false, 1);
    CHECK(tracker.Summary().verdict == HudShotVerdict::InAir);
    Run(tracker, 7, 9, 20.f, false);
    CHECK(tracker.Summary().ticksUntilAccurate == kHudTimingPending);
    Run(tracker, 10, 10, 20.f, true);  // lands
    CHECK(tracker.Summary().ticksUntilAccurate == 4);
}

TEST_CASE("Tracker: shots close together are one burst, described by its first shot") {
    HudShotTracker tracker;
    Run(tracker, 1, 10, 0.f);
    tracker.Update(11, 0.f, 70.f, true, true, 1);
    tracker.Update(17, 50.f, 70.f, true, true, 1);
    tracker.Update(23, 120.f, 70.f, true, true, 1);
    const HudShotSummary& burst = tracker.Summary();
    CHECK(burst.tick == 11);
    CHECK(burst.verdict == HudShotVerdict::Accurate);
    CHECK(burst.burstShots == 3);
    CHECK(tracker.MarkerCount() == 3);
    CHECK(tracker.Marker(2).verdict == HudShotVerdict::Moving);

    // A pause longer than kHudBurstGapTicks starts a new one.
    tracker.Update(23 + kHudBurstGapTicks + 1, 150.f, 70.f, true, true, 1);
    CHECK(tracker.Summary().tick == 23 + kHudBurstGapTicks + 1);
    CHECK(tracker.Summary().burstShots == 1);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Moving);
}

TEST_CASE("Tracker: weapons without a threshold are ignored, a repeated tick adds its shots") {
    HudShotTracker tracker;
    tracker.Update(1, 0.f, 0.f, false, true, 1);  // knife, Zeus
    CHECK_FALSE(tracker.Summary().hasShot);
    tracker.Update(2, 0.f, 70.f, true, true, 1);
    tracker.Update(2, 0.f, 70.f, true, true, 2);
    CHECK(tracker.Summary().burstShots == 3);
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
    CHECK_FALSE(tracker.Summary().hasShot);
}

TEST_CASE("Unknown ground state: neither accurate nor not (measurement spec G5)") {
    CHECK(HudShotVerdictFor(10.f, 73.1f, -1) == HudShotVerdict::Unknown);
    CHECK(HudShotVerdictFor(300.f, 73.1f, -1) == HudShotVerdict::Unknown);
    CHECK(std::string(HudShotVerdictName(HudShotVerdict::Unknown)) == "unknown");

    // A shot with the ground state unknown has no timing.
    HudShotTracker tracker;
    Run(tracker, 1, 20, 0.f);
    tracker.Update(21, 0.f, 70.f, true, -1, 1);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Unknown);
    CHECK(tracker.Summary().ticksUntilAccurate == kHudTimingUnknown);
    CHECK(Timing(tracker.Summary()).empty());

    // A tick of unknown ground state ends the accurate stretch, and the next one's start isn't known.
    tracker.Clear();
    Run(tracker, 1, 10, 0.f);
    tracker.Update(11, 0.f, 70.f, true, -1, 0);
    Run(tracker, 12, 20, 0.f);
    tracker.Update(21, 0.f, 70.f, true, 1, 1);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Accurate);
    CHECK(tracker.Summary().ticksAccurateBefore == -1);
    CHECK(Timing(tracker.Summary()).empty());

    // A moving shot waiting for the stop: an unknown tick ends the wait, without a timing.
    tracker.Clear();
    Run(tracker, 1, 10, 200.f);
    tracker.Update(11, 200.f, 70.f, true, 1, 1);
    CHECK(tracker.Summary().ticksUntilAccurate == kHudTimingPending);
    tracker.Update(12, 200.f, 70.f, true, -1, 0);
    Run(tracker, 13, 20, 0.f);
    CHECK(tracker.Summary().ticksUntilAccurate == kHudTimingUnknown);
    CHECK(Timing(tracker.Summary()).empty());
}

static std::string Timing(const HudShotSummary& summary) {
    char text[64];
    HudFormatShotTiming(summary, 1.f / 64.f, text, sizeof(text));
    return text;
}

TEST_CASE("Timing text") {
    HudShotSummary shot;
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
    // An AWP drops its scope on the tick it fires: 50 u/s is over the scoped limit (34), under the unscoped one (68).
    HudShotTracker tracker;
    Run(tracker, 1, 10, 50.f);
    tracker.Update(11, 50.f, 68.f, true, 1, 1, HudShotLimit{true, 34.f});
    CHECK(tracker.Summary().verdict == HudShotVerdict::Moving);
    CHECK(tracker.Summary().threshold == 34.f);
    // Switched to a grenade on the tick of the shot: the tick has no limit, the shot has the rifle's.
    tracker.Clear();
    Run(tracker, 1, 10, 0.f);
    tracker.Update(11, 0.f, 0.f, false, 1, 1, HudShotLimit{true, 73.1f});
    CHECK(tracker.Summary().hasShot);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Accurate);
}

TEST_CASE("Shot tick: the last shot time rounded up to a tick, one on a tick is that tick (measurement spec G15)") {
    const float interval = 1.f / 64.f;
    CHECK(HudShotTickFromTime(100.f * interval, interval) == 100);
    // Within a tick: shown from the next tick's state on.
    CHECK(HudShotTickFromTime(100.6f * interval, interval) == 101);
    CHECK(HudShotTickFromTime(100.99f * interval, interval) == 101);
    CHECK(HudShotTickFromTime(100.013f * interval, interval) == 101);
    CHECK(HudShotTickFromTime(1145.55f, interval) == 73316);  // 73315.2 ticks
    // From MM_1 at 4x: 76124.31 ticks was the reference's 76125.
    CHECK(HudShotTickFromTime(76124.31f * interval, interval) == 76125);
    // On a tick, a float step either side: that tick (as logged, 0.002 and 0.998 ticks off).
    CHECK(HudShotTickFromTime(73315.f * interval, interval) == 73315);
    CHECK(HudShotTickFromTime(std::nextafter(73315.f * interval, 2000.f), interval) == 73315);
    CHECK(HudShotTickFromTime(std::nextafter(73315.f * interval, 0.f), interval) == 73315);
    // Late in a long match the float's step is 0.03 ticks: still on the tick.
    CHECK(HudShotTickFromTime(std::nextafter(301842.f * interval, 9000.f), interval) == 301842);
    CHECK(HudShotTickFromTime(std::nextafter(301842.f * interval, 0.f), interval) == 301842);
}

TEST_CASE("Shot tick: a time on a tick is the next tick's when a reading of that tick didn't show it") {
    const float interval = 1.f / 64.f;
    // MM_3: two players fired at 671.375 s, tick 42968 exactly; one shot was 42968's, the other 42969's.
    CHECK(HudShotTickFromTime(671.375f, interval, 42967) == 42968);
    CHECK(HudShotTickFromTime(671.375f, interval, 42968) == 42969);
    CHECK(HudShotTickFromTime(671.375f, interval) == 42968);
    // Within a tick, the reading changes nothing: rounded up is already after it.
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
    // Read on its own tick: as always, by the limit of the tick before when that was read too.
    CHECK(HudShotVerdictBetween(Sample(99, 0.f), Sample(100, 50.f), 100, allKeys) == HudShotVerdict::Accurate);
    CHECK(HudShotVerdictBetween(Sample(99, 0.f, 1, 34.f), Sample(100, 50.f, 1, 68.f), 100, allKeys) ==
          HudShotVerdict::Moving);  // the AWP's scope drops on the shot
    CHECK(HudShotVerdictBetween(Sample(94, 0.f, 1, 34.f), Sample(100, 50.f, 1, 68.f), 100, allKeys) ==
          HudShotVerdict::Unknown);  // the tick before wasn't read: either limit
    // Standing still, a key held: 22 u/s a tick at most, so 2 ticks after a reading of 10 is under 73.
    CHECK(HudShotVerdictBetween(Sample(100, 10.f), Sample(107, 200.f), 102, allKeys) == HudShotVerdict::Accurate);
    // 4 ticks after: could be 98, so it's not proven.
    CHECK(HudShotVerdictBetween(Sample(100, 10.f), Sample(107, 100.f), 104, allKeys) == HudShotVerdict::Unknown);
    // No movement key held: the speed can't rise at all.
    CHECK(HudShotVerdictBetween(Sample(100, 10.f), Sample(107, 10.f), 104, noKeys) == HudShotVerdict::Accurate);
    // 200 u/s 3 ticks after the shot: at least 134 at the shot.
    CHECK(HudShotVerdictBetween(Sample(100, 250.f), Sample(107, 200.f), 104, allKeys) == HudShotVerdict::Moving);
    // A counter-strafe dipping under between two fast readings can't be ruled out.
    CHECK(HudShotVerdictBetween(Sample(100, 250.f), Sample(107, 120.f), 103, allKeys) == HudShotVerdict::Unknown);
    // In the air at both readings; a jump or landing in between.
    CHECK(HudShotVerdictBetween(Sample(100, 250.f, 0), Sample(107, 240.f, 0), 103, allKeys) == HudShotVerdict::InAir);
    CHECK(HudShotVerdictBetween(Sample(100, 0.f, 1), Sample(107, 240.f, 0), 103, allKeys) == HudShotVerdict::Unknown);
    // No reading before.
    CHECK(HudShotVerdictBetween(HudStateSample(), Sample(107, 0.f), 103, allKeys) == HudShotVerdict::Unknown);
}

TEST_CASE("Tracker: a shot on a tick the game skipped has no timing, and a gap forgets the stop") {
    HudShotTracker tracker;
    Run(tracker, 1, 10, 0.f);
    tracker.AddShot(8, 0.f, 70.f, HudShotVerdict::Accurate, 1, false);
    CHECK(tracker.Summary().hasShot);
    CHECK(tracker.Summary().tick == 8);
    CHECK_FALSE(tracker.Summary().isTickRead);
    CHECK(Timing(tracker.Summary()).empty());
    CHECK(tracker.MarkerCount() == 1);

    // A moving shot read on its tick, then a gap before the stop: no timing.
    tracker.Clear();
    Run(tracker, 1, 10, 200.f);
    tracker.Update(11, 200.f, 70.f, true, 1, 1);
    CHECK(tracker.Summary().ticksUntilAccurate == kHudTimingPending);
    tracker.MarkGap();
    Run(tracker, 18, 20, 0.f);
    CHECK(tracker.Summary().ticksUntilAccurate == kHudTimingUnknown);

    // After a gap, an accurate stretch's start isn't known.
    tracker.Clear();
    Run(tracker, 1, 10, 0.f);
    tracker.MarkGap();
    Run(tracker, 17, 20, 0.f);
    tracker.Update(21, 0.f, 70.f, true, 1, 1);
    CHECK(tracker.Summary().ticksAccurateBefore == -1);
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
    CHECK_FALSE(history.Around(100, &before, &after));  // nothing before it
    CHECK_FALSE(history.Around(109, &before, &after));  // after the newest
    CHECK_FALSE(history.IsTickByTick());
    history.Push(Sample(109, 25.f));
    CHECK(history.IsTickByTick());
    // Kept: the last 4; a seek back starts over; the same tick again replaces it.
    history.Push(Sample(110, 30.f));
    CHECK_FALSE(history.Around(103, &before, &after));
    history.Push(Sample(110, 31.f));
    CHECK(history.Newest()->speed == 31.f);
    // TrueView's state going back a few ticks is skipped.
    history.Push(Sample(107, 5.f));
    CHECK(history.Newest()->tick == 110);
    CHECK(history.Newest()->speed == 31.f);
    history.Push(Sample(50, 0.f));
    CHECK(history.Newest()->tick == 50);
    CHECK_FALSE(history.Around(105, &before, &after));
}
