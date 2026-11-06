// The tests write their history files with the C library, as the plugin reads them.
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

#include "hud_history_file.h"
#include "hud_history_store.h"
#include "hud_panel_model.h"
#include "hud_shot_index.h"
#include "hud_shots.h"
#include "hud_weapon.h"

namespace {

// A history file in the layout tools/history/format.go writes, for the reader to read back.
struct TestPlayer {
    uint64_t steamId;
    uint32_t controllerIndex;
    std::string name;
    std::vector<HudFileRecord> records;  // one per tick from firstTick
};

void Put16(std::vector<uint8_t>& out, size_t at, uint16_t v) {
    out[at] = (uint8_t)v;
    out[at + 1] = (uint8_t)(v >> 8);
}

void Put32(std::vector<uint8_t>& out, size_t at, uint32_t v) {
    for (int i = 0; i < 4; i++) {
        out[at + i] = (uint8_t)(v >> (8 * i));
    }
}

void Put64(std::vector<uint8_t>& out, size_t at, uint64_t v) {
    Put32(out, at, (uint32_t)v);
    Put32(out, at + 4, (uint32_t)(v >> 32));
}

void PutF(std::vector<uint8_t>& out, size_t at, float v) {
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    Put32(out, at, bits);
}

uint8_t Tri(int value) { return value < 0 ? 0 : value > 0 ? 2 : 1; }

std::string TempPath(const char* name) {
    const char* dir = getenv("TEMP");
    if (dir == nullptr) {
        dir = getenv("TMPDIR");
    }
    return std::string(dir != nullptr ? dir : ".") + "/" + name;
}

// A kill for the kill table (version 6), as tools/history/format.go writes it.
void PutKill(std::vector<uint8_t>& out, size_t at, const HudFileKill& kill) {
    Put32(out, at, (uint32_t)kill.tick);
    Put32(out, at + 4, kill.killer < 0 ? 0xFFFFFFFFu : (uint32_t)kill.killer);
    Put32(out, at + 8, (uint32_t)kill.victim);
    Put32(out, at + 12, kill.assister < 0 ? 0xFFFFFFFFu : (uint32_t)kill.assister);
    Put16(out, at + 16, kill.itemDef);
    Put16(out, at + 18, kill.flags);
    Put16(out, at + 20, (uint16_t)kill.round);
    float nan = std::nanf("");
    PutF(out, at + 24, kill.roundSeconds < 0.f ? nan : kill.roundSeconds);
    PutF(out, at + 28, kill.roundTimeSeconds < 0.f ? nan : kill.roundTimeSeconds);
    PutF(out, at + 32, kill.distance < 0.f ? nan : kill.distance);
    memcpy(out.data() + at + 36, kill.weapon.data(), std::min<size_t>(kill.weapon.size(), 27));
}

std::vector<uint8_t> FileBytes(int firstTick, int tickCount, const std::vector<TestPlayer>& players,
                               uint32_t version = kHudHistoryFileVersion, const std::vector<HudFileKill>& kills = {}) {
    // Version 6 has 8 more header bytes: the kill table's count and entry size. Its kills follow the records (no shot
    // table here).
    size_t headerSize = version >= 6 ? 104 : 96;
    size_t recordsEnd = headerSize + players.size() * 64 + players.size() * (size_t)tickCount * 24;
    std::vector<uint8_t> out(recordsEnd + (version >= 6 ? kills.size() * 64 : 0));
    memcpy(out.data(), "HUDHIST\0", 8);
    Put32(out, 8, version);
    Put32(out, 12, (uint32_t)headerSize);
    if (version >= 6) {
        Put32(out, 96, (uint32_t)kills.size());
        Put32(out, 100, 64);
        for (size_t i = 0; i < kills.size(); i++) {
            PutKill(out, recordsEnd + i * 64, kills[i]);
        }
    }
    Put32(out, 16, 64);
    Put32(out, 20, 24);
    Put32(out, 24, (uint32_t)players.size());
    Put32(out, 28, (uint32_t)firstTick);
    Put32(out, 32, (uint32_t)tickCount);
    PutF(out, 36, 1.f / 64.f);
    Put64(out, 40, 123456789);
    Put32(out, 48, kHudHistoryShotsFromGameEvents);
    memcpy(out.data() + 56, "de_ancient", 10);
    for (size_t p = 0; p < players.size(); p++) {
        size_t at = headerSize + p * 64;
        Put64(out, at, players[p].steamId);
        Put32(out, at + 8, players[p].controllerIndex);
        memcpy(out.data() + at + 16, players[p].name.data(), players[p].name.size());
    }
    size_t records = headerSize + players.size() * 64;
    for (size_t p = 0; p < players.size(); p++) {
        for (int t = 0; t < tickCount; t++) {
            const HudFileRecord& r = players[p].records[(size_t)t];
            size_t at = records + (p * (size_t)tickCount + (size_t)t) * 24;
            PutF(out, at, r.vx);
            PutF(out, at + 4, r.vy);
            Put64(out, at + 8, r.buttons);
            Put16(out, at + 16, r.itemDef);
            Put16(out, at + 18, r.pawnIndex);
            out[at + 20] = (uint8_t)((r.isPresent ? 1 : 0) | (r.isAlive ? 2 : 0) | (r.hasVelocity ? 4 : 0) |
                                     (r.hasButtons ? 8 : 0) | (r.hasModifier ? 16 : 0) | (r.isHit ? 32 : 0) |
                                     (r.isInMatch ? 64 : 0));
            out[at + 21] =
                (uint8_t)(Tri(r.isOnGround) | Tri(r.isScoped) << 2 | Tri(r.weaponMode) << 4 | Tri(r.isCrouched) << 6);
            out[at + 22] = (uint8_t)r.shots;
        }
    }
    return out;
}

std::string WriteFile(const char* name, const std::vector<uint8_t>& bytes) {
    std::string path = TempPath(name);
    std::FILE* file = std::fopen(path.c_str(), "wb");
    REQUIRE(file != nullptr);
    REQUIRE(std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size());
    std::fclose(file);
    return path;
}

HudFileRecord Moving(float vx, float vy, uint16_t itemDef = 7, uint16_t pawn = 104) {
    HudFileRecord r;
    r.isPresent = true;
    r.isAlive = true;
    r.hasVelocity = true;
    r.hasButtons = true;
    r.vx = vx;
    r.vy = vy;
    r.buttons = 0x8;  // W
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
    CHECK(a.hasZone == b.hasZone);
    CHECK(a.hasButtons == b.hasButtons);
    CHECK(a.isOnGround == b.isOnGround);
    CHECK(a.buttons == b.buttons);
    CHECK(a.accuracy == b.accuracy);
    CHECK(a.isDrawn == b.isDrawn);
    CHECK(a.isHit == b.isHit);
}

void CheckSameTracker(const HudShotTracker& a, const HudShotTracker& b) {
    REQUIRE(a.MarkerCount() == b.MarkerCount());
    for (int i = 0; i < a.MarkerCount(); i++) {
        CHECK(a.Marker(i).tick == b.Marker(i).tick);
        CHECK(a.Marker(i).speed == b.Marker(i).speed);
        CHECK(a.Marker(i).verdict == b.Marker(i).verdict);
    }
    const HudShotSummary& x = a.Summary();
    const HudShotSummary& y = b.Summary();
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
    std::string path = WriteFile("hud_test_history.hudhist", FileBytes(1000, 50, players));

    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK(file.FirstTick() == 1000);
    CHECK(file.LastTick() == 1049);
    CHECK(file.PlayerCount() == 2);
    CHECK(file.MapName() == "de_ancient");
    CHECK(file.DemoSize() == 123456789);
    CHECK(file.TickInterval() == 1.f / 64.f);
    CHECK(file.PlayerName(0) == "b1t");
    CHECK(file.FindPlayer(76561197960690195ULL, 99) == 0);
    CHECK(file.FindPlayer(0, 3) == 1);
    CHECK(file.FindPlayer(0, 10) == -1);  // a bot's controller only matches bots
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

    // Clipped to the file: ticks outside it aren't present.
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

TEST_CASE("history file: refuses what isn't a whole file of this version") {
    std::vector<TestPlayer> players = {{1, 2, "a", std::vector<HudFileRecord>(10)}};
    std::vector<uint8_t> good = FileBytes(0, 10, players);
    std::string error;
    HudHistoryFile file;

    std::vector<uint8_t> cut(good.begin(), good.end() - 1);
    std::string path = WriteFile("hud_test_cut.hudhist", cut);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "cut short in its records");

    std::vector<uint8_t> magic = good;
    magic[0] = 'X';
    path = WriteFile("hud_test_magic.hudhist", magic);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "not a history file");

