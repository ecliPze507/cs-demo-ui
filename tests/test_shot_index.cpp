#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "hud_panel_layout.h"
#include "hud_shot_index.h"
#include "hud_shots.h"
#include "hud_velocity.h"
#include "hud_weapon.h"

namespace {

// AK-47 (item definition 7): max speed 215, limit 73.1.
HudFileRecord Ak(float speed, int shots = 0, int onGround = 1, uint16_t pawn = 104) {
    HudFileRecord r;
    r.isPresent = true;
    r.isAlive = true;
    r.hasVelocity = true;
    r.hasButtons = true;
    r.vx = speed;
    r.itemDef = 7;
    r.pawnIndex = pawn;
    r.isOnGround = onGround;
    r.isScoped = 0;
    r.weaponMode = 0;
    r.shots = shots;
    return r;
}

HudFileRecord Dead() {
    HudFileRecord r;
    r.isPresent = true;
    r.isAlive = false;
    return r;
}

}  // namespace

TEST_CASE("burst index: each burst's first shot with the shot row's verdict and final timing") {
    HudBurstIndexer indexer;
    int tick = 1000;
    // Running at 200 u/s, a shot (moving), then a counter-strafe: 150, 100, 70 (under 73.1 on the 3rd tick after).
    for (int i = 0; i < 20; i++) {
        indexer.Add(Ak(200.f), tick++);
    }
    int movingShot = tick;
    indexer.Add(Ak(200.f, 1), tick++);
    indexer.Add(Ak(150.f), tick++);
    indexer.Add(Ak(100.f), tick++);
    indexer.Add(Ak(70.f), tick++);
    // Standing still for a while, then a 3-shot burst: accurate, stopped 40 ticks before it.
    for (int i = 0; i < 40; i++) {
        indexer.Add(Ak(0.f), tick++);
    }
    int accurateShot = tick;
    indexer.Add(Ak(0.f, 1), tick++);
    indexer.Add(Ak(0.f), tick++);
    indexer.Add(Ak(0.f, 1), tick++);
    indexer.Add(Ak(0.f, 1), tick++);
    for (int i = 0; i < 40; i++) {
        indexer.Add(Ak(0.f), tick++);
    }
    // A jump shot: in the air.
    int airShot = tick;
    indexer.Add(Ak(240.f, 1, 0), tick++);
    for (int i = 0; i < 40; i++) {
        indexer.Add(Ak(240.f, 0, 0), tick++);
    }

    const std::vector<HudIndexedBurst>& bursts = indexer.Bursts();
    REQUIRE(bursts.size() == 3);
    CHECK(bursts[0].tick == movingShot);
    CHECK(bursts[0].verdict == HudShotVerdict::Moving);
    CHECK(bursts[0].ticksUntilAccurate == 3);  // "47 ms too early"
    CHECK(bursts[0].itemDef == 7);
    CHECK(bursts[1].tick == accurateShot);
    CHECK(bursts[1].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[1].burstShots == 3);
    CHECK(bursts[1].ticksAccurateBefore == 41);  // from the 70 u/s tick, already under the limit
    CHECK(bursts[2].tick == airShot);
    CHECK(bursts[2].verdict == HudShotVerdict::InAir);
    CHECK(bursts[2].ticksUntilAccurate == kHudKeptMoving);
    CHECK(HudIsBadShot(bursts[0].verdict));
    CHECK_FALSE(HudIsBadShot(bursts[1].verdict));
    CHECK(HudIsBadShot(bursts[2].verdict));
}

