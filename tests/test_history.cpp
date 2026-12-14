#define _CRT_SECURE_NO_WARNINGS
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "history_test_file.h"
#include "hud_history_file.h"
#include "hud_history_store.h"
#include "hud_panel_model.h"
#include "hud_shot_index.h"
#include "hud_shots.h"
#include "hud_weapon.h"
#include "win_files.h"

namespace {

HudFileRecord Moving(float vx, float vy, uint16_t itemDef = 7, uint16_t pawn = 104) {
    HudFileRecord r;
    r.isPresent = true;
    r.isAlive = true;
    r.hasVelocity = true;
    r.hasButtons = true;
    r.vx = vx;
    r.vy = vy;
    r.buttons = 0x8;
    r.itemDef = itemDef;
    r.pawnIndex = pawn;
    r.isOnGround = 1;
    r.isScoped = 0;
    r.weaponMode = 0;
    return r;
}

void CheckSameSample(const HudHistorySample& a, const HudHistorySample& b) {
    CHECK(a.tick == b.tick);
    CHECK(a.speed == b.speed);
    CHECK(a.fraction == b.fraction);
    CHECK(a.maxSpeed == b.maxSpeed);
    CHECK(a.showsThreshold == b.showsThreshold);
    CHECK(a.hasButtons == b.hasButtons);
    CHECK(a.isOnGround == b.isOnGround);
    CHECK(a.buttons == b.buttons);
    CHECK(a.accuracy == b.accuracy);
    CHECK(a.isDrawn == b.isDrawn);
    CHECK(a.isHit == b.isHit);
    CHECK(a.hitPunchMs == b.hitPunchMs);
}

void CheckSameTracker(const HudShotTracker& a, const HudShotTracker& b) {
    REQUIRE(a.MarkerCount() == b.MarkerCount());
    for (int i = 0; i < a.MarkerCount(); i++) {
        CHECK(a.Marker(i).tick == b.Marker(i).tick);
        CHECK(a.Marker(i).speed == b.Marker(i).speed);
        CHECK(a.Marker(i).verdict == b.Marker(i).verdict);
    }
    const HudBurst& x = a.LatestBurst();
    const HudBurst& y = b.LatestBurst();
    CHECK(x.hasShot == y.hasShot);
    CHECK(x.tick == y.tick);
    CHECK(x.speed == y.speed);
    CHECK(x.threshold == y.threshold);
    CHECK(x.verdict == y.verdict);
    CHECK(x.burstShots == y.burstShots);
    CHECK(x.ticksAccurateBefore == y.ticksAccurateBefore);
    CHECK(x.ticksUntilAccurate == y.ticksUntilAccurate);
    CHECK(x.isTickRead == y.isTickRead);
    CHECK(x.isStopFromHit == y.isStopFromHit);
}

void CheckSameHistory(const HudSpeedHistory& a, const HudSpeedHistory& b, int from, int to) {
    for (int tick = from; tick <= to; tick++) {
        const HudHistorySample* x = a.At(tick);
        const HudHistorySample* y = b.At(tick);
        REQUIRE((x == nullptr) == (y == nullptr));
        if (x != nullptr) {
            CheckSameSample(*x, *y);
        }
    }
}

}  // namespace

TEST_CASE("history file: reads back what the generator's layout holds") {
    std::vector<TestPlayer> players = {{76561197960690195ULL, 10, "b1t", {}}, {0, 3, "BOT Kurt", {}}};
    for (int t = 0; t < 50; t++) {
        HudFileRecord a = Moving(100.f + t, -20.f);
        a.shots = t == 7 ? 2 : 0;
        a.buttons = 0x8 | (uint64_t)1 << 33;
        a.hasModifier = t > 0;
        a.isHit = t == 7;
        a.isCrouched = t % 2;
        players[0].records.push_back(a);
        HudFileRecord b = Moving(0.f, 0.f, 9, 200);
        b.isScoped = 1;
        b.weaponMode = 1;
        b.isOnGround = t % 3 - 1;
        b.hasButtons = false;
        b.buttons = 0;
        players[1].records.push_back(b);
    }
    std::string path = WriteTestFile("hud_test_history.hudhist", TestFileBytes(1000, 50, players));

    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK(file.FirstTick() == 1000);
    CHECK(file.LastTick() == 1049);
    CHECK(file.PlayerCount() == 2);
    CHECK(file.MapName() == "de_ancient");
    CHECK(file.TickInterval() == 1.f / 64.f);
    CHECK(file.PlayerName(0) == "b1t");
    CHECK(file.FindPlayer(76561197960690195ULL, 99) == 0);
    CHECK(file.FindPlayer(0, 3) == 1);
    CHECK(file.FindPlayer(0, 10) == -1);
    CHECK(file.FindPlayer(1, 3) == -1);

    std::vector<HudFileRecord> out;
    REQUIRE(file.Read(0, 1005, 1009, &out));
    REQUIRE(out.size() == 5);
    CHECK(out[2].vx == 107.f);
    CHECK(out[2].vy == -20.f);
    CHECK(out[2].shots == 2);
    CHECK(out[2].buttons == (0x8 | (uint64_t)1 << 33));
    CHECK(out[2].itemDef == 7);
    CHECK(out[2].pawnIndex == 104);
    CHECK(out[2].isPresent);
    CHECK(out[2].isAlive);
    CHECK(out[2].hasVelocity);
    CHECK(out[2].hasButtons);
    CHECK(out[2].isOnGround == 1);
    CHECK(out[2].isScoped == 0);
    CHECK(out[2].weaponMode == 0);
    CHECK(out[2].hasModifier);
    CHECK(out[2].isHit);
    CHECK_FALSE(out[1].isHit);
    CHECK(out[2].isCrouched == 1);
    CHECK(out[1].isCrouched == 0);

    REQUIRE(file.Read(1, 995, 1001, &out));
    REQUIRE(out.size() == 7);
    CHECK_FALSE(out[0].isPresent);
    CHECK_FALSE(out[4].isPresent);
    CHECK(out[5].isPresent);
    CHECK(out[5].isScoped == 1);
    CHECK(out[5].weaponMode == 1);
    CHECK(out[5].isOnGround == -1);
    CHECK(out[6].isOnGround == 0);
    CHECK(out[6].isCrouched == -1);
    CHECK_FALSE(out[6].hasButtons);
    REQUIRE(file.Read(0, 2000, 2010, &out));
    CHECK_FALSE(out[0].isPresent);
    CHECK_FALSE(file.Read(5, 1000, 1001, &out));
    std::remove(path.c_str());
}