    std::vector<uint8_t> version = good;
    version[8] = (uint8_t)(kHudHistoryFileVersion + 1);
    path = WriteFile("hud_test_version.hudhist", version);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "another version of the history file");

    // Version 1, from before the hit flags: still read, without hits.
    std::vector<uint8_t> old = FileBytes(0, 10, players, 1);
    path = WriteFile("hud_test_version1.hudhist", old);
    CHECK(file.Open(path.c_str(), &error));
    file.Close();
    std::remove(path.c_str());

    CHECK_FALSE(file.Open(TempPath("hud_test_none.hudhist").c_str(), &error));
    CHECK(error == "can't be opened");
    CHECK_FALSE(file.IsOpen());
    for (const char* name : {"hud_test_cut.hudhist", "hud_test_magic.hudhist", "hud_test_version.hudhist"}) {
        std::remove(TempPath(name).c_str());
    }
}

TEST_CASE("history file: version 6's kill table, read back as format.go writes it") {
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

    std::string path = WriteFile("hud_test_kills.hudhist", FileBytes(100, 10, players, 6, {world, headshot}));
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK(file.Version() == 6);
    CHECK(file.HasKillTable());
    CHECK_FALSE(file.HasShotTable());
    // Kept in tick order whatever the file's.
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
    // NaN, unknown, reads as -1.
    CHECK(file.Kills()[1].killer == -1);
    CHECK(file.Kills()[1].roundSeconds == -1.f);
    CHECK(file.Kills()[1].distance == -1.f);
    CHECK(file.Kills()[1].weapon == "World");
    // The records still read from the bigger header.
    std::vector<HudFileRecord> records;
    CHECK(file.Read(1, 100, 109, &records));
    file.Close();

    // Version 5 has none.
    path = WriteFile("hud_test_kills5.hudhist", FileBytes(100, 10, players, 5));
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK_FALSE(file.HasKillTable());
    CHECK(file.Kills().empty());
    file.Close();

    std::vector<uint8_t> cut = FileBytes(100, 10, players, 6, {headshot});
    cut.resize(cut.size() - 1);
    path = WriteFile("hud_test_kills_cut.hudhist", cut);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "cut short in its kill table");

    HudFileKill stranger = headshot;
    stranger.victim = 2;
    path = WriteFile("hud_test_kills_range.hudhist", FileBytes(100, 10, players, 6, {stranger}));
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "kill table out of range");
    for (const char* name : {"hud_test_kills.hudhist", "hud_test_kills5.hudhist", "hud_test_kills_cut.hudhist",
                             "hud_test_kills_range.hudhist"}) {
        std::remove(TempPath(name).c_str());
    }
}