TEST_CASE("burst index: the same bursts as a live tracker given the same frames") {
    // The indexer is the live tracker fed the calls HudRecordFromFile makes: a long mixed run agrees burst by burst.
    HudBurstIndexer indexer;
    HudShotTracker live;
    std::vector<int> liveBursts;
    HudShotLimit previous;
    bool hasPrevious = false;
    unsigned seed = 7;
    for (int tick = 0; tick < 8000; tick++) {
        seed = seed * 1103515245u + 12345u;
        float speed = (float)((seed >> 8) % 230);
        int shots = ((seed >> 20) % 23) == 0 ? 1 : 0;
        int ground = ((seed >> 4) % 31) == 0 ? 0 : 1;
        HudFileRecord r = Ak(speed, shots, ground);
        indexer.Add(r, tick);
        float threshold = GetHudAccuracyThreshold(215.f);
        HudShotLimit limit = {true, threshold};
        HudRecoveryInput ak;
        ak.itemDef = 7;  // the burst rule by the AK-47's recovery, as the file's records give it
        live.Update(tick, speed, threshold, true, ground, shots, hasPrevious ? previous : limit, false, ak);
        previous = limit;
        hasPrevious = true;
        if (live.Summary().hasShot && (liveBursts.empty() || liveBursts.back() != live.Summary().tick)) {
            liveBursts.push_back(live.Summary().tick);
        }
    }
    REQUIRE(indexer.Bursts().size() == liveBursts.size());
    REQUIRE(liveBursts.size() > 100);
    for (size_t i = 0; i < liveBursts.size(); i++) {
        CHECK(indexer.Bursts()[i].tick == liveBursts[i]);
    }
    // The last burst's state matches the live shot row exactly.
    const HudIndexedBurst& last = indexer.Bursts().back();
    CHECK(last.verdict == live.Summary().verdict);
    CHECK(last.burstShots == live.Summary().burstShots);
    CHECK(last.ticksAccurateBefore == live.Summary().ticksAccurateBefore);
    CHECK(last.ticksUntilAccurate == live.Summary().ticksUntilAccurate);
}

TEST_CASE("burst index: ticks the demo skipped are a gap a spray goes on across, as live") {
    // MM_4: a server hitch left 2 ticks out mid-spray. Live, the panel marks a gap and the burst goes on.
    HudBurstIndexer indexer;
    int tick = 40590;
    for (; tick < 40597; tick++) {
        indexer.Add(Ak(0.f), tick);
    }
    indexer.Add(Ak(0.f, 1), tick++);  // 40597
    for (; tick < 40610; tick++) {
        indexer.Add(Ak(0.f, tick == 40603 ? 1 : 0), tick);
    }
    indexer.Add(Ak(0.f, 1), tick++);  // 40610
    HudFileRecord missing;            // 40611, 40612: not in the demo
    indexer.Add(missing, tick++);
    indexer.Add(missing, tick++);
    for (; tick < 40616; tick++) {
        indexer.Add(Ak(0.f), tick);
    }
    indexer.Add(Ak(0.f, 1), tick++);  // 40616: the spray's 4th shot
    REQUIRE(indexer.Bursts().size() == 1);
    CHECK(indexer.Bursts()[0].tick == 40597);
    CHECK(indexer.Bursts()[0].burstShots == 4);
}

TEST_CASE("burst index: death, a new pawn or a long gap start the tracker over") {
    HudBurstIndexer indexer;
    int tick = 0;
    for (int i = 0; i < 10; i++) {
        indexer.Add(Ak(200.f), tick++);
    }
    indexer.Add(Ak(200.f, 1), tick++);  // moving, waiting for the stop
    indexer.Add(Dead(), tick++);        // dies first: its timing stays pending
    // Respawned with another pawn: running for a tick, then 5 ticks standing before a shot.
    indexer.Add(Ak(200.f, 0, 1, 200), tick++);
    for (int i = 0; i < 5; i++) {
        indexer.Add(Ak(0.f, 0, 1, 200), tick++);
    }
    indexer.Add(Ak(0.f, 1, 1, 200), tick++);
    // A jump longer than a seek's, then a shot on the first tick after it: the stretch's start isn't known.
    tick += kHudMaxTickJump + 10;
    indexer.Add(Ak(0.f, 1, 1, 200), tick++);

    const std::vector<HudIndexedBurst>& bursts = indexer.Bursts();
    REQUIRE(bursts.size() == 3);
    CHECK(bursts[0].verdict == HudShotVerdict::Moving);
    CHECK(bursts[0].ticksUntilAccurate == kHudTimingPending);
    CHECK(bursts[1].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[1].ticksAccurateBefore == 5);
    CHECK(bursts[2].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[2].ticksAccurateBefore == -1);  // since before the tracker started over
}

