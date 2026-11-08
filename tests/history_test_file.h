#pragma once

// History files for the tests, in the layout tools/history/format.go writes. tests/fixtures/history.hudhist is one
// format.go wrote: test_history.cpp reads it to check the reader against the writer.

#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "hud_history_file.h"

struct TestPlayer {
    uint64_t steamId;
    uint32_t controllerIndex;
    std::string name;
    std::vector<HudFileRecord> records;  // one per tick from firstTick
};

struct TestShot {
    uint32_t player;
    int32_t tick;
    uint16_t itemDef;
    uint16_t flags;
    float values[17];  // inaccuracy, spread, recoil, move, air, before, after, punch before x3, since, after x3, since,
                       // aim pitch, aim yaw (offsets 12 to 76)
};

inline void TestPut(std::vector<uint8_t>& out, size_t at, const void* value, size_t size) {
    memcpy(out.data() + at, value, size);
}

inline uint8_t TestTri(int value) { return value < 0 ? 0 : value > 0 ? 2 : 1; }

// Version 6 has the kill table after the shots, and an 8 bytes longer header; version 8 the records' modifier;
// version 9 the kick table after the kills, and 8 more header bytes. With shots the file has the shot table
// (kHudHistoryShotTable, version 5 on); without, its shots are the records' counts.
inline std::vector<uint8_t> TestFileBytes(int firstTick, int tickCount, const std::vector<TestPlayer>& players,
                                          const std::vector<TestShot>& shots = {},
                                          const std::vector<HudFileKill>& kills = {},
                                          uint32_t version = kHudHistoryFileVersion,
                                          const std::vector<HudFileKick>& kicks = {}) {
    uint32_t headerSize = version >= 9 ? 112 : version >= 6 ? 104 : 96;
    size_t records = headerSize + players.size() * 64;
    const size_t recordSize = (size_t)HudHistoryRecordSize(version);
    size_t shotTable = records + players.size() * (size_t)tickCount * recordSize;
    size_t killTable = shotTable + shots.size() * kHudHistoryShotEntrySize;
    size_t kickTable = killTable + (version >= 6 ? kills.size() * kHudHistoryKillEntrySize : 0);
    std::vector<uint8_t> out(kickTable + (version >= 9 ? kicks.size() * kHudHistoryKickEntrySize : 0));
    auto u32 = [&](size_t at, uint32_t value) { TestPut(out, at, &value, 4); };
    auto f32 = [&](size_t at, float value) { TestPut(out, at, &value, 4); };
    memcpy(out.data(), "HUDHIST\0", 8);
    u32(8, version);
    u32(12, headerSize);
    u32(16, 64);
    u32(20, (uint32_t)recordSize);
    u32(24, (uint32_t)players.size());
    u32(28, (uint32_t)firstTick);
    u32(32, (uint32_t)tickCount);
    f32(36, 1.f / 64.f);
    u32(48, shots.empty() ? kHudHistoryShotsFromGameEvents : kHudHistoryShotTable);
    memcpy(out.data() + 56, "de_ancient", 10);
    u32(88, (uint32_t)shots.size());
    u32(92, kHudHistoryShotEntrySize);
    if (version >= 6) {
        u32(96, (uint32_t)kills.size());
        u32(100, kHudHistoryKillEntrySize);
    }
    if (version >= 9) {
        u32(104, (uint32_t)kicks.size());
        u32(108, kHudHistoryKickEntrySize);
    }
    for (size_t p = 0; p < players.size(); p++) {
        size_t at = headerSize + p * 64;
        TestPut(out, at, &players[p].steamId, 8);
        u32(at + 8, players[p].controllerIndex);
        memcpy(out.data() + at + 16, players[p].name.data(), players[p].name.size());
        for (int t = 0; t < tickCount; t++) {
            const HudFileRecord& r = players[p].records[(size_t)t];
            size_t record = records + (p * (size_t)tickCount + (size_t)t) * recordSize;
            f32(record, r.vx);
            f32(record + 4, r.vy);
            TestPut(out, record + 8, &r.buttons, 8);
            TestPut(out, record + 16, &r.itemDef, 2);
            TestPut(out, record + 18, &r.pawnIndex, 2);
            out[record + 20] = (uint8_t)((r.isPresent ? 1 : 0) | (r.isAlive ? 2 : 0) | (r.hasVelocity ? 4 : 0) |
                                         (r.hasButtons ? 8 : 0) | (r.hasModifier ? 16 : 0) | (r.isHit ? 32 : 0) |
                                         (r.isInMatch ? 64 : 0) | (version >= 8 && r.modifier >= 0.f ? 128 : 0));
            out[record + 21] = (uint8_t)(TestTri(r.isOnGround) | TestTri(r.isScoped) << 2 | TestTri(r.weaponMode) << 4 |
                                         TestTri(r.isCrouched) << 6);
            out[record + 22] = (uint8_t)r.shots;
            if (version >= 8 && r.modifier >= 0.f) {
                f32(record + 24, r.modifier);
            }
        }
    }
    for (size_t i = 0; i < shots.size(); i++) {
        size_t at = shotTable + i * kHudHistoryShotEntrySize;
        u32(at, shots[i].player);
        u32(at + 4, (uint32_t)shots[i].tick);
        TestPut(out, at + 8, &shots[i].itemDef, 2);
        TestPut(out, at + 10, &shots[i].flags, 2);
        TestPut(out, at + 12, shots[i].values, sizeof(shots[i].values));
    }
    if (version >= 6) {
        for (size_t i = 0; i < kills.size(); i++) {
            const HudFileKill& kill = kills[i];
            size_t at = killTable + i * kHudHistoryKillEntrySize;
            float nan = std::nanf("");
            u32(at, (uint32_t)kill.tick);
            u32(at + 4, kill.killer < 0 ? 0xFFFFFFFFu : (uint32_t)kill.killer);
            u32(at + 8, (uint32_t)kill.victim);
            u32(at + 12, kill.assister < 0 ? 0xFFFFFFFFu : (uint32_t)kill.assister);
            TestPut(out, at + 16, &kill.itemDef, 2);
            TestPut(out, at + 18, &kill.flags, 2);
            uint16_t round = (uint16_t)kill.round;
            TestPut(out, at + 20, &round, 2);
            f32(at + 24, kill.roundSeconds < 0.f ? nan : kill.roundSeconds);
            f32(at + 28, kill.roundTimeSeconds < 0.f ? nan : kill.roundTimeSeconds);
            f32(at + 32, kill.distance < 0.f ? nan : kill.distance);
            memcpy(out.data() + at + 36, kill.weapon.data(), kill.weapon.size() < 27 ? kill.weapon.size() : 27);
        }
    }
    if (version >= 9) {
        for (size_t i = 0; i < kicks.size(); i++) {
            size_t at = kickTable + i * kHudHistoryKickEntrySize;
            u32(at, (uint32_t)kicks[i].player);
            u32(at + 4, (uint32_t)kicks[i].tick);
            TestPut(out, at + 8, kicks[i].angle, sizeof(kicks[i].angle));
        }
    }
    return out;
}

inline std::string TestTempPath(const char* name) {
    const char* dir = getenv("TEMP");
    if (dir == nullptr) {
        dir = getenv("TMPDIR");
    }
    return std::string(dir != nullptr ? dir : ".") + "/" + name;
}

// Written with the C library, as the plugin reads them.
inline std::string WriteTestFile(const char* name, const std::vector<uint8_t>& bytes) {
    std::string path = TestTempPath(name);
    std::FILE* file = std::fopen(path.c_str(), "wb");
    REQUIRE(file != nullptr);
    REQUIRE(std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size());
    std::fclose(file);
    return path;
}