TEST_CASE("history record: the HUD's own speed, limit and colours") {
    HudShotLimit previous = {true, 50.f};
    HudFileRecord ak = Moving(60.f, 80.f);  // 100 u/s with an AK-47
    ak.shots = 1;
    HudTickRecord record = HudRecordFromFile(ak, 500, 42, &previous);
    CHECK(record.tick == 500);
    CHECK(record.player == 42);
    CHECK(record.isFromFile);
    REQUIRE(record.hasSample);
    CHECK(record.sample.speed == 100.f);
    CHECK(record.sample.fraction == HudBarFraction(100.f, 215.f));
    CHECK(record.sample.hasZone);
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

    // An AWP scoped in: the scoped max speed. The speed tracker's float maths, bit for bit.
    HudFileRecord awp = Moving(3.3f, 4.4f, 9);
    awp.isScoped = 1;
    record = HudRecordFromFile(awp, 1, 42, nullptr);
    CHECK(record.limit.threshold == GetHudAccuracyThreshold(100.f));
    CHECK(record.sample.speed == std::sqrt(3.3f * 3.3f + 4.4f * 4.4f));
    CHECK(record.sample.accuracy == HudSpeedAccuracy::Accurate);
    CHECK(record.calls[0].shotLimit.threshold == record.limit.threshold);

    // A knife: no limit. Dead: speed 0. No keys yet: none shown.
    HudFileRecord knife = Moving(200.f, 0.f, 507);
    knife.isAlive = false;
    knife.hasButtons = false;
    record = HudRecordFromFile(knife, 1, 42, nullptr);
    CHECK_FALSE(record.sample.hasZone);
    CHECK(record.sample.speed == 0.f);
    CHECK(record.sample.buttons == 0);
    CHECK_FALSE(record.sample.hasButtons);
    CHECK(record.sample.fraction == 0.f);

    // An unknown weapon: no limit at all.
    record = HudRecordFromFile(Moving(10.f, 0.f, 9999), 1, 42, nullptr);
    CHECK_FALSE(record.limit.hasThreshold);
    CHECK(record.limit.threshold == 0.f);
}