TEST_CASE("burst index: a death on the same pawn, or more than 32 ticks unseen, start over; 32 don't") {
    // A moving shot on tick 10 waits for its stop: a gap makes its timing unknown, starting over leaves it pending.
    auto timing = [](int apart, bool dies) {
        HudBurstIndexer indexer;
        int tick = 0;
        for (; tick < 10; tick++) {
            indexer.Add(Ak(200.f), tick);
        }
        indexer.Add(Ak(200.f, 1), tick);
        if (dies) {
            indexer.Add(Dead(), tick + 1);
        }
        for (int t = tick + apart; t < tick + apart + 5; t++) {
            indexer.Add(Ak(0.f), t);  // the same pawn: CS2 keeps it over a respawn
        }
        REQUIRE(indexer.Bursts().size() == 1);
        return indexer.Bursts()[0].ticksUntilAccurate;
    };
    CHECK(timing(1, false) >= 0);
    CHECK(timing(2, true) == kHudTimingPending);
    CHECK(timing(kHudMaxTickJump, false) == kHudTimingUnknown);
    CHECK(timing(kHudMaxTickJump + 1, false) == kHudTimingPending);
}

TEST_CASE("bad shot steps: from the tick on screen, or from the shot landed on") {
    std::vector<int> ticks = {100, 500, 900};
    // Watching: ◁ takes the last one at or before the tick (the one just seen too), ▷ the first after.
    CHECK(HudPreviousBadShot(ticks, 520, -1) == 500);
    CHECK(HudPreviousBadShot(ticks, 500, -1) == 500);
    CHECK(HudPreviousBadShot(ticks, 99, -1) == -1);
    CHECK(HudNextBadShot(ticks, 520, -1) == 900);
    CHECK(HudNextBadShot(ticks, 500, -1) == 900);
    CHECK(HudNextBadShot(ticks, 900, -1) == -1);
    CHECK(HudBadShotPosition(ticks, 99, -1) == 0);
    CHECK(HudBadShotPosition(ticks, 520, -1) == 2);
    CHECK(HudBadShotPosition(ticks, 5000, -1) == 3);
    // Landed on 500 and paused 32 ticks after it: ◁ goes to the one before it, ▷ to the one after, and the counter
    // says 2 of 3 even with the tick on screen past it.
    CHECK(HudPreviousBadShot(ticks, 532, 500) == 100);
    CHECK(HudNextBadShot(ticks, 532, 500) == 900);
    CHECK(HudBadShotPosition(ticks, 532, 500) == 2);
    // Landed on a shot that isn't bad (a click on an accurate shot): steps from where it is.
    CHECK(HudPreviousBadShot(ticks, 700, 600) == 500);
    CHECK(HudNextBadShot(ticks, 700, 600) == 900);
    CHECK(HudBadShotPosition(ticks, 700, 600) == 2);
    // None at all.
    std::vector<int> none;
    CHECK(HudPreviousBadShot(none, 100, -1) == -1);
    CHECK(HudNextBadShot(none, 100, -1) == -1);
    CHECK(HudBadShotPosition(none, 100, -1) == 0);
}

TEST_CASE("bad shot landing: from 1.5 s before, paused 0.5 s after, when the timing is final") {
    HudLanding landing = HudLandingFor(5000);
    CHECK(landing.seekTick == 5000 - 96);
    CHECK(landing.pauseTick == 5000 + kHudLateStopTicks);
    // Near the demo's start the lead-in is shorter.
    CHECK(HudLandingFor(40).seekTick == 0);
}