TEST_CASE("history file: reads tools/history's fixture field by field") {
    std::string source = __FILE__;
    std::string path = source.substr(0, source.find_last_of("\\/") + 1) + "fixtures/history.hudhist";
    HudHistoryFile file;
    std::string error;
    REQUIRE_MESSAGE(file.Open(path.c_str(), &error), (path + ": " + error));
    CHECK(file.Version() == kHudHistoryFileVersion);
    CHECK(file.FirstTick() == 100);
    CHECK(file.LastTick() == 102);
    CHECK(file.TickInterval() == 1.f / 64.f);
    CHECK(file.Flags() == kHudHistoryShotTable);
    CHECK(file.MapName() == "de_ancient");
    REQUIRE(file.PlayerCount() == 3);
    CHECK(file.PlayerSteamId(0) == 76561198246607476ULL);
    CHECK(file.PlayerControllerIndex(0) == 9);
    CHECK(file.PlayerName(0) == "b1t");
    CHECK(file.PlayerSteamId(1) == 0);
    CHECK(file.PlayerControllerIndex(1) == 3);
    CHECK(file.PlayerName(1) == "BOT Kurt with a name far too long to fit in for");
    CHECK(file.PlayerName(2) == "c");

    std::vector<HudFileRecord> records;
    REQUIRE(file.Read(0, 100, 102, &records));
    CHECK_FALSE(records[0].isPresent);
    const HudFileRecord a = records[1];
    CHECK(a.vx == -144.3f);
    CHECK(a.vy == 5.98f);
    CHECK(a.buttons == (0x8 | (uint64_t)1 << 33));
    CHECK(a.itemDef == 7);
    CHECK(a.pawnIndex == 104);
    CHECK(a.isPresent);
    CHECK(a.isAlive);
    CHECK(a.hasVelocity);
    CHECK(a.hasButtons);
    CHECK(a.isInMatch);
    CHECK_FALSE(a.hasModifier);
    CHECK_FALSE(a.isHit);
    CHECK(a.isOnGround == 1);
    CHECK(a.isScoped == 0);
    CHECK(a.weaponMode == -1);
    CHECK(a.isCrouched == 1);
    CHECK(a.shots == 1);
    CHECK(a.modifier == -1.f);
    REQUIRE(file.Read(1, 100, 100, &records));
    const HudFileRecord b = records[0];
    CHECK(b.vx == 0.5f);
    CHECK(b.vy == -250.f);
    CHECK(b.itemDef == 9);
    CHECK(b.pawnIndex == 200);
    CHECK_FALSE(b.hasButtons);
    CHECK(b.hasModifier);
    CHECK(b.isHit);
    CHECK_FALSE(b.isInMatch);
    CHECK(b.isOnGround == 0);
    CHECK(b.isScoped == 1);
    CHECK(b.weaponMode == 1);
    CHECK(b.isCrouched == 0);
    CHECK(b.shots == 2);
    CHECK(b.modifier == 0.265846f);

    REQUIRE(file.HasShotTable());
    REQUIRE(file.Shots().size() == 4);
    int count = 0;
    const HudFileShot* died = file.ShotAt(1, 100, &count);
    REQUIRE(died != nullptr);
    CHECK(count == 2);
    CHECK(died->itemDef == 4);
    CHECK(died->isShooterDying);
    CHECK(died->record.mode == 0);
    CHECK(died->record.inaccuracy == 0.0056f);
    CHECK(died->record.spread == 0.002f);
    CHECK(died->hasRecoilIndexBefore);
    CHECK(died->recoilIndexBefore == 0.f);
    CHECK_FALSE(died->record.hasExtra);
    CHECK(died->hasPenaltyBefore);
    CHECK(died->penaltyBefore == 0.0056f);
    CHECK_FALSE(died->hasPenaltyAfter);
    CHECK(died->hasPunchBefore);
    CHECK(died->punchBefore.ticksSinceBase == 4252.0713f);
    CHECK_FALSE(died->hasPunchAfter);
    CHECK(died->hitsEnemy == 0);
    CHECK_FALSE(file.Shots()[1].isShooterDying);
    const HudFileShot* extra = file.ShotAt(0, 101);
    REQUIRE(extra != nullptr);
    CHECK(extra->itemDef == 9);
    CHECK(extra->hitsEnemy == 1);
    CHECK(extra->record.mode == 1);
    CHECK(extra->record.inaccuracy == 0.0169429f);
    CHECK(extra->record.spread == 0.0006f);
    CHECK(extra->recoilIndexBefore == 1.25f);
    CHECK(extra->record.recoilIndex == 1.25f);
    CHECK(extra->record.hasExtra);
    CHECK(extra->record.inaccuracyMove == 0.0084862f);
    CHECK(extra->record.inaccuracyAir == 0.f);
    CHECK(extra->penaltyBefore == 0.0084567f);
    CHECK(extra->penaltyAfter == 0.0162367f);
    CHECK(extra->punchBefore.angle[0] == -3.564f);
    CHECK(extra->punchBefore.angle[1] == 0.25f);
    CHECK(extra->punchBefore.angle[2] == 27.f);
    CHECK(extra->punchBefore.ticksSinceBase == 7.0714f);
    CHECK(extra->punchAfter.angle[0] == -1.5f);
    CHECK(extra->punchAfter.angle[2] == -0.75f);
    CHECK(extra->punchAfter.ticksSinceBase == -0.4286f);
    CHECK(file.ShotAt(2, 101) != nullptr);

    REQUIRE(file.HasKillTable());
    REQUIRE(file.Kills().size() == 2);
    const HudFileKill& headshot = file.Kills()[0];
    CHECK(headshot.tick == 101);
    CHECK(headshot.killer == 0);
    CHECK(headshot.victim == 1);
    CHECK(headshot.assister == 2);
    CHECK(headshot.itemDef == 7);
    CHECK(headshot.flags ==
          (kHudKillHeadshot | kHudKillThroughSmoke | kHudKillAttackerBlind | kHudKillInMatch | kHudKillAfterPlant));
    CHECK(headshot.round == 14);
    CHECK(headshot.roundSeconds == 37.25f);
    CHECK(headshot.roundTimeSeconds == 115.f);
    CHECK(headshot.distance == 512.5f);
    CHECK(headshot.weapon == "AK-47");
    const HudFileKill& world = file.Kills()[1];
    CHECK(world.killer == -1);
    CHECK(world.assister == -1);
    CHECK(world.flags == (kHudKillWallbang | kHudKillNoScope | kHudKillTeamKill | kHudKillFlashAssist));
    CHECK(world.roundSeconds == -1.f);
    CHECK(world.roundTimeSeconds == -1.f);
    CHECK(world.distance == -1.f);
    CHECK(world.weapon == "World with a name far too l");

    REQUIRE(file.HasKickTable());
    REQUIRE(file.Kicks().size() == 3);
    const HudFileKick& kick = file.Kicks()[0];
    CHECK(kick.player == 0);
    CHECK(kick.tick == 100);
    CHECK(kick.angle[0] == -0.537231445f);
    CHECK(kick.angle[1] == 0.f);
    CHECK(kick.angle[2] == 0.f);
    CHECK(file.Kicks()[1].player == 2);
    CHECK(file.Kicks()[1].tick == 100);
    CHECK(file.Kicks()[1].angle[0] == -1.96985495f);
    CHECK(file.Kicks()[1].angle[1] == 0.25f);
    CHECK(file.Kicks()[1].angle[2] == -0.75f);
    const HudFileKick& bot = file.Kicks()[2];
    CHECK(bot.player == 1);
    CHECK(bot.tick == 102);
    CHECK(bot.angle[0] == -3.35863495f);
    CHECK(bot.angle[1] == -1.5f);
    CHECK(bot.angle[2] == 2.f);
}

