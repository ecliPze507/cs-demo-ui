#include <doctest/doctest.h>

#include <string>

#include "hud_hits.h"
#include "hud_history_file.h"
#include "hud_history_store.h"
#include "hud_panel_model.h"
#include "hud_shots.h"

// Values from MM_2, tick 69986 on (docs/validation.md, finding 37): an AK hit at 69986, the modifier drops two ticks
// later, recovers 0.00625 a tick, and a second hit at 69993 drops it again at 69995.
TEST_CASE("Hits: a drop of the velocity modifier is a hit, recovery isn't") {
    HudHitDetector detector;
    CHECK_FALSE(detector.Update(69986, 7, true, true, 1.f));  // first reading: a baseline only
    CHECK_FALSE(detector.Update(69987, 7, true, true, 1.f));
    CHECK(detector.Update(69988, 7, true, true, 0.296712f));
    CHECK_FALSE(detector.Update(69989, 7, true, true, 0.302962f));
    CHECK_FALSE(detector.Update(69994, 7, true, true, 0.334211f));  // ticks skipped: still followed
    CHECK(detector.Update(69995, 7, true, true, 0.242132f));
    CHECK_FALSE(detector.Update(69996, 7, true, true, 0.248382f));
    // Less than kHudHitMinDrop isn't a drop.
    CHECK_FALSE(detector.Update(69997, 7, true, true, 0.247882f));
}

// FURIA vs NaVi (Ancient), YEKINDAR, 5 Nov 2026, as the HUD read it in game: an AK hit at server tick 195502 (demo tick
// 195503), then TrueView handing over states 2 or 3 ticks ahead every few ticks. Tick to tick, each step back read as a
// hit (10 false ones in these 34 ticks). Each reading is the reference's value of its own state tick.
TEST_CASE("Hits: TrueView's states ahead and back are one hit, on the hit's tick") {
    auto at = [](int state) { return state < 195502 ? 1.f : 0.272096f + 0.00625f * (float)(state - 195502); };
    // demo tick -> the state tick of the HUD's reading on its first frame
    const int states[][2] = {{195500, 195500}, {195501, 195501}, {195502, 195501}, {195503, 195505},
                             {195504, 195503}, {195505, 195507}, {195506, 195505}, {195507, 195506},
                             {195508, 195509}, {195509, 195508}, {195510, 195511}, {195511, 195510},
                             {195512, 195511}, {195513, 195512}, {195514, 195516}, {195515, 195514},
                             {195516, 195515}, {195517, 195518}, {195518, 195517}, {195519, 195518},
                             {195520, 195519}, {195521, 195523}, {195522, 195521}, {195523, 195522},
                             {195524, 195526}, {195525, 195524}, {195526, 195525}, {195527, 195528},
                             {195528, 195527}, {195529, 195531}, {195530, 195529}, {195531, 195530},
                             {195532, 195533}, {195533, 195532}};
    HudHitDetector detector;
    std::string hits;
    for (const auto& s : states) {
        if (detector.Update(s[0], 7, true, true, at(s[1]), s[1])) {
            hits += std::to_string(s[0]) + " ";
        }
    }
    CHECK(hits == "195503 ");
}

TEST_CASE("Hits: a modifier holding still after a hit isn't hit again, a lower one is") {
    // MM_1, tick 100986 on: hit, the modifier holds at 0.235882 for 5 ticks, then recovers.
    HudHitDetector detector;
    CHECK_FALSE(detector.Update(100983, 7, true, true, 1.f, 100983));
    CHECK(detector.Update(100984, 7, true, true, 0.235882f, 100984));
    for (int tick = 100985; tick <= 100989; tick++) {
        CHECK_FALSE(detector.Update(tick, 7, true, true, 0.235882f, tick));
    }
    CHECK_FALSE(detector.Update(100990, 7, true, true, 0.242132f, 100990));
    CHECK_FALSE(detector.Update(100991, 7, true, true, 0.248382f, 100991));
    CHECK(detector.Update(100992, 7, true, true, 0.2f, 100992));
}

TEST_CASE("Hits: a hit seen on a later frame of a tick goes on the next tick") {
    HudHitDetector detector;
    CHECK_FALSE(detector.Update(100, 7, true, true, 1.f, 100));
    CHECK_FALSE(detector.Update(101, 7, true, true, 1.f, 101));
    CHECK_FALSE(detector.Update(101, 7, true, true, 0.3f, 102));  // the next tick's state, on a repeat frame
    CHECK(detector.Update(102, 7, true, true, 0.30625f, 103));
    CHECK_FALSE(detector.Update(103, 7, true, true, 0.3125f, 104));
}