TEST_CASE("bad shot landing: the shot landed on is kept through the seek's pass by its keyframe") {
    // In the game (FURIA vs NaVi m1 Ancient, 5 Nov 2026): ◁ from tick 132000 to the shot at 130390. The seek to 130294
    // shows tick 132000 for a frame or two, then 129220 (the keyframe), then 130295.
    CHECK(HudKeepsLandedShot(130390, 132000, true));
    CHECK(HudKeepsLandedShot(130390, 129220, true));
    CHECK(HudKeepsLandedShot(130390, 130295, true));
    // Landed, paused 32 ticks after it: kept, so the next ◁ goes to the one before it.
    CHECK(HudKeepsLandedShot(130390, 130422, false));
    // Played on 3 s past it, or a seek of the user's elsewhere: dropped, the counter goes by the tick on screen.
    CHECK_FALSE(HudKeepsLandedShot(130390, 130390 + 193, false));
    CHECK_FALSE(HudKeepsLandedShot(130390, 129220, false));
    CHECK_FALSE(HudKeepsLandedShot(-1, 130390, true));
    // The whole click sequence: the three ◁ go to three different shots.
    std::vector<int> ticks = {129769, 129959, 130390};
    int landed = -1;
    int tick = 132000;
    std::vector<int> landedOn;
    for (int click = 0; click < 3; click++) {
        int target = HudPreviousBadShot(ticks, tick, landed);
        REQUIRE(target >= 0);
        landed = target;
        HudLanding landing = HudLandingFor(target);
        // The frames of the seek: where playback was, the keyframe, the lead-in; then the pause.
        for (int seen : {tick, 129220, landing.seekTick + 1}) {
            if (!HudKeepsLandedShot(landed, seen, true)) {
                landed = -1;
            }
        }
        tick = landing.pauseTick;
        if (!HudKeepsLandedShot(landed, tick, false)) {
            landed = -1;
        }
        landedOn.push_back(target);
    }
    CHECK(landedOn == std::vector<int>{130390, 129959, 129769});  // without the fix: 130390 three times
}

TEST_CASE("shot tracker: an older burst is still there for the graph's hover") {
    HudShotTracker tracker;
    // Bursts 30 ticks apart, each a moving shot that stops 2 ticks later: more than are kept.
    const int bursts = kHudKeptBursts + 10;
    const int latest = bursts - 1;
    for (int burst = 0; burst < bursts; burst++) {
        int shot = 100 + burst * 30;
        for (int t = shot - 10; t < shot; t++) {
            tracker.Update(t, 200.f, 73.1f, true, 1, 0);
        }
        tracker.Update(shot, 200.f, 73.1f, true, 1, 1);
        tracker.Update(shot + 1, 150.f, 73.1f, true, 1, 0);
        tracker.Update(shot + 2, 10.f, 73.1f, true, 1, 0);
    }
    // The latest, from its first shot on.
    REQUIRE(tracker.BurstAt(100 + latest * 30) != nullptr);
    CHECK(tracker.BurstAt(100 + latest * 30) == &tracker.Summary());
    // One before: as it stood when the next began, its timing final.
    const HudShotSummary* older = tracker.BurstAt(100 + (latest - 4) * 30 + 1);
    REQUIRE(older != nullptr);
    CHECK(older->tick == 100 + (latest - 4) * 30);
    CHECK(older->verdict == HudShotVerdict::Moving);
    CHECK(older->ticksUntilAccurate == 2);
    // kHudKeptBursts before the latest are kept; older ones and ticks before any burst give none.
    CHECK(tracker.BurstAt(100 + (latest - kHudKeptBursts) * 30) != nullptr);
    CHECK(tracker.BurstAt(100 + (latest - kHudKeptBursts - 1) * 30) == nullptr);
    CHECK(tracker.BurstAt(50) == nullptr);
    HudShotTracker empty;
    CHECK(empty.BurstAt(100) == nullptr);
}

TEST_CASE("bad shot landing: paused there, the row stays on the shot landed on after a new tap") {
    // In the game (w0nderful, FURIA vs NaVi m1 Ancient, 5 Nov 2026): ▷ to his shot in the air at 167611; he fired again
    // 25 ticks later, standing still, so at the pause 32 ticks after the bad shot the latest burst was an accurate one.
    HudShotTracker tracker;
    for (int t = 1000 - 20; t < 1000; t++) {
        tracker.Update(t, 250.f, 82.f, true, 0, 0);
    }
    tracker.Update(1000, 250.f, 82.f, true, 0, 1);  // in the air
    for (int t = 1001; t <= 1032; t++) {
        tracker.Update(t, t < 1010 ? 200.f : 10.f, 82.f, true, 1, t == 1025 ? 1 : 0);
    }
    REQUIRE(tracker.Summary().tick == 1025);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Accurate);
    const HudShotSummary* landed = HudLandedBurst(tracker, 1000);
    REQUIRE(landed != nullptr);
    CHECK(landed->tick == 1000);
    CHECK(landed->verdict == HudShotVerdict::InAir);
    // Above 1x the jump's tick can be a tick late: the same burst.
    REQUIRE(HudLandedBurst(tracker, 1001) != nullptr);
    CHECK(HudLandedBurst(tracker, 1001)->tick == 1000);
    // The landed shot is the latest one: that one.
    CHECK(HudLandedBurst(tracker, 1025) == &tracker.Summary());
    // A shot the tracker never saw (no burst within 2 ticks before it): none, not the burst before it.
    CHECK(HudLandedBurst(tracker, 1010) == nullptr);
    CHECK(HudLandedBurst(tracker, -1) == nullptr);
}