TEST_CASE("history record: calls that change nothing aren't kept") {
    HudTickRecord record;
    HudTrackerCall update;
    update.tick = 10;
    update.shots = 0;
    HudRecordCall(&record, update);
    HudRecordCall(&record, update);  // same tick, no shots: nothing
    CHECK(record.callCount == 1);
    update.shots = 2;
    HudRecordCall(&record, update);  // shots count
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

// A live run the way PublishPanel makes it: frames with their tick (repeats, skipped ticks), the graph's samples and
// the shot tracker's calls, each kept in the retention as hud_state.cpp keeps them.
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
        history.Push(tick, speed, HudBarFraction(speed, 215.f), threshold > 0.f, buttons, true, ground, accuracy);
        HudTickRecord& record = retention.Live(tick, player, pawn, pass);
        record.hasSample = true;
        record.sample = *history.At(tick);
        record.isNetworked = true;
        record.timeScale = 1.f;
        record.limit = {threshold > 0.f, threshold};
        if (gap) {
            tracker.MarkGap();
            HudTrackerCall call;
            call.kind = HudTrackerCallKind::Gap;
            HudRecordCall(&record, call);
        }
        tracker.Update(tick, speed, threshold, threshold > 0.f, ground, shots, limit);
        HudTrackerCall update;
        update.tick = tick;
        update.speed = speed;
        update.threshold = threshold;
        update.hasThreshold = threshold > 0.f;
        update.isOnGround = (int8_t)ground;
        update.shots = shots;
        update.shotLimit = limit;
        HudRecordCall(&record, update);
        for (const HudTrackerCall& call : added) {
            tracker.AddShot(call.tick, call.speed, call.threshold, call.verdict, call.shots, call.isTickRead);
            HudRecordCall(&record, call);
        }
    }

    void Undrawn(int tick, uint64_t buttons) {
        history.PushUndrawn(tick, buttons, true);
        HudTickRecord& record = retention.Live(tick, player, pawn, pass);
        record.hasSample = true;
        record.sample = *history.At(tick);
    }
};