TEST_CASE("Hits: a tick read again keeps its first answer") {
    HudHitDetector detector;
    detector.Update(100, 7, true, true, 1.f);
    CHECK(detector.Update(101, 7, true, true, 0.3f));
    // A later frame of the same tick (the next tick's network state already in): same answer.
    CHECK(detector.Update(101, 7, true, true, 0.30625f));
    CHECK_FALSE(detector.Update(102, 7, true, true, 0.3125f));
    CHECK_FALSE(detector.Update(102, 7, true, true, 0.1f));
}

TEST_CASE("Hits: another pawn, a death, a seek or no reading start over without a hit") {
    HudHitDetector detector;
    detector.Update(100, 7, true, true, 1.f);
    CHECK_FALSE(detector.Update(101, 8, true, true, 0.3f));  // another pawn: its first reading
    CHECK_FALSE(detector.Update(102, 8, false, true, 0.2f));  // dead
    CHECK_FALSE(detector.Update(103, 8, true, true, 0.1f));   // alive again: a baseline
    CHECK_FALSE(detector.Update(90, 8, true, true, 0.05f));   // back (a seek)
    CHECK_FALSE(detector.Update(200, 8, true, true, 0.01f));  // far ahead (a seek)
    CHECK_FALSE(detector.Update(201, 8, true, false, 0.f));   // unreadable
    CHECK_FALSE(detector.Update(202, 8, true, true, 0.005f));
    CHECK_FALSE(detector.Update(203, 8, true, true, 0.0045f));  // 0.0005 down: under kHudHitMinDrop
    CHECK(detector.Update(204, 8, true, true, 0.f));
    detector.Reset();
    CHECK_FALSE(detector.Update(205, 8, true, true, 0.f));
}

namespace {

// An AK (limit 73.1) running at 200 u/s, then whatever the test feeds.
void Run(HudShotTracker& tracker, int from, int to, float speed = 200.f) {
    for (int tick = from; tick <= to; tick++) {
        tracker.Update(tick, speed, 73.1f, true, 1, 0, {true, 73.1f});
    }
}

}  // namespace

TEST_CASE("Tracker: an accurate stretch that starts on a hit's tick is the hit's stop") {
    HudShotTracker tracker;
    Run(tracker, 100, 110);
    // Hit at 111: the speed is cut from 200 to 60 on that tick.
    tracker.Update(111, 60.f, 73.1f, true, 1, 0, {true, 73.1f}, true);
    Run(tracker, 112, 124, 40.f);
    tracker.Update(125, 40.f, 73.1f, true, 1, 1, {true, 73.1f});
    const HudShotSummary& shot = tracker.Summary();
    CHECK(shot.verdict == HudShotVerdict::Accurate);
    CHECK(shot.ticksAccurateBefore == 14);
    CHECK(shot.isStopFromHit);
    char text[48];
    HudFormatShotTiming(shot, 1.f / 64.f, text, sizeof(text));
    CHECK(std::string(text) == "tagged 219 ms before");
}

TEST_CASE("Tracker: a stop of the player's own isn't tagged, nor one a tick after a hit") {
    SUBCASE("no hit") {
        HudShotTracker tracker;
        Run(tracker, 100, 110);
        Run(tracker, 111, 124, 40.f);
        tracker.Update(125, 40.f, 73.1f, true, 1, 1, {true, 73.1f});
        CHECK_FALSE(tracker.Summary().isStopFromHit);
    }
    SUBCASE("the hit cut the speed to over the limit; the player stopped the rest") {
        HudShotTracker tracker;
        Run(tracker, 100, 110);
        tracker.Update(111, 100.f, 73.1f, true, 1, 0, {true, 73.1f}, true);
        Run(tracker, 112, 124, 40.f);
        tracker.Update(125, 40.f, 73.1f, true, 1, 1, {true, 73.1f});
        CHECK(tracker.Summary().verdict == HudShotVerdict::Accurate);
        CHECK(tracker.Summary().ticksAccurateBefore == 13);
        CHECK_FALSE(tracker.Summary().isStopFromHit);
    }
    SUBCASE("hit while already accurate") {
        HudShotTracker tracker;
        Run(tracker, 100, 105);
        Run(tracker, 106, 110, 20.f);
        tracker.Update(111, 10.f, 73.1f, true, 1, 0, {true, 73.1f}, true);
        tracker.Update(112, 10.f, 73.1f, true, 1, 1, {true, 73.1f});
        CHECK(tracker.Summary().ticksAccurateBefore == 6);
        CHECK_FALSE(tracker.Summary().isStopFromHit);
    }
    SUBCASE("the stretch's start unknown: no claim either way") {
        HudShotTracker tracker;
        tracker.Update(111, 60.f, 73.1f, true, 1, 0, {true, 73.1f}, true);  // tracking starts here
        tracker.Update(112, 60.f, 73.1f, true, 1, 1, {true, 73.1f});
        CHECK(tracker.Summary().ticksAccurateBefore == -1);
        CHECK_FALSE(tracker.Summary().isStopFromHit);
    }
}