TEST_CASE("shot markers: a click takes the nearest within reach, the newest on a tie") {
    HudMarkerHit markers[3] = {{100.f, 50.f, 10}, {104.f, 50.f, 12}, {104.f, 50.f, 13}};
    CHECK(HudMarkerAt(markers, 3, 100.5f, 50.f) == 0);
    CHECK(HudMarkerAt(markers, 3, 104.f, 51.f) == 2);  // 1 and 2 at one place: the newer
    CHECK(HudMarkerAt(markers, 3, 104.f + kHudMarkerHitRadius + 0.1f, 50.f) == -1);
    CHECK(HudMarkerAt(markers, 0, 100.f, 50.f) == -1);
}

TEST_CASE("buttons panel: the bad-shot buttons sit after the replay buttons, apart from them and the edge") {
    HudButtonsPanelGeometry g = HudButtonsPanelLayoutFor(HudButtonsPanelOptions());
    CHECK(g.previousBadShot.x0 >= g.replayForward[0].x1 + 4.f);
    CHECK(g.badShotCounter.x0 >= g.previousBadShot.x1);
    CHECK(g.nextBadShot.x0 >= g.badShotCounter.x1);
    CHECK(g.nextBadShot.x1 < g.width);
    float middleY = (g.previousBadShot.y0 + g.previousBadShot.y1) * 0.5f;
    CHECK(HudButtonsPanelControlAt(g, (g.previousBadShot.x0 + g.previousBadShot.x1) * 0.5f, middleY) ==
          HudControl::PreviousBadShot);
    CHECK(HudButtonsPanelControlAt(g, (g.nextBadShot.x0 + g.nextBadShot.x1) * 0.5f, middleY) ==
          HudControl::NextBadShot);
    // The counter between them isn't a button.
    CHECK(HudButtonsPanelControlAt(g, (g.badShotCounter.x0 + g.badShotCounter.x1) * 0.5f, middleY) == HudControl::None);
    CHECK(std::string(HudControlName(HudControl::PreviousBadShot)) == "previous_bad_shot");
    CHECK(std::string(HudControlName(HudControl::NextBadShot)) == "next_bad_shot");
    CHECK(std::string(HudControlName(HudControl::ShotMarker)) == "shot_marker");
}

TEST_CASE("panel layout: the top line has the panel's width, left of the menu's ≡") {
    for (float seconds : {2.f, 5.f, 10.f}) {
        HudPanelOptions options;
        options.graphSeconds = seconds;
        HudPanelGeometry g = HudPanelLayoutFor(options);
        CHECK(g.headerRight < g.menuToggle.x0);
        // In game, 5 Nov 2026: beside ◁ 4/17 ▷, "AWP · limit ? · scope off · hits off" ran under ▷. The steps are
        // a panel of their own now: the top line has nearly all of the 360.
        CHECK(g.headerRight >= 300.f);
    }
    // Fits: as it is.
    HudHeaderFit fit = HudFitHeader(80.f, 50.f, 92.f);
    CHECK(fit.hasWeapon);
    CHECK(fit.scale == 1.f);
    // A little too wide: shrunk to fit, the name kept.
    fit = HudFitHeader(100.f, 60.f, 92.f);
    CHECK(fit.hasWeapon);
    CHECK(fit.scale == doctest::Approx(0.92f));
    // In game, 5 Nov 2026, 1600x900: "AWP  ·  limit ?  ·  scope off  ·  hits off" 122 px, 92 px of room. Without the
    // name about 100 px: that, shrunk to fit.
    fit = HudFitHeader(122.f, 100.f, 92.f);
    CHECK_FALSE(fit.hasWeapon);
    CHECK(fit.scale == doctest::Approx(0.92f));
    fit = HudFitHeader(122.f, 90.f, 92.f);
    CHECK_FALSE(fit.hasWeapon);
    CHECK(fit.scale == 1.f);
    // Nothing to leave out ("can't read players: CS2 update"): shrunk, never below kHudHeaderLeast.
    fit = HudFitHeader(110.f, 0.f, 92.f);
    CHECK(fit.hasWeapon);
    CHECK(fit.scale == doctest::Approx(92.f / 110.f));
    CHECK(HudFitHeader(300.f, 250.f, 92.f).scale == kHudHeaderLeast);
    // No controls shown: the whole width, which every line fits.
    CHECK(HudFitHeader(122.f, 100.f, 330.f).scale == 1.f);
}