TEST_CASE("history file: refuses what isn't a whole file of this version") {
    std::vector<TestPlayer> players = {{1, 2, "a", std::vector<HudFileRecord>(10)}};
    std::vector<uint8_t> good = TestFileBytes(0, 10, players);
    std::string error;
    HudHistoryFile file;

    std::vector<uint8_t> cut(good.begin(), good.end() - 1);
    std::string path = WriteTestFile("hud_test_cut.hudhist", cut);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "cut short in its records");

    std::vector<uint8_t> magic = good;
    magic[0] = 'X';
    path = WriteTestFile("hud_test_magic.hudhist", magic);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "not a history file");

    std::vector<uint8_t> version = good;
    version[8] = (uint8_t)(kHudHistoryFileVersion + 1);
    path = WriteTestFile("hud_test_version.hudhist", version);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "another version of the history file");

    std::vector<uint8_t> old = TestFileBytes(0, 10, players, {}, {}, 1);
    path = WriteTestFile("hud_test_version1.hudhist", old);
    CHECK(file.Open(path.c_str(), &error));
    file.Close();
    std::remove(path.c_str());

    CHECK_FALSE(file.Open(TestTempPath("hud_test_none.hudhist").c_str(), &error));
    CHECK(error == HudHistoryFile::kNotOpened);
    CHECK(std::string(HudHistoryFile::kNotOpened) == "can't be opened");
    CHECK_FALSE(file.IsOpen());
    for (const char* name : {"hud_test_cut.hudhist", "hud_test_magic.hudhist", "hud_test_version.hudhist"}) {
        std::remove(TestTempPath(name).c_str());
    }
}

#ifdef _WIN32
TEST_CASE("history file: opens by a path outside the ANSI code page") {
    std::vector<TestPlayer> players = {{1, 2, "a", std::vector<HudFileRecord>(10)}};
    std::vector<uint8_t> old = TestFileBytes(0, 10, players, {}, {}, 1);
    std::string error;
    HudHistoryFile file;
    std::wstring wide = Widen(TestTempPath("hud_test_\xd0\xa2\xd0\xb5\xd1\x81\xd1\x82.hudhist"));
    std::FILE* wideFile = _wfopen(wide.c_str(), L"wb");
    REQUIRE(wideFile != nullptr);
    REQUIRE(std::fwrite(old.data(), 1, old.size(), wideFile) == old.size());
    std::fclose(wideFile);
    CHECK(file.Open(wide.c_str(), &error));
    file.Close();
    _wremove(wide.c_str());
}
#endif

TEST_CASE("history file: version 6's kill table, read back in tick order as format.go writes it") {
    std::vector<TestPlayer> players = {{1, 2, "b1t", std::vector<HudFileRecord>(10)},
                                       {3, 4, "YEKINDAR", std::vector<HudFileRecord>(10)}};
    HudFileKill headshot;
    headshot.tick = 105;
    headshot.killer = 0;
    headshot.victim = 1;
    headshot.itemDef = 16;
    headshot.flags = kHudKillHeadshot | kHudKillInMatch | kHudKillAfterPlant;
    headshot.round = 14;
    headshot.roundSeconds = 37.25f;
    headshot.roundTimeSeconds = 115.f;
    headshot.distance = 512.5f;
    headshot.weapon = "M4A4";
    HudFileKill world;
    world.tick = 107;
    world.killer = -1;
    world.victim = 0;
    world.weapon = "World";
    std::string error;
    HudHistoryFile file;

    std::string path =
        WriteTestFile("hud_test_kills.hudhist", TestFileBytes(100, 10, players, {}, {world, headshot}, 6));
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK(file.Version() == 6);
    CHECK(file.HasKillTable());
    CHECK_FALSE(file.HasShotTable());
    REQUIRE(file.Kills().size() == 2);
    const HudFileKill& first = file.Kills()[0];
    CHECK(first.tick == 105);
    CHECK(first.killer == 0);
    CHECK(first.victim == 1);
    CHECK(first.assister == -1);
    CHECK(first.itemDef == 16);
    CHECK(first.flags == (kHudKillHeadshot | kHudKillInMatch | kHudKillAfterPlant));
    CHECK(first.round == 14);
    CHECK(first.roundSeconds == 37.25f);
    CHECK(first.roundTimeSeconds == 115.f);
    CHECK(first.distance == 512.5f);
    CHECK(first.weapon == "M4A4");
    CHECK(file.Kills()[1].killer == -1);
    CHECK(file.Kills()[1].roundSeconds == -1.f);
    CHECK(file.Kills()[1].distance == -1.f);
    CHECK(file.Kills()[1].weapon == "World");
    std::vector<HudFileRecord> records;
    CHECK(file.Read(1, 100, 109, &records));
    file.Close();

    path = WriteTestFile("hud_test_kills5.hudhist", TestFileBytes(100, 10, players, {}, {}, 5));
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK_FALSE(file.HasKillTable());
    CHECK(file.Kills().empty());
    file.Close();

    std::vector<uint8_t> cut = TestFileBytes(100, 10, players, {}, {headshot});
    cut.resize(cut.size() - 1);
    path = WriteTestFile("hud_test_kills_cut.hudhist", cut);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "cut short in its kill table");

    HudFileKill stranger = headshot;
    stranger.victim = 2;
    path = WriteTestFile("hud_test_kills_range.hudhist", TestFileBytes(100, 10, players, {}, {stranger}));
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "kill table out of range");
    for (const char* name : {"hud_test_kills.hudhist", "hud_test_kills5.hudhist", "hud_test_kills_cut.hudhist",
                             "hud_test_kills_range.hudhist"}) {
        std::remove(TestTempPath(name).c_str());
    }
}

