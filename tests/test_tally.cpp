#include <doctest/doctest.h>

#include "hud_tally.h"

using V = HudShotVerdict;

// Watches every tick from `from` to `to` in one round.
static void WatchTicks(HudFirstShotTally& tally, int from, int to, int round) {
    for (int tick = from; tick <= to; tick++) {
        tally.Watch(tick, round);
    }
}

TEST_CASE("Tally: bursts count by their first shot, this round and the whole demo") {
    HudFirstShotTally tally;
    WatchTicks(tally, 0, 100, 1);
    WatchTicks(tally, 101, 1000, 2);  // round 2 starts at 101, watched from there
    tally.Record(7, 200, 2, V::Accurate, true);
    tally.Record(7, 206, 2, V::Moving, true);  // same burst: only the first counts
    tally.Record(7, 300, 2, V::Moving, true);
    tally.Record(7, 400, 2, V::InAir, true);

    HudFirstShotCounts counts = tally.Count(7, 1000, 2, false);
    CHECK(counts.hasRound);
    CHECK_FALSE(counts.isPartialRound);
    CHECK(counts.roundAccurate == 1);
    CHECK(counts.roundTotal == 3);
    CHECK(counts.demoAccurate == 1);
    CHECK(counts.demoTotal == 3);
    REQUIRE(counts.recentCount == 3);
    CHECK(counts.recent[0] == V::Accurate);
    CHECK(counts.recent[1] == V::Moving);
    CHECK(counts.recent[2] == V::InAir);

    // Up to the tick shown only.
    counts = tally.Count(7, 299, 2, false);
    CHECK(counts.roundTotal == 1);
    // Another player has nothing.
    CHECK(tally.Count(8, 1000, 2, false).demoTotal == 0);
}

TEST_CASE("Tally: a new round starts a new burst, and the demo count spans rounds") {
    HudFirstShotTally tally;
    WatchTicks(tally, 0, 100, 1);
    tally.Record(7, 95, 1, V::Accurate, true);
    WatchTicks(tally, 101, 200, 2);
    tally.Record(7, 105, 2, V::Moving, true);  // 10 ticks later, but in the next round
    HudFirstShotCounts counts = tally.Count(7, 200, 2, false);
    CHECK(counts.roundTotal == 1);
    CHECK(counts.roundAccurate == 0);
    CHECK(counts.demoTotal == 2);
    CHECK(counts.demoAccurate == 1);
}

TEST_CASE("Tally: a shot seen twice counts once; the shot row's reading replaces the background one") {
    HudFirstShotTally tally;
    WatchTicks(tally, 0, 500, 1);
    CHECK(tally.Record(7, 200, 1, V::Moving, false) == HudTallyRecord::Added);
    CHECK(tally.Record(7, 201, 1, V::Accurate, true) == HudTallyRecord::Replaced);
    CHECK(tally.Record(7, 200, 1, V::Moving, false) == HudTallyRecord::Duplicate);
    CHECK(tally.Record(7, 202, 1, V::Moving, true) == HudTallyRecord::Duplicate);
    HudFirstShotCounts counts = tally.Count(7, 500, 1, false);
    CHECK(counts.demoTotal == 1);
    CHECK(counts.demoAccurate == 1);

    // Rewatching after a seek back: the same shots, no new bursts.
    tally.Break();
    WatchTicks(tally, 150, 500, 1);
    CHECK(tally.Record(7, 201, 1, V::Accurate, true) == HudTallyRecord::Duplicate);
    CHECK(tally.Count(7, 500, 1, false).demoTotal == 1);

    // 3 ticks apart is another shot (the fastest guns fire about 4 apart).
    CHECK(tally.Record(7, 205, 1, V::Moving, true) == HudTallyRecord::Added);
}