namespace {

// One frame of a landing, as hud_review.cpp feeds it: the tick, whether it jumped, skipping and paused.
HudLandingStep LandingFrame(HudLandingTracker& landing, int tick, bool isSeek = false, bool isSkipping = false,
                            bool isPaused = false) {
    return landing.Update(tick, isSeek, isSkipping, isPaused, 1.0);
}

}  // namespace

TEST_CASE("bad shot landing: as in game, through the seek's keyframe to the pause") {
    // FURIA vs NaVi m1 Ancient, 5 Nov 2026: ◁ from tick 132000 to the shot at 130390. Logs: seek to 129220, then
    // 130295, then playing on; paused at 130422.
    HudLandingTracker landing;
    landing.Start(130390, 132000);
    CHECK(landing.Landing().seekTick == 130294);
    CHECK(LandingFrame(landing, 132000) == HudLandingStep::None);  // the frame that asked
    CHECK(LandingFrame(landing, 132001) == HudLandingStep::None);
    CHECK(LandingFrame(landing, 129220, true) == HudLandingStep::None);  // the keyframe, not dropped
    CHECK(LandingFrame(landing, 130295, true) == HudLandingStep::None);
    for (int tick = 130296; tick < 130422; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);
    }
    CHECK(LandingFrame(landing, 130422) == HudLandingStep::Pause);
    CHECK_FALSE(landing.IsActive());
}

TEST_CASE("bad shot landing: a jump back from inside its own lead-in waits for the seek") {
    // Review of 5 Nov 2026: paused at 129733 after a marker click on 129701, ▷ to 129769 (lead-in from 129673). The
    // tick on screen is already inside the lead-in; if playback ran on from it before the seek landed, it paused at
    // 129801 with the seek still to come.
    HudLandingTracker landing;
    landing.Start(129769, 129733);
    CHECK(LandingFrame(landing, 129733) == HudLandingStep::None);
    for (int tick = 129734; tick <= 129830; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);  // old ticks: no pause
    }
    CHECK(landing.IsActive());
    CHECK(LandingFrame(landing, 129673, true) == HudLandingStep::None);  // the seek lands
    for (int tick = 129674; tick < 129801; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);
    }
    CHECK(LandingFrame(landing, 129801) == HudLandingStep::Pause);
    // A marker clicked while playing, 20 ticks after the shot: the same.
    landing.Start(5000, 5020);
    CHECK(LandingFrame(landing, 5020) == HudLandingStep::None);
    for (int tick = 5021; tick <= 5040; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);
    }
    CHECK(LandingFrame(landing, 4904, true) == HudLandingStep::None);
    for (int tick = 4905; tick < 5032; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);
    }
    CHECK(LandingFrame(landing, 5032) == HudLandingStep::Pause);
}