TEST_CASE("history file: version 9's kick table, read back as format.go writes it") {
    std::vector<TestPlayer> players = {{1, 2, "b1t", std::vector<HudFileRecord>(10)},
                                       {3, 4, "YEKINDAR", std::vector<HudFileRecord>(10)}};
    HudFileKill kill;
    kill.tick = 108;
    kill.victim = 1;
    kill.killer = 0;
    auto kick = [](int player, int tick, float pitch) {
        HudFileKick k;
        k.player = player;
        k.tick = tick;
        k.angle[0] = pitch;
        k.angle[1] = 0.125f;
        k.angle[2] = -0.5f;
        return k;
    };
    std::vector<HudFileKick> kicks = {kick(1, 106, -3.35863495f), kick(0, 103, -0.537231445f),
                                      kick(1, 103, -1.96985495f), kick(0, 105, -0.75f)};
    TestShot shot = {0, 104, 7, 0, {}};
    std::vector<TestPlayer> shooting = players;
    shooting[0].records[4].shots = 1;
    std::string error;
    HudHistoryFile file;

    std::string path = WriteTestFile("hud_test_kicks.hudhist",
                                     TestFileBytes(100, 10, shooting, {shot}, {kill}, kHudHistoryFileVersion, kicks));
    REQUIRE_MESSAGE(file.Open(path.c_str(), &error), error);
    CHECK(file.Version() == 9);
    CHECK(file.HasShotTable());
    CHECK(file.Kills().size() == 1);
    REQUIRE(file.HasKickTable());
    const std::vector<HudFileKick>& read = file.Kicks();
    REQUIRE(read.size() == 4);
    CHECK((read[0].tick == 103 && read[0].player == 0));
    CHECK((read[1].tick == 103 && read[1].player == 1));
    CHECK((read[2].tick == 105 && read[2].player == 0));
    CHECK((read[3].tick == 106 && read[3].player == 1));
    CHECK(read[0].angle[0] == -0.537231445f);
    CHECK(read[1].angle[0] == -1.96985495f);
    CHECK(read[3].angle[1] == 0.125f);
    CHECK(read[3].angle[2] == -0.5f);

    CHECK(HudFindKick(read, 0, 100, 109) == &read[2]);
    CHECK(HudFindKick(read, 0, 100, 104) == &read[0]);
    CHECK(HudFindKick(read, 0, 103, 103) == &read[0]);
    CHECK(HudFindKick(read, 1, 103, 105) == &read[1]);
    CHECK(HudFindKick(read, 1, 106, 106) == &read[3]);
    CHECK(HudFindKick(read, 1, 104, 105) == nullptr);
    CHECK(HudFindKick(read, 0, 106, 109) == nullptr);
    CHECK(HudFindKick(read, 0, 100, 102) == nullptr);
    CHECK(HudFindKick(read, 2, 100, 109) == nullptr);
    CHECK(HudFindKick({}, 0, 100, 109) == nullptr);
    file.Close();
    CHECK(file.Kicks().empty());

    path = WriteTestFile("hud_test_kicks8.hudhist", TestFileBytes(100, 10, players, {}, {kill}, 8, kicks));
    REQUIRE_MESSAGE(file.Open(path.c_str(), &error), error);
    CHECK_FALSE(file.HasKickTable());
    CHECK(file.Kicks().empty());
    CHECK(file.Kills().size() == 1);
    file.Close();

    path = WriteTestFile("hud_test_kicks0.hudhist", TestFileBytes(100, 10, players, {}, {kill}));
    REQUIRE_MESSAGE(file.Open(path.c_str(), &error), error);
    CHECK(file.HasKickTable());
    CHECK(file.Kicks().empty());
    file.Close();

    std::vector<uint8_t> cut = TestFileBytes(100, 10, players, {}, {kill}, kHudHistoryFileVersion, kicks);
    cut.resize(cut.size() - 1);
    path = WriteTestFile("hud_test_kicks_cut.hudhist", cut);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "cut short in its kick table");

    std::vector<uint8_t> small = TestFileBytes(100, 10, players, {}, {}, kHudHistoryFileVersion, kicks);
    small[108] = kHudHistoryKickEntrySize - 1;
    path = WriteTestFile("hud_test_kicks_size.hudhist", small);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "kick table out of range");

    std::vector<uint8_t> shortHeader = TestFileBytes(100, 10, players, {}, {}, kHudHistoryFileVersion, kicks);
    shortHeader[12] = 104;
    path = WriteTestFile("hud_test_kicks_header.hudhist", shortHeader);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "header out of range");

    for (HudFileKick stranger : {kick(2, 103, 0.f), kick(0, 99, 0.f), kick(0, 110, 0.f)}) {
        path = WriteTestFile("hud_test_kicks_range.hudhist",
                             TestFileBytes(100, 10, players, {}, {}, kHudHistoryFileVersion, {stranger}));
        CHECK_FALSE(file.Open(path.c_str(), &error));
        CHECK(error == "kick table out of range");
    }
    for (const char* name :
         {"hud_test_kicks.hudhist", "hud_test_kicks8.hudhist", "hud_test_kicks0.hudhist", "hud_test_kicks_cut.hudhist",
          "hud_test_kicks_size.hudhist", "hud_test_kicks_header.hudhist", "hud_test_kicks_range.hudhist"}) {
        std::remove(TestTempPath(name).c_str());
    }
}

TEST_CASE("history record: the HUD's own speed, limit and colours") {
    HudShotLimit previous = {true, 50.f};
    HudFileRecord ak = Moving(60.f, 80.f);
    ak.shots = 1;
    HudTickRecord record = HudRecordFromFile(ak, 500, 42, &previous);
    CHECK(record.tick == 500);
    CHECK(record.player == 42);
    CHECK(record.isFromFile);
    REQUIRE(record.hasSample);
    CHECK(record.sample.speed == 100.f);
    CHECK(record.sample.fraction == HudBarFraction(100.f, 215.f));
    CHECK(record.sample.maxSpeed == 215.f);
    CHECK(record.sample.showsThreshold);
    CHECK(record.sample.accuracy == HudSpeedAccuracy::Moving);
    CHECK(record.sample.buttons == 0x8);
    CHECK(record.sample.isOnGround == 1);
    CHECK(record.sample.isDrawn);
    CHECK(record.limit.hasThreshold);
    CHECK(record.limit.threshold == GetHudAccuracyThreshold(215.f));
    REQUIRE(record.callCount == 1);
    CHECK(record.calls[0].kind == HudTrackerCallKind::Update);
    CHECK(record.calls[0].shots == 1);
    CHECK(record.calls[0].shotLimit.threshold == 50.f);

    HudFileRecord awp = Moving(3.3f, 4.4f, 9);
    awp.isScoped = 1;
    record = HudRecordFromFile(awp, 1, 42, nullptr);
    CHECK(record.limit.threshold == GetHudAccuracyThreshold(100.f));
    CHECK(record.sample.maxSpeed == 100.f);
    CHECK(record.sample.speed == std::sqrt(3.3f * 3.3f + 4.4f * 4.4f));
    CHECK(record.sample.accuracy == HudSpeedAccuracy::Accurate);
    CHECK(record.calls[0].shotLimit.threshold == record.limit.threshold);

    HudFileRecord knife = Moving(200.f, 0.f, 507);
    knife.isAlive = false;
    knife.hasButtons = false;
    record = HudRecordFromFile(knife, 1, 42, nullptr);
    CHECK_FALSE(record.sample.showsThreshold);
    CHECK(record.sample.speed == 0.f);
    CHECK(record.sample.buttons == 0);
    CHECK_FALSE(record.sample.hasButtons);
    CHECK(record.sample.fraction == 0.f);

    record = HudRecordFromFile(Moving(10.f, 0.f, 9999), 1, 42, nullptr);
    CHECK_FALSE(record.limit.hasThreshold);
    CHECK(record.limit.threshold == 0.f);

    record = HudRecordFromFile(awp, 1, 42, nullptr);
    CHECK(record.recovery.heldItemDef == 9);
    CHECK(record.recovery.heldModeIndex == 1);
    record = HudRecordFromFile(Moving(0.f, 0.f, 42), 1, 42, nullptr);
    CHECK(record.recovery.heldItemDef == 42);
    CHECK(record.recovery.heldModeIndex == 0);
    CHECK(HudRecordFromFile(Moving(0.f, 0.f, 0), 1, 42, nullptr).recovery.heldModeIndex == -1);
    CHECK(HudRecordFromFile(knife, 1, 42, nullptr).recovery.heldModeIndex == -1);
}

TEST_CASE("history record: calls that change nothing aren't kept") {
    HudTickRecord record;
    HudTrackerCall update;
    update.tick = 10;
    update.shots = 0;
    HudRecordCall(&record, update);
    HudRecordCall(&record, update);
    CHECK(record.callCount == 1);
    update.shots = 2;
    HudRecordCall(&record, update);
    CHECK(record.callCount == 2);
    HudTrackerCall gap;
    gap.kind = HudTrackerCallKind::Gap;
    HudRecordCall(&record, gap);
    HudRecordCall(&record, gap);
    CHECK(record.callCount == 3);
    HudTrackerCall added;
    added.kind = HudTrackerCallKind::AddShot;
    added.shots = 0;
    HudRecordCall(&record, added);
    CHECK(record.callCount == 3);
    added.shots = 1;
    HudRecordCall(&record, added);
    CHECK(record.callCount == 4);
    HudRecordCall(&record, added);
    CHECK(record.callCount == 4);
    CHECK(record.isCallsCut);
}