TEST_CASE("Tracker: a hit stop's text at every length") {
    HudShotSummary shot;
    shot.hasShot = true;
    shot.verdict = HudShotVerdict::Accurate;
    shot.isStopFromHit = true;
    char text[48];
    shot.ticksAccurateBefore = 0;
    HudFormatShotTiming(shot, 1.f / 64.f, text, sizeof(text));
    CHECK(std::string(text) == "tagged just before");
    shot.ticksAccurateBefore = 3;
    HudFormatShotTiming(shot, 1.f / 64.f, text, sizeof(text));
    CHECK(std::string(text) == "tagged 47 ms before");
    shot.ticksAccurateBefore = 96;
    HudFormatShotTiming(shot, 1.f / 64.f, text, sizeof(text));
    CHECK(std::string(text) == "tagged 1.5 s before");
    shot.isStopFromHit = false;
    HudFormatShotTiming(shot, 1.f / 64.f, text, sizeof(text));
    CHECK(std::string(text) == "stopped 1.5 s before");
}

TEST_CASE("Graph: a hit tick keeps its mark; a later frame of the tick doesn't change it") {
    HudSpeedHistory history;
    history.Push(100, 200.f, 0.9f, true);
    history.Push(101, 60.f, 0.3f, true, 0, false, 1, HudSpeedAccuracy::Accurate, true);
    history.Push(101, 61.f, 0.3f, true, 0, false, 1, HudSpeedAccuracy::Accurate, false);
    history.PushUndrawn(102, 0, false);
    REQUIRE(history.At(101) != nullptr);
    CHECK(history.At(101)->isHit);
    CHECK_FALSE(history.At(100)->isHit);
    CHECK_FALSE(history.At(102)->isHit);
}

TEST_CASE("History: the file's hit goes to the graph and the tracker, and a replay gives the same shot row") {
    HudFileRecord file;
    file.isPresent = true;
    file.isAlive = true;
    file.hasVelocity = true;
    file.vx = 60.f;
    file.itemDef = 7;  // AK-47
    file.pawnIndex = 104;
    file.isOnGround = 1;
    file.isScoped = 0;
    file.weaponMode = 0;
    file.hasModifier = true;
    file.isHit = true;
    HudTickRecord record = HudRecordFromFile(file, 111, 1, nullptr);
    CHECK(record.sample.isHit);
    REQUIRE(record.callCount == 1);
    CHECK(record.calls[0].isHit);

    // Live: the same ticks through the tracker directly and through recorded calls.
    HudShotTracker live;
    HudShotTracker replayed;
    HudSpeedHistory history;
    for (int tick = 100; tick <= 125; tick++) {
        HudTrackerCall call;
        call.kind = HudTrackerCallKind::Update;
        call.tick = tick;
        call.speed = tick < 111 ? 200.f : 60.f;
        call.threshold = 73.1f;
        call.hasThreshold = true;
        call.isOnGround = 1;
        call.shots = tick == 125 ? 1 : 0;
        call.shotLimit = {true, 73.1f};
        call.isHit = tick == 111;
        live.Update(call.tick, call.speed, call.threshold, true, 1, call.shots, call.shotLimit, call.isHit);
        HudTickRecord kept;
        kept.tick = tick;
        HudRecordCall(&kept, call);
        HudReplayRecord(kept, &history, &replayed);
    }
    CHECK(live.Summary().isStopFromHit);
    CHECK(replayed.Summary().isStopFromHit);
    CHECK(replayed.Summary().ticksAccurateBefore == live.Summary().ticksAccurateBefore);
}