TEST_CASE("Tally: a round watched from the middle is partial, and its first bursts after a gap don't count") {
    HudFirstShotTally tally;
    // Joined in the middle of round 3: its start was never seen.
    WatchTicks(tally, 1000, 1200, 3);
    tally.Record(7, 1005, 3, V::Accurate, true);  // 5 ticks after the start of watching: maybe not a first shot
    tally.Record(7, 1100, 3, V::Accurate, true);
    HudFirstShotCounts counts = tally.Count(7, 1200, 3, false);
    CHECK(counts.isPartialRound);
    CHECK(counts.roundTotal == 1);
    CHECK(counts.roundAccurate == 1);

    // Round 4 seen from its start: complete, until a seek skips part of it.
    WatchTicks(tally, 1201, 1500, 4);
    CHECK_FALSE(tally.Count(7, 1500, 4, false).isPartialRound);
    tally.Break();
    WatchTicks(tally, 1600, 1700, 4);
    CHECK(tally.Count(7, 1700, 4, false).isPartialRound);
    // Watching the skipped part fills it in.
    tally.Break();
    WatchTicks(tally, 1490, 1610, 4);
    CHECK_FALSE(tally.Count(7, 1700, 4, false).isPartialRound);
    CHECK(tally.IsWatched(1201, 1700));
}

TEST_CASE("Tally: a seek into the freeze time misses nothing of the round") {
    HudFirstShotTally tally;
    tally.Watch(5000, 8, true);  // the seek lands in round 8's freeze time
    for (int tick = 5001; tick <= 5300; tick++) {
        tally.Watch(tick, 8, tick < 5100);
    }
    CHECK_FALSE(tally.Count(7, 5300, 8, false).isPartialRound);
    // Joined after the freeze time: partial.
    tally.Break();
    for (int tick = 9000; tick <= 9100; tick++) {
        tally.Watch(tick, 9, false);
    }
    CHECK(tally.Count(7, 9100, 9, false).isPartialRound);
}

TEST_CASE("Tally: a seek at fast playback that steps back in the freeze time still watches the whole round") {
    // As logged on MM_1 at 4x: the seek showed 70351 to 70353, stepped back to 70349, fast-forwarded again (no Watch)
    // and played on from 70354.
    HudFirstShotTally tally;
    for (int tick : {70351, 70352, 70353, 70349}) {
        tally.Watch(tick, 13, true);
    }
    tally.Break();
    for (int tick = 70354; tick <= 71500; tick++) {
        tally.Watch(tick, 13, tick < 70700);
    }
    CHECK_FALSE(tally.Count(7, 71500, 13, false).isPartialRound);
    // Played from after the freeze time: partial, as before.
    tally.Break();
    for (int tick = 80500; tick <= 80600; tick++) {
        tally.Watch(tick, 14, false);
    }
    CHECK(tally.Count(7, 80600, 14, false).isPartialRound);
}

TEST_CASE("Tally: unknown verdicts show in the streak but not in the counts; no round known counts the demo only") {
    HudFirstShotTally tally;
    WatchTicks(tally, 0, 500, -1);
    tally.Record(7, 100, -1, V::Unknown, false);
    tally.Record(7, 200, -1, V::Accurate, false);
    HudFirstShotCounts counts = tally.Count(7, 500, -1, false);
    CHECK_FALSE(counts.hasRound);
    CHECK(counts.isPartialRound);
    CHECK(counts.demoTotal == 1);
    CHECK(counts.demoAccurate == 1);
    CHECK(counts.roundTotal == 0);
    REQUIRE(counts.recentCount == 2);
    CHECK(counts.recent[0] == V::Unknown);
}

TEST_CASE("Tally: borderline verdicts, like unknown ones, show in the streak but not in the counts") {
    HudFirstShotTally tally;
    WatchTicks(tally, 0, 500, 3);
    tally.Record(7, 100, 3, V::Borderline, false);
    tally.Record(7, 200, 3, V::Moving, false);
    tally.Record(7, 300, 3, V::Accurate, false);
    HudFirstShotCounts counts = tally.Count(7, 500, 3, false);
    CHECK(counts.roundTotal == 2);
    CHECK(counts.roundAccurate == 1);
    CHECK(counts.demoTotal == 2);
    REQUIRE(counts.recentCount == 3);
    CHECK(counts.recent[0] == V::Borderline);
}