// Plays a stretch from `from` with counter-strafes, bursts, jumps, repeated frames and skipped ticks.
void PlayStretch(LiveRun& run, int from, int to, unsigned seed) {
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    float speed = 0.f;
    HudShotLimit lastLimit = {true, 73.1f};
    for (int tick = from; tick <= to; tick++) {
        // Speed up or brake, as strafing does.
        speed += unit(random) < 0.5f ? 21.f : -30.f;
        speed = speed < 0.f ? 0.f : speed > 215.f ? 215.f : speed;
        float threshold = unit(random) < 0.05f ? 0.f : 73.1f;  // now and then a knife
        int ground = unit(random) < 0.08f ? 0 : unit(random) < 0.01f ? -1 : 1;
        int shots = unit(random) < 0.12f ? 1 + (int)(unit(random) * 2) : 0;
        bool gap = unit(random) < 0.02f;
        uint64_t buttons = (uint64_t)(unit(random) * 2048);
        if (unit(random) < 0.03f && tick + 2 <= to) {
            // Two ticks without a frame (fast playback), their keys filled in, a shot placed on the first.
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
        // A second frame on the same tick, as at high frame rates: no shots (they're held), maybe another ground.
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
        // What was on screen at 6100, before the seek.
        HudSpeedHistory atTarget = run.history;
        HudShotTracker trackerAtTarget = run.tracker;

        // Keep watching to 6600, then seek back to 6101: the graph must be the one shown at 6100.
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
        CHECK(result.liveTicks == 1101);  // every tick since 5000: within kHudReplayTicks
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
    request.pawnIndex = 105;  // respawned with another pawn
    CHECK(HudRestoreGraph(request, &history, &tracker).liveTicks == 0);
    CHECK(history.IsEmpty());
    CHECK(tracker.MarkerCount() == 0);

    request.pawnIndex = run.pawn;
    request.tick = 0;
    CHECK(HudRestoreGraph(request, &history, &tracker).liveTicks == 0);
}

TEST_CASE("restore: a seek forward fills the graph from the file, replayed like live frames") {
    // The file has the player from tick 1000 (its numbering), the demo's ticks one later: file = demo - 1.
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
            r.pawnIndex = 90;  // a pawn before this one
        }
        players[0].records.push_back(r);
    }
    std::string path = WriteFile("hud_test_restore.hudhist", FileBytes(1000, 2000, players));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));

    HudRestoreRequest request;
    request.tick = 2801;  // demo tick
    request.player = 76561198000000001ULL;
    request.steamId = 76561198000000001ULL;
    request.controllerIndex = 4;
    request.pawnIndex = 104;
    request.file = &file;
    request.fileOffset = -1;
    HudSpeedHistory history;
    HudShotTracker tracker;
    HudRestoreResult result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.fileTicks == kHudReplayTicks);
    CHECK(result.firstTick == 2801 - kHudReplayTicks);
    REQUIRE(result.hasLast);

    // The same ticks fed as live frames would be, each shot judged by the tick before's limit.
    HudSpeedHistory expected;
    HudShotTracker expectedTracker;
    std::vector<HudFileRecord> records;
    REQUIRE(file.Read(0, 2800 - kHudReplayTicks, 2799, &records));
    HudShotLimit previous;
    HudRecoveryInput previousGun;
    for (size_t i = 0; i < records.size(); i++) {
        int demoTick = 2801 - kHudReplayTicks + (int)i;
        HudTickRecord record = HudRecordFromFile(records[i], demoTick, request.player, i > 0 ? &previous : nullptr,
                                                 i > 0 ? &previousGun : nullptr);
        previous = record.limit;
        previousGun = record.gun;
        const HudTrackerCall& u = record.calls[0];
        expected.Push(demoTick, record.sample.speed, record.sample.fraction, record.sample.hasZone,
                      record.sample.buttons, record.sample.hasButtons, record.sample.isOnGround,
                      record.sample.accuracy);
        expectedTracker.Update(u.tick, u.speed, u.threshold, u.hasThreshold, u.isOnGround, u.shots, u.shotLimit,
                               u.isHit, u.recovery);
    }
    CheckSameHistory(history, expected, 2800 - kHudHistoryTicks, 2800);
    CheckSameTracker(tracker, expectedTracker);
    CHECK(tracker.MarkerCount() > 50);
    // Demo tick 2800 is file tick 2799.
    const HudHistorySample* newest = history.At(2800);
    REQUIRE(newest != nullptr);
    CHECK(newest->speed == HudFileSpeed(records.back()));

    // Back to where the file's pawn changes: the graph starts after it.
    request.tick = 1500;
    result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.firstTick == 1301);  // file tick 1300, the first of the second pawn
    CHECK(result.fileTicks == 199);

    // Dead, or not in the file: the graph stops there.
    file.Close();
    players[0].records[1700 - 1000].isAlive = false;
    path = WriteFile("hud_test_restore.hudhist", FileBytes(1000, 2000, players));
    REQUIRE(file.Open(path.c_str(), &error));
    request.tick = 1801;
    result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.firstTick == 1702);
    request.steamId = 5;
    request.tick = 1801;
    CHECK(HudRestoreGraph(request, &history, &tracker).fileTicks == 0);
    file.Close();
    std::remove(path.c_str());
}