namespace {

struct LiveRun {
    HudSpeedHistory history;
    HudShotTracker tracker;
    HudRetention retention;
    uint32_t pass = 1;
    uint64_t player = 7;
    int pawn = 104;

    void Frame(int tick, float speed, float threshold, int ground, int shots, HudShotLimit limit, bool gap,
               uint64_t buttons, std::vector<HudTrackerCall> added = {}) {
        HudSpeedAccuracy accuracy = HudSpeedAccuracyFor(speed, threshold);
        history.Push(tick, speed, 215.f, threshold > 0.f, buttons, true, ground, accuracy);
        HudTickRecord& record = retention.Live(tick, player, pawn, pass);
        record.hasSample = true;
        record.sample = *history.At(tick);
        record.isNetworked = true;
        record.timeScale = 1.f;
        record.limit = {threshold > 0.f, threshold};
        if (gap) {
            HudTrackerCall call;
            call.kind = HudTrackerCallKind::Gap;
            Apply(&record, call);
        }
        HudTrackerCall update;
        update.tick = tick;
        update.speed = speed;
        update.threshold = threshold;
        update.hasThreshold = threshold > 0.f;
        update.isOnGround = (int8_t)ground;
        update.shots = shots;
        update.shotLimit = limit;
        Apply(&record, update);
        for (const HudTrackerCall& call : added) {
            Apply(&record, call);
        }
    }

    void Apply(HudTickRecord* record, const HudTrackerCall& call) {
        tracker.Apply(call);
        HudRecordCall(record, call);
    }

    void Undrawn(int tick, uint64_t buttons) {
        history.PushUndrawn(tick, buttons, true);
        HudTickRecord& record = retention.Live(tick, player, pawn, pass);
        record.hasSample = true;
        record.sample = *history.At(tick);
    }
};

void PlayStretch(LiveRun& run, int from, int to, unsigned seed) {
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    float speed = 0.f;
    HudShotLimit lastLimit = {true, 73.1f};
    for (int tick = from; tick <= to; tick++) {
        speed += unit(random) < 0.5f ? 21.f : -30.f;
        speed = speed < 0.f ? 0.f : speed > 215.f ? 215.f : speed;
        float threshold = unit(random) < 0.05f ? 0.f : 73.1f;
        int ground = unit(random) < 0.08f ? 0 : unit(random) < 0.01f ? -1 : 1;
        int shots = unit(random) < 0.12f ? 1 + (int)(unit(random) * 2) : 0;
        bool gap = unit(random) < 0.02f;
        uint64_t buttons = (uint64_t)(unit(random) * 2048);
        if (unit(random) < 0.03f && tick + 2 <= to) {
            run.Undrawn(tick, buttons);
            run.Undrawn(tick + 1, buttons);
            HudTrackerCall added;
            added.kind = HudTrackerCallKind::AddShot;
            added.tick = tick;
            added.speed = speed;
            added.threshold = threshold;
            added.verdict = HudShotVerdict::Unknown;
            added.shots = 1;
            added.isTickRead = false;
            tick += 2;
            run.Frame(tick, speed, threshold, ground, shots, lastLimit, true, buttons, {added});
        } else {
            run.Frame(tick, speed, threshold, ground, shots, lastLimit, gap, buttons);
        }
        if (unit(random) < 0.4f) {
            run.Frame(tick, speed, threshold, unit(random) < 0.1f ? 0 : ground, 0, lastLimit, false, buttons);
        }
        lastLimit = {threshold > 0.f, threshold};
    }
}

}  // namespace

TEST_CASE("restore: a seek back gives the graph and shot row watching left, exactly") {
    for (unsigned seed = 1; seed <= 20; seed++) {
        CAPTURE(seed);
        LiveRun run;
        PlayStretch(run, 5000, 6100, seed);
        HudSpeedHistory atTarget = run.history;
        HudShotTracker trackerAtTarget = run.tracker;

        PlayStretch(run, 6101, 6600, seed + 100);
        run.pass++;
        HudRestoreRequest request;
        request.tick = 6101;
        request.player = run.player;
        request.pawnIndex = run.pawn;
        request.retention = &run.retention;
        HudSpeedHistory history;
        HudShotTracker tracker;
        HudRestoreResult result = HudRestoreGraph(request, &history, &tracker);
        CHECK(result.liveTicks == 1101);
        CHECK(result.fileTicks == 0);
        CHECK(result.firstTick == 5000);
        REQUIRE(result.hasLast);
        CHECK(result.last.tick == 6100);
        CHECK(history.NewestTick() == 6100);
        CheckSameHistory(history, atTarget, 6100 - kHudHistoryTicks, 6100);
        CheckSameTracker(tracker, trackerAtTarget);
    }
}

TEST_CASE("restore: nothing before the tick, another player or another pawn give an empty graph") {
    LiveRun run;
    PlayStretch(run, 100, 300, 3);
    HudSpeedHistory history;
    HudShotTracker tracker;
    HudRestoreRequest request;
    request.tick = 100;
    request.player = run.player;
    request.pawnIndex = run.pawn;
    request.retention = &run.retention;
    CHECK(HudRestoreGraph(request, &history, &tracker).liveTicks == 0);
    CHECK(history.IsEmpty());

    request.tick = 250;
    request.player = 8;
    CHECK(HudRestoreGraph(request, &history, &tracker).liveTicks == 0);
    CHECK(history.IsEmpty());

    request.player = run.player;
    request.pawnIndex = 105;
    CHECK(HudRestoreGraph(request, &history, &tracker).liveTicks == 0);
    CHECK(history.IsEmpty());
    CHECK(tracker.MarkerCount() == 0);

    request.pawnIndex = run.pawn;
    request.tick = 0;
    CHECK(HudRestoreGraph(request, &history, &tracker).liveTicks == 0);
}