TEST_CASE("Tally: the streak keeps the newest bursts, oldest first") {
    HudFirstShotTally tally;
    WatchTicks(tally, 0, 5000, 1);
    tally.Record(7, 100, 1, V::InAir, true);
    for (int i = 0; i < kHudBurstHistory; i++) {
        tally.Record(7, 200 + i * 100, 1, i == 0 ? V::Moving : V::Accurate, true);
    }
    HudFirstShotCounts counts = tally.Count(7, 5000, 1, false);
    CHECK(counts.demoTotal == kHudBurstHistory + 1);
    REQUIRE(counts.recentCount == kHudBurstHistory);
    CHECK(counts.recent[0] == V::Moving);
    CHECK(counts.recent[kHudBurstHistory - 1] == V::Accurate);
}

TEST_CASE("Tally: watched stretches merge in any order") {
    HudFirstShotTally tally;
    WatchTicks(tally, 100, 200, 1);
    tally.Break();
    WatchTicks(tally, 300, 400, 1);
    tally.Break();
    CHECK_FALSE(tally.IsWatched(150, 350));
    WatchTicks(tally, 180, 320, 1);
    CHECK(tally.IsWatched(100, 400));
    CHECK_FALSE(tally.IsWatched(99, 400));
    CHECK_FALSE(tally.IsWatched(100, 401));
    tally.Clear();
    CHECK_FALSE(tally.IsWatched(100, 100));
}

TEST_CASE("Steady lead: the most common since the start, not each frame's own") {
    HudSteadyLead lead;
    CHECK_FALSE(lead.Has());
    lead.Add(1966);
    CHECK(lead.Has());
    CHECK(lead.Value() == 1966);
    // At 4x a frame's state trails or leads by a tick or more on a quarter of frames (MM_1, 4 Nov 2026).
    for (int i = 0; i < 400; i++) {
        lead.Add(i % 4 == 1 ? 1965 : i % 10 == 3 ? 1967 : 1966);
        CHECK(lead.Value() == 1966);
    }
    // A few seconds of lagging frames: still the same (the last 64 frames' most common flipped there).
    for (int i = 0; i < 100; i++) {
        lead.Add(1965);
        CHECK(lead.Value() == 1966);
    }
    // More of another takes over; a tie keeps the one it has.
    HudSteadyLead tie;
    tie.Add(5);
    tie.Add(6);
    CHECK(tie.Value() == 5);
    tie.Add(6);
    CHECK(tie.Value() == 6);
    lead.Clear();
    CHECK_FALSE(lead.Has());
    lead.Add(44437);
    CHECK(lead.Value() == 44437);
}

TEST_CASE("Steady lead: as many different leads as frames, the one kept stays") {
    HudSteadyLead lead;
    lead.Add(100);
    lead.Add(100);
    for (int i = 0; i < 3 * kHudLeadValues; i++) {
        lead.Add(1000 + i);
        CHECK(lead.Value() == 100);
    }
}

TEST_CASE("The steady lead counts once per demo tick and starts over at another speed") {
    HudSteadyLead lead;
    // Three frames on tick 100, the later two with the next tick's state: one count, the first frame's.
    lead.Update(false, 1.f, 100, true, 2);
    lead.Update(false, 1.f, 100, true, 3);
    lead.Update(false, 1.f, 100, true, 3);
    lead.Update(false, 1.f, 101, true, 2);
    CHECK(lead.Value() == 2);
    // Paused or the tick on screen unknown: nothing counted.
    lead.Update(false, 1.f, 102, false, 9);
    lead.Update(false, 1.f, 103, false, 9);
    CHECK(lead.Value() == 2);
    // 4x: the counts at 1x go.
    lead.Update(false, 4.f, 104, true, 1);
    CHECK(lead.Value() == 1);
    // Fast-forwarding: nothing kept, nothing counted.
    lead.Update(true, 4.f, 105, true, 7);
    CHECK_FALSE(lead.Has());
    lead.Update(false, 4.f, 106, true, 5);
    CHECK(lead.Value() == 5);
}