TEST_CASE("bad shot landing: a short jump forward, a seek elsewhere, paused or skipping, and the timeout") {
    // Forward by a few ticks: no tick jump big enough to read as a seek, and none needed.
    HudLandingTracker landing;
    landing.Start(1110, 1000);  // lead-in from 1014
    CHECK(LandingFrame(landing, 1000) == HudLandingStep::None);
    CHECK(LandingFrame(landing, 1014) == HudLandingStep::None);
    for (int tick = 1015; tick < 1142; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);
    }
    CHECK(LandingFrame(landing, 1142) == HudLandingStep::Pause);
    // The viewer seeks elsewhere once it's under way: dropped.
    landing.Start(5000, 9000);
    LandingFrame(landing, 9000);
    LandingFrame(landing, 4904, true);
    LandingFrame(landing, 4910);
    CHECK(LandingFrame(landing, 20000, true) == HudLandingStep::Dropped);
    // Paused or skipping frames don't count.
    landing.Start(5000, 9000);
    LandingFrame(landing, 9000);
    CHECK(LandingFrame(landing, 4904, true, true) == HudLandingStep::None);
    CHECK(LandingFrame(landing, 5100, false, false, true) == HudLandingStep::None);
    CHECK(landing.IsActive());
    // Never got there.
    CHECK(landing.Update(9000, false, false, false, kHudLandingTimeoutSeconds + 1.0) == HudLandingStep::TimedOut);
    CHECK_FALSE(landing.IsActive());
    CHECK(landing.Update(9000, false, false, false, 1.0) == HudLandingStep::None);
}

TEST_CASE("shot markers: a press is a click when released near where it went down") {
    // In panel units. While the demo plays the shot scrolls away under the cursor (2.3 units a tick at 1x): that's
    // still a click (review of 5 Nov 2026). A drag away isn't.
    CHECK(HudIsMarkerClick(100.f, 50.f, 100.f, 50.f));
    CHECK(HudIsMarkerClick(100.f, 50.f, 105.f, 53.f));
    CHECK_FALSE(HudIsMarkerClick(100.f, 50.f, 112.f, 50.f));
    CHECK_FALSE(HudIsMarkerClick(100.f, 50.f, 100.f, 30.f));
}

TEST_CASE("move keys: what the keys did before a shot") {
    constexpr uint64_t A = 0x200, D = 0x400, W = 0x8;
    uint64_t keys[kHudMoveKeysWindow] = {};
    bool known[kHudMoveKeysWindow];
    for (bool& k : known) {
        k = true;
    }
    auto Kind = [&]() { return HudMoveKeysFor(keys, known, kHudMoveKeysWindow); };
    // A held throughout: running.
    for (uint64_t& k : keys) {
        k = A;
    }
    CHECK(Kind() == HudMoveKeys::Holding);
    // A let go 10 ticks before the shot, nothing after: gliding.
    for (int i = kHudMoveKeysWindow - 10; i < kHudMoveKeysWindow; i++) {
        keys[i] = 0;
    }
    CHECK(Kind() == HudMoveKeys::Gliding);
    // D tapped after A: a counter-strafe, whether D is still held at the shot or not.
    keys[kHudMoveKeysWindow - 6] = D;
    keys[kHudMoveKeysWindow - 5] = D;
    CHECK(Kind() == HudMoveKeys::CounterStrafing);
    keys[kHudMoveKeysWindow - 1] = D;
    CHECK(Kind() == HudMoveKeys::CounterStrafing);
    // D held longer than a counter-strafe takes to stop: running the other way (a strafe back and forth).
    for (int i = kHudMoveKeysWindow - kHudCounterStrafeTicks - 1; i < kHudMoveKeysWindow; i++) {
        keys[i] = D;
    }
    CHECK(Kind() == HudMoveKeys::Holding);
    keys[kHudMoveKeysWindow - kHudCounterStrafeTicks - 1] = 0;  // one tick less: still braking
    CHECK(Kind() == HudMoveKeys::CounterStrafing);
    // W held on the other axis, A and D on neither: running forward.
    for (uint64_t& k : keys) {
        k = W;
    }
    CHECK(Kind() == HudMoveKeys::Holding);
    // No movement key at all: something else moved them.
    for (uint64_t& k : keys) {
        k = 0x1;  // fire only
    }
    CHECK(Kind() == HudMoveKeys::Other);
    // A tick without key data: unknown.
    known[3] = false;
    CHECK(Kind() == HudMoveKeys::Unknown);
}