TEST_CASE("restore: a seek forward fills the graph from the file, replayed like live frames") {
    std::vector<TestPlayer> players = {{76561198000000001ULL, 4, "a", {}}};
    std::mt19937 random(9);
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    for (int t = 0; t < 2000; t++) {
        float angle = unit(random) * 6.28f;
        float speed = unit(random) < 0.5f ? unit(random) * 70.f : 100.f + unit(random) * 115.f;
        HudFileRecord r = Moving(speed * std::cos(angle), speed * std::sin(angle));
        r.shots = unit(random) < 0.1f ? 1 : 0;
        r.isOnGround = unit(random) < 0.05f ? 0 : 1;
        r.buttons = (uint64_t)(unit(random) * 4096);
        if (t < 300) {
            r.pawnIndex = 90;
        }
        players[0].records.push_back(r);
    }
    std::string path = WriteTestFile("hud_test_restore.hudhist", TestFileBytes(1000, 2000, players));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));

    HudRestoreRequest request;
    request.tick = 2801;
    request.player = 76561198000000001ULL;
    request.pawnIndex = 104;
    request.file = &file;
    request.fileOffset = -1;
    HudSpeedHistory history;
    HudShotTracker tracker;
    HudRestoreResult result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.fileTicks == kHudRestoreTicks);
    CHECK(result.firstTick == 2801 - kHudRestoreTicks);
    REQUIRE(result.hasLast);

    HudSpeedHistory expected;
    HudShotTracker expectedTracker;
    std::vector<HudFileRecord> records;
    REQUIRE(file.Read(0, 2800 - kHudRestoreTicks, 2799, &records));
    HudShotLimit previous;
    HudRecoveryInput previousRecovery;
    for (size_t i = 0; i < records.size(); i++) {
        int demoTick = 2801 - kHudRestoreTicks + (int)i;
        HudTickRecord record = HudRecordFromFile(records[i], demoTick, request.player, i > 0 ? &previous : nullptr,
                                                 i > 0 ? &previousRecovery : nullptr);
        previous = record.limit;
        previousRecovery = record.recovery;
        const HudTrackerCall& u = record.calls[0];
        expected.Push(demoTick, record.sample.speed, record.sample.maxSpeed, record.sample.showsThreshold,
                      record.sample.buttons, record.sample.hasButtons, record.sample.isOnGround,
                      record.sample.accuracy);
        expectedTracker.Update(u.tick, u.speed, u.threshold, u.hasThreshold, u.isOnGround, u.shots, u.shotLimit,
                               u.isHit, u.recovery);
    }
    CheckSameHistory(history, expected, 2800 - kHudHistoryTicks, 2800);
    CheckSameTracker(tracker, expectedTracker);
    CHECK(tracker.MarkerCount() > 50);
    const HudHistorySample* newest = history.At(2800);
    REQUIRE(newest != nullptr);
    CHECK(newest->speed == HudFileSpeed(records.back()));

    request.tick = 1500;
    result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.firstTick == 1301);
    CHECK(result.fileTicks == 199);

    file.Close();
    players[0].records[1700 - 1000].isAlive = false;
    path = WriteTestFile("hud_test_restore.hudhist", TestFileBytes(1000, 2000, players));
    REQUIRE(file.Open(path.c_str(), &error));
    request.tick = 1801;
    result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.firstTick == 1702);
    request.player = 5;
    request.tick = 1801;
    CHECK(HudRestoreGraph(request, &history, &tracker).fileTicks == 0);
    file.Close();
    std::remove(path.c_str());
}

TEST_CASE(
    "restore and follow: on a dead tick the graph keeps the dead ticks and the life before them, as watching does; the "
    "follower doesn't start") {
    constexpr uint64_t steamId = 76561198000000003ULL;
    std::vector<TestPlayer> players = {{steamId, 3, "a", {}}};
    for (int t = 0; t < 400; t++) {
        HudFileRecord r = Moving(60.f, 0.f);
        r.isAlive = (t < 100 || t >= 150) && t < 300;
        r.itemDef = r.isAlive ? r.itemDef : 0;
        players[0].records.push_back(r);
    }
    std::string path = WriteTestFile("hud_test_restore_dead.hudhist", TestFileBytes(1000, 400, players));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));

    HudRestoreRequest request;
    request.tick = 1321;
    request.player = steamId;
    request.pawnIndex = 104;
    request.file = &file;
    HudSpeedHistory history;
    HudShotTracker tracker;
    HudRestoreResult result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.firstTick == 1150);
    CHECK(result.fileTicks == 171);
    REQUIRE(result.hasLast);
    CHECK(result.last.sample.speed == 0.f);
    CHECK_FALSE(result.last.sample.showsThreshold);
    REQUIRE(history.At(1299) != nullptr);
    CHECK(history.At(1299)->showsThreshold);
    CHECK(history.At(1299)->maxSpeed == 215.f);
    CHECK(history.At(1149) == nullptr);

    HudFileFollower follower;
    CHECK_FALSE(follower.Follow(file, 0, steamId, 1320));
    file.Close();
    std::remove(path.c_str());
}

TEST_CASE("restore and follow: a hit's aim punch time from the kick table, looked up as the live ticks are") {
    constexpr uint64_t steamId = 76561198000000002ULL;
    std::vector<TestPlayer> players = {{steamId, 3, "a", {}}};
    for (int t = 0; t < 600; t++) {
        HudFileRecord r = Moving(60.f, 0.f);
        r.isHit = t == 100 || t == 200 || t == 300 || t == 400;
        players[0].records.push_back(r);
    }
    auto kick = [](int tick, float pitch) {
        HudFileKick k;
        k.player = 0;
        k.tick = tick;
        k.angle[0] = pitch;
        return k;
    };
    std::vector<HudFileKick> kicks = {kick(1098, -0.537231445f), kick(1199, -3.5332916f), kick(1400, -0.537231445f)};
    std::string path = WriteTestFile("hud_test_hit_punch.hudhist", TestFileBytes(1000, 600, players, {}, {}, 9, kicks));
    HudHistoryFile file;
    std::string error;
    REQUIRE_MESSAGE(file.Open(path.c_str(), &error), error);
    int kickBefore = -1;
    CHECK(HudFileHitPunchMs(file, 0, 1100, true, &kickBefore) == 42);
    CHECK(kickBefore == 2);
    CHECK(HudFileHitPunchMs(file, 0, 1200, true, &kickBefore) == 131);
    CHECK(kickBefore == 1);
    CHECK(HudFileHitPunchMs(file, 0, 1300, true, &kickBefore) == 0);
    CHECK(kickBefore == 0);
    CHECK(HudFileHitPunchMs(file, 0, 1300, true) == 0);
    CHECK(HudFileHitPunchMs(file, 0, 1400, true) == 0);
    CHECK(HudFileHitPunchMs(file, 0, 1100, false) == -1);

    HudRestoreRequest request;
    request.tick = 1501;
    request.player = steamId;
    request.file = &file;
    request.fileOffset = -1;
    request.ticks = 500;
    HudSpeedHistory history;
    HudShotTracker tracker;
    REQUIRE(HudRestoreGraph(request, &history, &tracker).hasLast);
    // Tick, aim punch ms, ticks from the impact mark to the cut: the kick's tick + 1, else the tick before the cut.
    const int expected[][3] = {{1101, 42, 1}, {1201, 131, 0}, {1301, 0, 1}, {1401, 0, 1}, {1102, -1, 1}};
    for (const auto& pair : expected) {
        CAPTURE(pair[0]);
        REQUIRE(history.At(pair[0]) != nullptr);
        CHECK(history.At(pair[0])->hitPunchMs == pair[1]);
        CHECK(history.At(pair[0])->hitImpactBack == pair[2]);
    }
    HudFileFollower follower;
    REQUIRE(follower.Follow(file, -1, steamId, 1050));
    for (int tick = 1050; tick <= 1450; tick += 3) {
        REQUIRE(follower.Follow(file, -1, steamId, tick));
    }
    for (const auto& pair : expected) {
        CAPTURE(pair[0]);
        REQUIRE(follower.History().At(pair[0]) != nullptr);
        CHECK(follower.History().At(pair[0])->hitPunchMs == pair[1]);
        CHECK(follower.History().At(pair[0])->hitImpactBack == pair[2]);
    }
    file.Close();

    path = WriteTestFile("hud_test_hit_punch8.hudhist", TestFileBytes(1000, 600, players, {}, {}, 8));
    REQUIRE_MESSAGE(file.Open(path.c_str(), &error), error);
    CHECK(HudFileHitPunchMs(file, 0, 1100, true) == -1);
    REQUIRE(HudRestoreGraph(request, &history, &tracker).hasLast);
    REQUIRE(history.At(1101) != nullptr);
    CHECK(history.At(1101)->isHit);
    CHECK(history.At(1101)->hitPunchMs == -1);
    file.Close();
    std::remove(path.c_str());
}