TEST_CASE("restore: the file's ticks first, kept live ticks where it has none") {
    // File ticks 2100..2199 don't have the player (a gap the parser left); the rest do.
    std::vector<TestPlayer> players = {{77, 1, "a", {}}};
    for (int t = 0; t < 3000; t++) {
        HudFileRecord r = Moving(50.f + (float)(t % 100), 0.f);
        r.isPresent = t < 2100 || t >= 2200;
        players[0].records.push_back(r);
    }
    std::string path = WriteFile("hud_test_mixed.hudhist", FileBytes(0, 3000, players));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));

    // Watched from 2000 to 2300, a quarter u/s off the file (as right after a seek, when the game shows a tick late),
    // with a shot in the file's gap and one outside it.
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
    request.steamId = 77;
    request.controllerIndex = 1;
    request.pawnIndex = 104;
    request.retention = &run.retention;
    request.file = &file;
    request.fileOffset = -1;
    HudSpeedHistory history;
    HudShotTracker tracker;
    HudRestoreResult result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.liveTicks == 100);  // demo ticks 2101..2200, file ticks 2100..2199
    CHECK(result.fileTicks == kHudReplayTicks - 100);
    CHECK(result.firstTick == 2301 - kHudReplayTicks);
    REQUIRE(history.At(2150) != nullptr);
    REQUIRE(history.At(2250) != nullptr);
    CHECK(history.At(2150)->speed == run.retention.Find(2150, 77)->sample.speed);
    CHECK(history.At(2250)->speed == 50.f + (float)(2249 % 100));
    CHECK(history.At(2000)->speed == 50.f + (float)(1999 % 100));
    REQUIRE(tracker.MarkerCount() == 1);  // the live shot in the gap; the file has none at 2250
    CHECK(tracker.Marker(0).tick == 2150);

    // Without the file, everything kept from watching.
    request.file = nullptr;
    result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.liveTicks == 301);
    CHECK(result.fileTicks == 0);
    CHECK(tracker.MarkerCount() == 2);

    // The file's gap with nothing kept there: the graph starts after it.
    HudRetention empty;
    request.retention = &empty;
    request.file = &file;
    result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.firstTick == 2201);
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
    std::string path = WriteFile("hud_test_align.hudhist", FileBytes(0, 1000, players));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));

    // The file's tick is the shown tick less 5002. Player 77 watched at 1x, where the shown tick runs 5000 ahead of the
    // demo's (file = demo - 2); 88 at 4x, where it runs 4999 ahead but a third of the frames show a state a tick or two
    // behind, and the first after the seek up to 15: lined up by the demo tick, those would miss.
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

    // Fast-forwarding, standing still and an unknown shown tick don't count.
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
    CHECK_FALSE(some.isLinedUp);  // under kHudAlignMinTicks

    // Another demo's file: nothing matches at any offset.
    std::vector<TestPlayer> other = players;
    for (TestPlayer& player : other) {
        for (HudFileRecord& r : player.records) {
            r.vx += 3.f;
        }
    }
    std::string otherPath = WriteFile("hud_test_align_other.hudhist", FileBytes(0, 1000, other));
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
TEST_CASE("burst index: the whole file, read in chunks, gives each player's bursts on their ticks") {
    // Two players over 20,000 ticks (the reader goes 8,192 at a time): a moving shot for one right across a chunk's
    // edge, an accurate one for the other near the end.
    const int firstTick = 500;
    const int tickCount = 20000;
    std::vector<TestPlayer> players = {{76561197960690195ULL, 10, "b1t", {}}, {0, 3, "BOT Kurt", {}}};
    for (int t = 0; t < tickCount; t++) {
        players[0].records.push_back(Moving(t < 8190 ? 200.f : t < 8193 ? 100.f : 0.f, 0.f));
        players[1].records.push_back(Moving(0.f, 0.f));
    }
    players[0].records[8191].shots = 1;  // file tick 8691, at 100 u/s: moving, under the limit 2 ticks later
    players[1].records[19990].shots = 2;
    std::string path = WriteFile("hud-test-index.hudhist", FileBytes(firstTick, tickCount, players));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));

    std::vector<HudIndexedBurst> bursts;
    REQUIRE(HudIndexBursts(file, 0, &bursts));
    REQUIRE(bursts.size() == 1);
    CHECK(bursts[0].fileTick == firstTick + 8191);
    CHECK(bursts[0].verdict == HudShotVerdict::Moving);
    CHECK(bursts[0].ticksUntilAccurate == 2);
    REQUIRE(HudIndexBursts(file, 1, &bursts));
    REQUIRE(bursts.size() == 1);
    CHECK(bursts[0].fileTick == firstTick + 19990);
    CHECK(bursts[0].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[0].shots == 2);
    CHECK(bursts[0].ticksAccurateBefore == -1);  // still since the first tick: before the stretch began
    CHECK_FALSE(HudIndexBursts(file, 2, &bursts));
    file.Close();
    std::remove(path.c_str());
}
