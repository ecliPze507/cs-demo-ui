#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "hud_shot_index.h"
#include "player.h"
#include "status.h"
#include "summary.h"

TEST_CASE("launcher status: the plugin's log lines, in any chunks, said once each in plain words") {
    HudLogWatch watch;
    // A line can arrive in two reads.
    CHECK(watch.Feed("CreateInterface called with Source2ServerConfig001\nFirst hoo").empty());
    std::vector<std::string> said = watch.Feed("ked frame\r\nHUD fields: all read\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0] == "The HUD is running in CS2.");
    CHECK(watch.Feed("First hooked frame\n").empty());  // once

    said = watch.Feed(
        "HUD: bad shots indexed in 312 ms: 216 in the file's 10 players\n"
        "HUD: follow: player 76561198000000001 is in this demo (slot 3)\n");
    REQUIRE(said.size() == 2);
    CHECK(said[0].find("Bad shots indexed") == 0);
    CHECK(said[1].find("The followed player is in this demo: the camera stays on them") == 0);
}

TEST_CASE("launcher status: what a CS2 update broke, by feature") {
    HudLogWatch watch;
    std::vector<std::string> said = watch.Feed("HUD fields: off: scope, hits\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0] ==
          "CS2 update: the HUD can't read scoping (a scoped gun's state and shots read unknown), hits (no hit marks "
          "or \"tagged\"). The panel's top line says what's off. Look for a newer cs-demo-ui.");

    HudLogWatch players;
    said = players.Feed(
        "Schema: some fields are missing, the overlay can't follow the spectated player\n"
        "HUD fields: off: players\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].find("can't read the players") != std::string::npos);

    HudLogWatch inactive;
    said = inactive.Feed(
        "FrameStageNotify received stage 99, outside -1..63: vtable slot 36 is not FrameStageNotify. "
        "Unhooking, the plugin is inactive for this session.\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].find("The HUD is off for this session") == 0);

    HudLogWatch missing;
    said = missing.Feed("HUD: follow: player 76561198000000001 isn't in this demo; the camera is left as it is\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0] == "The followed player isn't in this demo: the camera is left as CS2 sets it.");
    // Joined later after all (a demo recorded on the server): said too, not swallowed (review of 5 Nov 2026).
    said = missing.Feed("HUD: follow: player 76561198000000001 is in this demo (slot 4)\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].find("The followed player has joined the demo after all") == 0);
    said = missing.Feed("HUD: follow: player 76561198000000001 is in this demo (slot 4)\n");
    CHECK(said.empty());

    // A jump to someone else's kill: the camera follows them, which isn't the followed player joining (in game,
    // 6 Nov 2026, a pro demo).
    HudLogWatch jumped;
    said = jumped.Feed(
        "HUD: follow: player 76561198610730112 (HUD_FOLLOW_PLAYER)\n"
        "HUD: follow: player 76561198610730112 isn't in this demo; the camera is left as it is\n"
        "HUD: follow: now player 76561197960690195: a jump to their kill\n"
        "HUD: follow: player 76561197960690195 is in this demo (slot 8)\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0] == "The followed player isn't in this demo: the camera is left as CS2 sets it.");
    // The player asked for, joining late: still said.
    said = jumped.Feed("HUD: follow: player 76561198610730112 is in this demo (slot 9)\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].find("The followed player has joined the demo after all") == 0);
}

TEST_CASE("launcher status: the kill sheet the panel's menu wrote, kept or couldn't write") {
    HudLogWatch watch;
    std::vector<std::string> said = watch.Feed(
        "HUD: writing the kill sheet: C:\\demos\\match.kills.xlsx\n"
        "HUD: kill sheet written: C:\\demos\\match.kills.xlsx (177 kills)\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0] == "Kill sheet: C:\\demos\\match.kills.xlsx, 177 kills numbered as the panel steps through them.");
    said = watch.Feed(
        "HUD: kill sheet written: C:\\Users\\a\\AppData\\Local\\cs-demo-ui\\sheets\\match.kills.xlsx (177 kills; the "
        "demo's folder can't be written)\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0] ==
          "Kill sheet: C:\\Users\\a\\AppData\\Local\\cs-demo-ui\\sheets\\match.kills.xlsx, 177 kills numbered "
          "as the panel steps through them.");
    said = watch.Feed("HUD: kill sheet already there, kept as it is: C:\\demos\\match.kills.xlsx\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0] ==
          "Kill sheet: C:\\demos\\match.kills.xlsx is there already, kept as it is. Delete or rename it for "
          "a new one.");
    said = watch.Feed("HUD: kill sheet not written: can't create C:\\demos\\match.kills.xlsx.partial (error 5)\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0] == "No kill sheet: can't create C:\\demos\\match.kills.xlsx.partial (error 5)");
}

TEST_CASE("launcher status: the HUD's cost from its last cost lines, unreadable reads added up") {
    HudLogWatch watch;
    CHECK(watch.CostLine().empty());
    watch.Feed(
        "HUD panel: 31.2 us average, 80.0 us max over 4321 frames\n"
        "HUD update: 150.4 us average, 900.1 us max over 4321 frames, 2 unreadable probes\n"
        "HUD panel: 26.6 us average, 70.0 us max over 4400 frames\n"
        "HUD update: 140.2 us average, 800.0 us max over 4400 frames, 1 unreadable probes (CSV logging on)\n");
    CHECK(watch.CostLine() ==
          "HUD cost per frame: 27 \xC2\xB5s drawing the panel, 140 \xC2\xB5s reading the game "
          "(a frame at 144 fps is 6,944 \xC2\xB5s); unreadable memory reads: 3.");
}

TEST_CASE("launcher status: the CS2 version against the one the release was checked on") {
    CHECK(Cs2PatchVersion("ClientVersion=2000940\nPatchVersion=1.41.9.5\nProductName=cs2\n") == "1.41.9.5");
    CHECK(Cs2PatchVersion("PatchVersion=1.41.9.5\r\n") == "1.41.9.5");
    CHECK(Cs2PatchVersion("ProductName=cs2\n").empty());
    CHECK(CompareVersions("1.41.9.5", "1.41.9.5") == 0);
    CHECK(CompareVersions("1.41.10.0", "1.41.9.5") == 1);  // numbers, not text
    CHECK(CompareVersions("1.41.9", "1.41.9.0") == 0);
    CHECK(CompareVersions("1.40.12.1", "1.41.9.5") == -1);
    CHECK(Cs2VersionLine("1.41.9.6", "1.41.9.5").find("is newer than 1.41.9.5") != std::string::npos);
    CHECK(Cs2VersionLine("1.41.9.5", "1.41.9.5") == "CS2 1.41.9.5: the version this release was checked on.");
    CHECK(Cs2VersionLine("", "1.41.9.5").empty());
}

TEST_CASE("launcher status: the panel's settings from csdm_settings.json") {
    std::string json =
        "{\n  \"csdm_buttons_overlay\": true,\n  \"csdm_overlay_scale\": 1.2,\n"
        "  \"hud_graph_seconds\": 4.5,\n  \"hud_keys_pos\": [0.9, 0.7],\n  \"other\": 3\n}";
    std::vector<std::string> settings = HudSettingsIn(json);
    REQUIRE(settings.size() == 4);
    CHECK(settings[0] == "csdm_buttons_overlay true");
    CHECK(settings[1] == "hud_graph_seconds 4.5");
    CHECK(settings[2] == "hud_keys_pos [0.9, 0.7]");
    CHECK(settings[3] == "csdm_overlay_scale 1.2");
    CHECK(HudSettingsIn("{}").empty());
    CHECK(HudSettingsIn("{\"hud_key_lanes\":").empty());  // cut short: nothing made up
    // A slider's float as CS2 saves it, to 2 decimals (in game, 5 Nov 2026); short ones and other values as they are.
    std::vector<std::string> saved = HudSettingsIn(
        "{\"csdm_overlay_background_opacity\": 0.6274510025978088, \"hud_keys_pos\": [0.9862500429153442, 0.3171],"
        " \"csdm_overlay_scale\": 1.0, \"hud_graph_seconds\": -1.005}");
    REQUIRE(saved.size() == 4);
    CHECK(saved[0] == "hud_graph_seconds -1.00");
    CHECK(saved[1] == "hud_keys_pos [0.99, 0.32]");
    CHECK(saved[2] == "csdm_overlay_scale 1.0");
    CHECK(saved[3] == "csdm_overlay_background_opacity 0.63");
    // As CS2 writes the file, an array over several lines (in game, 6 Nov 2026): on one line.
    std::vector<std::string> written = HudSettingsIn(
        "{\n  \"hud_buttons_pos\": [\n    0.5081250667572021,\n    0.8773148655891418\n  ],\n  \"hud_steps\": 1\n}\n");
    REQUIRE(written.size() == 2);
    CHECK(written[0] == "hud_buttons_pos [0.51, 0.88]");
    CHECK(written[1] == "hud_steps 1");
}

TEST_CASE("launcher summary: someone else's shots by their name, the account signed in's as yours") {
    DemoSummary s;
    s.firstShots = 45;
    s.accurate = 34;
    s.tooEarly = 6;
    s.medianTooEarlyMs = 16;
    s.keptMoving = 2;
    s.movingOther = 1;
    s.counterStrafing = 5;
    s.medianCounterStrafingMs = 16;
    std::vector<std::string> named = FormatSummary(s, "w0nderful");
    REQUIRE(named.size() == 3);
    CHECK(named[0] == "w0nderful's first shots in this demo (each burst's first, warmup left out):");
    CHECK(named[2] ==
          "  One thing to practise: 5 of w0nderful's 9 moving first shots went mid counter-strafe, a median "
          "16 ms too early. Wait a moment longer before firing.");
    std::vector<std::string> yours = FormatSummary(s);
    REQUIRE(yours.size() == 3);
    CHECK(yours[0] == "Your first shots in this demo (each burst's first, warmup left out):");
    CHECK(yours[2] ==
          "  One thing to practise: 5 of your 9 moving first shots went mid counter-strafe, a median 16 ms "
          "too early. Wait a moment longer before you fire.");
    s.counterStrafing = 0;
    s.holding = 4;
    CHECK(PractiseLine(s, "b1t").find("4 of b1t's 9 moving first shots went with a movement key still held. Let go and "
                                      "counter-strafe before shooting.") != std::string::npos);
    s.gliding = 6;
    CHECK(PractiseLine(s, "b1t").find("went while gliding to a stop") != std::string::npos);
    // Control characters in a name from a demo don't reach the window.
    CHECK(SummaryOwner("a\nb\x1b") == "a b 's");
    CHECK(SummaryOwner("") == "your");
}

TEST_CASE("launcher player: the Steam account signed in, one set, or nobody") {
    FollowChoice me = ChooseFollowPlayer("", "hud-launcher.ini", 37106623);
    CHECK(me.steamId == kSteamId64Base + 37106623);
    CHECK(me.steamId == 76561197997372351ULL);
    CHECK(me.error.empty());
    CHECK(ChooseFollowPlayer("AUTO", "--player", 37106623).steamId == 76561197997372351ULL);
    CHECK(ChooseFollowPlayer("", "hud-launcher.ini", 0).steamId == 0);  // nobody signed in
    CHECK(ChooseFollowPlayer("off", "--player", 37106623).steamId == 0);
    FollowChoice set = ChooseFollowPlayer("76561198200982290", "hud-launcher.ini", 37106623);
    CHECK(set.steamId == 76561198200982290ULL);
    CHECK(set.how == "player 76561198200982290 (hud-launcher.ini)");
    // The summary says "your" only for the account signed in, set by "auto" or by its own SteamID64.
    CHECK(me.isYou);
    CHECK_FALSE(set.isYou);
    FollowChoice mine = ChooseFollowPlayer("76561197997372351", "--player", 37106623);
    CHECK(mine.isYou);
    CHECK(mine.how == "you (76561197997372351, --player)");
    CHECK_FALSE(ChooseFollowPlayer("76561197997372351", "--player", 0).isYou);  // nobody signed in
    CHECK_FALSE(ChooseFollowPlayer("b1t", "--player", 0).error.empty());
    CHECK_FALSE(ChooseFollowPlayer("12345", "--player", 0).error.empty());
    CHECK_FALSE(ChooseFollowPlayer("00000000000000001", "--player", 0).error.empty());
}

namespace {

HudIndexedBurst Burst(HudShotVerdict verdict, int until = -1, HudMoveKeys keys = HudMoveKeys::Unknown,
                      bool isInMatch = true) {
    HudIndexedBurst burst;
    burst.verdict = verdict;
    burst.ticksUntilAccurate = until;
    burst.keys = keys;
    burst.isInMatch = isInMatch;
    return burst;
}

}  // namespace

TEST_CASE("launcher summary: the panel's verdicts counted, warmup left out, how early as a median") {
    std::vector<HudIndexedBurst> bursts;
    for (int i = 0; i < 6; i++) {
        bursts.push_back(Burst(HudShotVerdict::Accurate));
    }
    bursts.back().isStopFromHit = true;
    bursts.push_back(Burst(HudShotVerdict::Moving, 2, HudMoveKeys::CounterStrafing));  // 31 ms
    bursts.push_back(Burst(HudShotVerdict::Moving, 4, HudMoveKeys::CounterStrafing));  // 63 ms
    bursts.push_back(Burst(HudShotVerdict::Moving, 6, HudMoveKeys::CounterStrafing));  // 94 ms
    bursts.push_back(Burst(HudShotVerdict::Moving, kHudKeptMoving, HudMoveKeys::Holding));
    bursts.push_back(Burst(HudShotVerdict::Moving, kHudTimingPending, HudMoveKeys::Gliding));
    bursts.push_back(Burst(HudShotVerdict::InAir, kHudKeptMoving));
    bursts.push_back(Burst(HudShotVerdict::Borderline, kHudTimingUnknown));
    bursts.push_back(Burst(HudShotVerdict::Recovering, kHudTimingUnknown));            // a fresh penalty: not accurate
    bursts.push_back(Burst(HudShotVerdict::Moving, 30, HudMoveKeys::Holding, false));  // warmup

    DemoSummary s = SummarizeBursts(bursts, 1.f / 64.f);
    CHECK(s.firstShots == 14);
    CHECK(s.accurate == 6);
    CHECK(s.recovering == 1);
    CHECK(s.unknown == 0);
    CHECK(s.tagged == 1);
    CHECK(s.tooEarly == 3);
    CHECK(s.medianTooEarlyMs == 63);
    CHECK(s.keptMoving == 1);
    CHECK(s.movingOther == 1);
    CHECK(s.inAir == 1);
    CHECK(s.atLimit == 1);
    CHECK(s.counterStrafing == 3);
    CHECK(s.holding == 1);
    CHECK(s.gliding == 1);
    CHECK(s.medianCounterStrafingMs == 63);

    std::vector<std::string> lines = FormatSummary(s);
    REQUIRE(lines.size() == 3);
    CHECK(lines[1] ==
          "  14 first shots: 6 accurate (43%), 1 of them tagged, 3 too early (median 63 ms), 1 kept "
          "moving, 1 in the air, 1 still recovering from a landing, draw or scope, 1 at the limit, 1 moving with no "
          "stop seen");
    CHECK(lines[2] ==
          "  One thing to practise: 3 of your 5 moving first shots went mid counter-strafe, a median 63 "
          "ms too early. Wait a moment longer before you fire.");
}

TEST_CASE("launcher summary: what to practise needs a few shots of one kind") {
    DemoSummary s;
    s.firstShots = 10;
    s.tooEarly = 4;
    s.holding = 2;
    s.gliding = 2;
    CHECK(PractiseLine(s).empty());
    s.holding = 3;
    CHECK(PractiseLine(s).find("3 of your 4 moving first shots went with a movement key still held") !=
          std::string::npos);
    s.gliding = 5;
    s.tooEarly = 8;
    CHECK(PractiseLine(s).find("5 of your 8 moving first shots went while you glided") != std::string::npos);
    CHECK(FormatSummary(DemoSummary()).empty());
}

TEST_CASE("launcher summary: progress.csv rows, pooled over the player's last demos") {
    DemoSummary s;
    s.firstShots = 46;
    s.accurate = 31;
    std::string text = ProgressCsvHeader();
    text += ProgressCsvRow("2026-11-01", "faceit1.dem", "de_mirage", 76561197997372351ULL, s);
    s.firstShots = 50;
    s.accurate = 25;
    text += ProgressCsvRow("2026-11-02", "faceit2.dem", "de_inferno", 76561197997372351ULL, s);
    text += ProgressCsvRow("2026-11-02", "pro, demo.dem", "de_nuke", 76561198000000001ULL, s);  // someone else
    CHECK(text.find("pro  demo.dem") != std::string::npos);  // a comma in a name doesn't break the row

    PooledProgress pooled = PoolProgress(text, 76561197997372351ULL, "faceit3.dem", 5);
    CHECK(pooled.demos == 2);
    CHECK(pooled.firstShots == 96);
    CHECK(pooled.accurate == 56);
    // This demo itself is left out (watched again), and only the last few count.
    CHECK(PoolProgress(text, 76561197997372351ULL, "faceit2.dem", 5).demos == 1);
    CHECK(PoolProgress(text, 76561197997372351ULL, "faceit3.dem", 1).firstShots == 50);
    CHECK(PoolProgress("", 76561197997372351ULL, "x.dem", 5).demos == 0);
    // The window's line: 56 of 96 is 58%.
    CHECK(PooledLine(pooled) == "Your last 2 other demos together: 58% accurate of 96 first shots.");
    // One demo before (in game, 5 Nov 2026: w0nderful's Nuke after his Ancient, 34 of 45).
    PooledProgress one;
    one.demos = 1;
    one.firstShots = 45;
    one.accurate = 34;
    CHECK(PooledLine(one, "w0nderful") == "w0nderful's other demo: 76% accurate of 45 first shots.");
    CHECK(PooledLine(PooledProgress()).empty());
}

TEST_CASE("launcher summary: a rerun replaces its row, each demo pools once, the file is kept whole") {
    constexpr uint64_t kMe = 76561197997372351ULL;
    constexpr uint64_t kOther = 76561198000000001ULL;
    DemoSummary s;
    s.firstShots = 40;
    s.accurate = 20;
    // Empty: the header, then the row.
    std::string text = ProgressCsvWith("", ProgressCsvRow("2026-11-01", "a.dem", "de_nuke", kMe, s), kMe, "a.dem");
    CHECK(text.find(ProgressCsvHeader()) == 0);
    text = ProgressCsvWith(text, ProgressCsvRow("2026-11-01", "a.dem", "de_nuke", kOther, s), kOther, "a.dem");
    s.firstShots = 50;
    text = ProgressCsvWith(text, ProgressCsvRow("2026-11-02", "b.dem", "de_mirage", kMe, s), kMe, "b.dem");
    // a.dem again (review of 5 Nov 2026: reruns added rows and pooled as more demos): its row is replaced, the
    // other player's row of it stays.
    s.firstShots = 44;
    text = ProgressCsvWith(text, ProgressCsvRow("2026-11-03", "a.dem", "de_nuke", kMe, s), kMe, "a.dem");
    CHECK(text.find("2026-11-01,a.dem,de_nuke,76561197997372351") == std::string::npos);
    CHECK(text.find("2026-11-03,a.dem,de_nuke,76561197997372351,44") != std::string::npos);
    CHECK(text.find("2026-11-01,a.dem,de_nuke,76561198000000001") != std::string::npos);
    PooledProgress pooled = PoolProgress(text, kMe, "c.dem", 5);
    CHECK(pooled.demos == 2);
    CHECK(pooled.firstShots == 94);
    // A file from before: the same demo three times counts once, its latest row.
    std::string old = ProgressCsvHeader() + ProgressCsvRow("2026-11-01", "a.dem", "m", kMe, s) +
                      ProgressCsvRow("2026-11-02", "a.dem", "m", kMe, s) +
                      ProgressCsvRow("2026-11-03", "b.dem", "m", kMe, s);
    s.firstShots = 10;
    old += ProgressCsvRow("2026-11-04", "a.dem", "m", kMe, s);
    PooledProgress once = PoolProgress(old, kMe, "c.dem", 5);
    CHECK(once.demos == 2);
    CHECK(once.firstShots == 10 + 44);
    // A name with a comma is stored with a space: this demo is still left out.
    std::string comma = ProgressCsvWith("", ProgressCsvRow("2026-11-01", "a,b.dem", "m", kMe, s), kMe, "a,b.dem");
    CHECK(PoolProgress(comma, kMe, "a,b.dem", 5).demos == 0);
    CHECK(ProgressCsvWith(comma, ProgressCsvRow("2026-11-02", "a,b.dem", "m", kMe, s), kMe, "a,b.dem")
              .find("2026-11-01") == std::string::npos);
    // Saved by hand without a last newline, or with Windows line ends: no rows run together.
    std::string byHand = "date,demo\r\n2026-10-30,x.dem,m,76561197997372351,30,15";
    std::string fixed = ProgressCsvWith(byHand, ProgressCsvRow("2026-11-05", "y.dem", "m", kMe, s), kMe, "y.dem");
    CHECK(fixed.find("2026-10-30,x.dem,m,76561197997372351,30,15\n2026-11-05,y.dem") != std::string::npos);
    CHECK(PoolProgress(fixed, kMe, "z.dem", 5).demos == 2);
}

TEST_CASE("launcher summary: progress.csv counts recovering, and a file from before that column still reads") {
    constexpr uint64_t kMe = 76561197997372351ULL;
    DemoSummary s;
    s.firstShots = 40;
    s.accurate = 20;
    s.counterStrafing = 2;
    s.recovering = 3;
    CHECK(ProgressCsvHeader().find(",counter_strafing,recovering\n") != std::string::npos);
    std::string row = ProgressCsvRow("2026-11-06", "b.dem", "m", kMe, s);
    CHECK(row.substr(row.size() - 5) == ",2,3\n");

    const std::string oldRow = "2026-11-01,a.dem,m,76561197997372351,30,15,0,0,-1,0,0,0,0,0,0,0,0\n";
    std::string old =
        "date,demo,map,steamid,first_shots,accurate,tagged,too_early,median_too_early_ms,kept_moving,moving_other,"
        "in_air,at_limit,unknown,holding,gliding,counter_strafing\n" +
        oldRow;
    PooledProgress pooled = PoolProgress(old, kMe, "b.dem", 5);
    CHECK(pooled.demos == 1);
    CHECK(pooled.firstShots == 30);
    CHECK(pooled.accurate == 15);
    // The current header goes in place of the old one; the old row stays as it is.
    std::string updated = ProgressCsvWith(old, row, kMe, "b.dem");
    CHECK(updated == ProgressCsvHeader() + oldRow + row);
    CHECK(PoolProgress(updated, kMe, "c.dem", 5).firstShots == 70);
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
    CHECK(std::string(HudMoveKeysName(HudMoveKeys::CounterStrafing)) == "counter_strafing");
}