TEST_CASE("restore: the file's ticks first, kept live ticks where it has none") {
    std::vector<TestPlayer> players = {{77, 1, "a", {}}};
    for (int t = 0; t < 3000; t++) {
        HudFileRecord r = Moving(50.f + (float)(t % 100), 0.f);
        r.isPresent = t < 2100 || t >= 2200;
        players[0].records.push_back(r);
    }
    std::string path = WriteTestFile("hud_test_mixed.hudhist", TestFileBytes(0, 3000, players));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));

    LiveRun run;
    run.player = 77;
    for (int tick = 2000; tick <= 2300; tick++) {
        float speed = 50.25f + (float)((tick - 1) % 100);
        run.Frame(tick, speed, 73.1f, 1, tick == 2150 || tick == 2250 ? 1 : 0, {true, 73.1f}, false, 0x8);
    }
    run.pass++;
    HudRestoreRequest request;
    request.tick = 2301;
    request.player = 77;
    request.pawnIndex = 104;
    request.retention = &run.retention;
    request.file = &file;
    request.fileOffset = -1;
    HudSpeedHistory history;
    HudShotTracker tracker;
    HudRestoreResult result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.liveTicks == 100);
    CHECK(result.fileTicks == kHudRestoreTicks - 100);
    CHECK(result.firstTick == 2301 - kHudRestoreTicks);
    REQUIRE(history.At(2150) != nullptr);
    REQUIRE(history.At(2250) != nullptr);
    CHECK(history.At(2150)->speed == run.retention.Find(2150, 77)->sample.speed);
    CHECK(history.At(2250)->speed == 50.f + (float)(2249 % 100));
    CHECK(history.At(2000)->speed == 50.f + (float)(1999 % 100));
    REQUIRE(tracker.MarkerCount() == 1);
    CHECK(tracker.Marker(0).tick == 2150);

    request.file = nullptr;
    result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.liveTicks == 301);
    CHECK(result.fileTicks == 0);
    CHECK(tracker.MarkerCount() == 2);

    HudRetention empty;
    request.retention = &empty;
    request.file = &file;
    result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.firstTick == 2201);
    file.Close();
    std::remove(path.c_str());
}

TEST_CASE("follower: tick by tick it holds what a restore at that tick holds, and stops at the end of the life") {
    const uint64_t steamId = 76561198000000001ULL;
    std::vector<TestPlayer> players = {{steamId, 4, "a", {}}};
    std::vector<TestShot> shots;
    std::mt19937 random(21);
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    const float nan = std::nanf("");
    for (int t = 0; t < 2000; t++) {
        float angle = unit(random) * 6.28f;
        float speed = unit(random) < 0.5f ? unit(random) * 70.f : 100.f + unit(random) * 115.f;
        HudFileRecord r = Moving(speed * std::cos(angle), speed * std::sin(angle), t % 400 < 200 ? 7 : 9);
        r.isOnGround = unit(random) < 0.05f ? 0 : 1;
        r.isScoped = r.itemDef == 9 && unit(random) < 0.5f ? 1 : 0;
        r.isCrouched = unit(random) < 0.2f ? 1 : 0;
        r.buttons = (uint64_t)(unit(random) * 4096);
        r.isHit = unit(random) < 0.01f;
        r.modifier = unit(random) < 0.1f ? -1.f : 0.2f + unit(random) * 0.8f;
        r.pawnIndex = t < 300 ? 90 : 104;
        r.isAlive = t < 1900;
        if (r.isAlive && unit(random) < 0.08f) {
            r.shots = 1;
            TestShot shot = {0, 1000 + t, r.itemDef, 0, {}};
            for (float& v : shot.values) {
                v = nan;
            }
            shot.values[0] = unit(random) * 0.05f;
            shot.values[1] = 0.0006f;
            shot.values[2] = 0.f;
            shot.values[5] = shot.values[0];
            shot.values[6] = shot.values[0] + 0.008f;
            shots.push_back(shot);
        }
        players[0].records.push_back(r);
    }
    std::string path = WriteTestFile("hud_test_follow.hudhist", TestFileBytes(1000, 2000, players, shots));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));

    auto check = [&](const HudFileFollower& follower, int tick, int ticks) {
        HudRestoreRequest request;
        request.tick = tick + 1;
        request.player = steamId;
        request.file = &file;
        request.fileOffset = -1;
        request.ticks = ticks;
        HudSpeedHistory history;
        HudShotTracker tracker;
        HudRestoreResult result = HudRestoreGraph(request, &history, &tracker);
        REQUIRE(result.hasLast);
        REQUIRE(follower.Tick() == tick);
        CheckSameHistory(follower.History(), history, tick - kHudHistoryTicks, tick);
        CheckSameTracker(follower.Tracker(), tracker);
        CheckSameSample(follower.Record().sample, result.last.sample);
        std::vector<HudFileRecord> state;
        REQUIRE(file.Read(0, tick - 1, tick - 1, &state));
        CHECK(follower.State().vx == state[0].vx);
        CHECK(follower.State().buttons == state[0].buttons);
        CHECK(follower.State().modifier == state[0].modifier);
    };

    HudFileFollower follower;
    REQUIRE(follower.Follow(file, -1, steamId, 1400));
    check(follower, 1400, kHudRestoreTicks);
    int tick = 1400;
    int calls = 0;
    while (tick < 2850) {
        tick += (int)(unit(random) * 6.f);
        REQUIRE(follower.Follow(file, -1, steamId, tick));
        if (++calls % 50 == 0) {
            check(follower, tick, 5000);
        }
    }
    CHECK(calls > 300);
    check(follower, tick, 5000);
    CHECK(follower.Tracker().MarkerCount() > 30);

    REQUIRE(follower.Follow(file, -1, steamId, 2905));
    CHECK(follower.Tick() == 2900);
    REQUIRE(follower.Follow(file, -1, steamId, 2910));
    CHECK(follower.Tick() == 2900);
    HudFileFollower other;
    CHECK_FALSE(other.Follow(file, -1, steamId, 2920));
    CHECK(other.Tick() == -1);

    REQUIRE(follower.Follow(file, -1, steamId, 2000));
    check(follower, 2000, kHudRestoreTicks);
    REQUIRE(follower.Follow(file, -1, steamId, 2100));
    check(follower, 2100, kHudRestoreTicks);
    REQUIRE(follower.Follow(file, -1, steamId, 2101));
    check(follower, 2101, kHudRestoreTicks + 1);
    CHECK_FALSE(follower.Follow(file, -1, 5, 2102));
    CHECK(follower.Tick() == -1);
    file.Close();
    std::remove(path.c_str());
}

TEST_CASE("follower: over a gap in the file the tick before's state, without its shot; a long gap ends the life") {
    const uint64_t steamId = 76561198000000002ULL;
    std::vector<TestPlayer> players = {{steamId, 4, "a", {}}};
    for (int t = 0; t < 600; t++) {
        HudFileRecord r = Moving(100.f + 0.1f * (float)t, 0.f);
        r.isPresent = !(t == 200 || t == 201 || (t >= 400 && t < 416));
        r.shots = t == 199 ? 1 : 0;
        players[0].records.push_back(r);
    }
    std::string path = WriteTestFile("hud_test_follow_gap.hudhist", TestFileBytes(1000, 600, players));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));
    auto speedAt = [](int demoTick) { return 100.f + 0.1f * (float)(demoTick - 1 - 1000); };

    HudFileFollower follower;
    REQUIRE(follower.Follow(file, -1, steamId, 1150));
    for (int tick = 1151; tick <= 1260; tick++) {
        REQUIRE(follower.Follow(file, -1, steamId, tick));
        CHECK(follower.Tick() == tick);
        bool isGap = tick == 1201 || tick == 1202;
        CHECK(follower.Record().sample.speed == doctest::Approx(speedAt(isGap ? 1200 : tick)).epsilon(1e-5));
        CHECK(follower.State().shots == (tick == 1200 ? 1 : 0));
    }
    for (int tick = 1261; tick <= 1420; tick++) {
        REQUIRE(follower.Follow(file, -1, steamId, tick));
    }
    CHECK(follower.Tick() == 1400 + kHudFollowMaxGap);
    REQUIRE(follower.Follow(file, -1, steamId, 1480));
    CHECK(follower.Tick() == 1480);
    HudFileFollower other;
    CHECK_FALSE(other.Follow(file, -1, steamId, 1202));
    file.Close();
    std::remove(path.c_str());
}

TEST_CASE("alignment: lines the file up by the shown tick, at any playback speed, and refuses another demo's file") {
    std::vector<TestPlayer> players = {{77, 1, "a", {}}, {88, 2, "b", {}}};
    std::mt19937 random(5);
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    for (int t = 0; t < 1000; t++) {
        for (TestPlayer& player : players) {
            float speed = 10.f + unit(random) * 200.f;
            player.records.push_back(Moving(speed * 0.6f, speed * 0.8f));
        }
    }
    std::string path = WriteTestFile("hud_test_align.hudhist", TestFileBytes(0, 1000, players));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));

    HudRetention retention;
    for (int tick = 200; tick < 300; tick++) {
        HudTickRecord& a = retention.Live(tick, 77, 104, 1);
        a.hasSample = true;
        a.sample.isDrawn = true;
        a.shownTick = tick + 5000;
        a.sample.speed = HudFileSpeed(players[0].records[(size_t)(a.shownTick - 5002)]);
        a.isNetworked = true;
        a.timeScale = 1.f;
    }
    for (int tick = 600; tick < 700; tick++) {
        HudTickRecord& b = retention.Live(tick, 88, 105, 2);
        b.hasSample = true;
        b.sample.isDrawn = true;
        b.shownTick = tick + 4999 - (tick < 615 ? 615 - tick : tick % 3 == 0 ? 1 + tick % 2 : 0);
        b.sample.speed = HudFileSpeed(players[1].records[(size_t)(b.shownTick - 5002)]);
        b.isNetworked = true;
        b.timeScale = 4.f;
    }
    HudAlignment alignment = HudAlignHistoryFile(retention, file);
    CHECK(alignment.isLinedUp);
    CHECK(alignment.shownOffset == -5002);
    CHECK(alignment.compared == 200);
    CHECK(alignment.matched == 200);
    CHECK(alignment.exact == 200);
    int lead = 0;
    REQUIRE(HudShownLead(retention, 1.f, &lead));
    CHECK(lead == 5000);
    CHECK(lead + alignment.shownOffset == -2);
    REQUIRE(HudShownLead(retention, 4.f, &lead));
    CHECK(lead == 4999);
    CHECK(lead + alignment.shownOffset == -3);
    CHECK_FALSE(HudShownLead(retention, 0.5f, &lead));

    HudRetention few;
    for (int tick = 200; tick < 400; tick++) {
        HudTickRecord& a = few.Live(tick, 77, 104, 1);
        a.hasSample = true;
        a.sample.isDrawn = true;
        a.shownTick = tick % 4 == 1 ? -1 : tick + 5000;
        a.sample.speed = tick % 2 == 0 ? 1.f : HudFileSpeed(players[0].records[(size_t)(tick - 2)]);
        a.isNetworked = true;
        a.timeScale = tick < 300 ? 0.f : 1.f;
    }
    HudAlignment some = HudAlignHistoryFile(few, file);
    CHECK(some.compared == 25);
    CHECK_FALSE(some.isLinedUp);

    std::vector<TestPlayer> other = players;
    for (TestPlayer& player : other) {
        for (HudFileRecord& r : player.records) {
            r.vx += 3.f;
        }
    }
    std::string otherPath = WriteTestFile("hud_test_align_other.hudhist", TestFileBytes(0, 1000, other));
    HudHistoryFile otherFile;
    REQUIRE(otherFile.Open(otherPath.c_str(), &error));
    HudAlignment wrong = HudAlignHistoryFile(retention, otherFile);
    CHECK_FALSE(wrong.isLinedUp);
    CHECK(wrong.matched < 10);
    file.Close();
    otherFile.Close();
    std::remove(path.c_str());
    std::remove(otherPath.c_str());
}
TEST_CASE("alignment: the shown lead is counted anew after every write to the retained ticks") {
    HudRetention retention;
    auto retain = [&](int from, int to, int lead) {
        for (int tick = from; tick < to; tick++) {
            HudTickRecord& record = retention.Live(tick, 77, 104, 1);
            record.hasSample = true;
            record.sample.isDrawn = true;
            record.shownTick = tick + lead;
            record.timeScale = 1.f;
        }
    };
    retain(200, 300, 4);
    int lead = 0;
    REQUIRE(HudShownLead(retention, 1.f, &lead));
    CHECK(lead == 4);
    CHECK_FALSE(HudShownLead(retention, 4.f, &lead));
    REQUIRE(HudShownLead(retention, 1.f, &lead));
    CHECK(lead == 4);
    retain(300, 302, 6);
    REQUIRE(HudShownLead(retention, 1.f, &lead));
    CHECK(lead == 4);
    retain(302, 303, 6);
    REQUIRE(HudShownLead(retention, 1.f, &lead));
    CHECK(lead == 6);
    retention.Clear();
    CHECK_FALSE(HudShownLead(retention, 1.f, &lead));
}
TEST_CASE("burst index: the whole file, read in chunks, gives each player's bursts on their ticks") {
    const int firstTick = 500;
    const int tickCount = 20000;
    std::vector<TestPlayer> players = {{76561197960690195ULL, 10, "b1t", {}}, {0, 3, "BOT Kurt", {}}};
    for (int t = 0; t < tickCount; t++) {
        players[0].records.push_back(Moving(t < 8190 ? 200.f : t < 8193 ? 100.f : 0.f, 0.f));
        players[1].records.push_back(Moving(0.f, 0.f));
    }
    players[0].records[8191].shots = 1;
    players[1].records[19990].shots = 2;
    std::string path = WriteTestFile("hud-test-index.hudhist", TestFileBytes(firstTick, tickCount, players));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));

    std::vector<HudIndexedBurst> bursts;
    REQUIRE(HudIndexBursts(file, 0, &bursts));
    REQUIRE(bursts.size() == 1);
    CHECK(bursts[0].tick == firstTick + 8191);
    CHECK(bursts[0].verdict == HudShotVerdict::Moving);
    CHECK(bursts[0].ticksUntilAccurate == 2);
    REQUIRE(HudIndexBursts(file, 1, &bursts));
    REQUIRE(bursts.size() == 1);
    CHECK(bursts[0].tick == firstTick + 19990);
    CHECK(bursts[0].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[0].burstShots == 2);
    CHECK(bursts[0].ticksAccurateBefore == -1);
    CHECK_FALSE(HudIndexBursts(file, 2, &bursts));
    file.Close();
    std::remove(path.c_str());
}
