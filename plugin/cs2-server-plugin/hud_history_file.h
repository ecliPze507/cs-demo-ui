#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "hud_game_shot.h"

// The history file tools/history writes before the game starts (tools/history/format.go, the layout's other half):
// every player's state on every demo tick, so the graph can show the seconds before a seek or a switch of player
// (hud_history_store.h). Pure, so the unit tests use it.
//
// It holds what the plugin reads from the game, raw: the networked velocity, ground, scope, weapon mode, item
// definition and keys. The plugin turns them into speed, limit and colours with its own code (HudRecordFromFile).
// The file's ticks are the parser's, a few ticks from the demo's own (HudAlignHistoryFile finds by how much).

// What each version added, and how older ones read: docs/history.md.
constexpr uint32_t kHudHistoryFileVersion = 9;
constexpr uint32_t kHudHistoryFileOldestVersion = 1;
// Header flags.
constexpr uint32_t kHudHistoryShotsFromGameEvents = 1u << 0;
// The shots are the game's FireBullets records, one per trigger pull, and the shot table holds each one: a record's
// shots count is the table's for its player and tick (version 5).
constexpr uint32_t kHudHistoryShotTable = 1u << 1;

// One player's state on one tick, decoded.
struct HudFileRecord {
    bool isPresent = false;    // the player had a pawn
    bool isAlive = false;      // m_lifeState 0
    bool hasVelocity = false;  // the networked velocity was read
    bool hasButtons = false;   // the demo had sent this player's keys by this tick
    float vx = 0.f;
    float vy = 0.f;
    uint64_t buttons = 0;    // InputBitMask_t
    uint16_t itemDef = 0;    // the active weapon's item definition index, 0 none
    uint16_t pawnIndex = 0;  // the pawn's entity index, 0 none
    int isOnGround = -1;     // 1, 0, -1 unknown
    int isScoped = -1;
    int weaponMode = -1;       // m_weaponMode, 0 or 1; -1 unknown
    int shots = 0;             // gun shots fired on this tick
    bool hasModifier = false;  // m_flVelocityModifier was read on this tick and the one before (version 2)
    bool isHit = false;        // it dropped since the tick before: the player was hit (hud_hits.h)
    // The match is on: a round's freeze time has ended outside warmup, and it isn't warmup now (version 3; files
    // before it count every tick). The bad-shot steps and the launcher's summary leave the rest out, as the shot
    // report does (tools/shotreport).
    bool isInMatch = true;
    int isCrouched = -1;  // the pawn's FL_DUCKING (version 4): 1, 0, -1 unknown
    // m_flVelocityModifier on this tick (version 8), -1 unknown: TAGGED's value on a tick the HUD hasn't read yet.
    float modifier = -1.f;
};

// A record's size in this version's files; version 8 added the modifier's 4 bytes.
constexpr int kHudHistoryRecordSize = 28;
constexpr int HudHistoryRecordSize(uint32_t version) { return version >= 8 ? kHudHistoryRecordSize : 24; }

// One gun shot as the game recorded it (CMsgTEFireBullets, hud_fire_bullets.h), with the shooter's fields the rules
// judge it by (hud_game_shot.h). tools/history/format.go writes it; a NaN there is unknown here (has... false).
struct HudFileShot {
    int player = 0;  // the player table's row
    int tick = 0;    // the file's tick, as the records
    uint16_t itemDef = 0;
    bool hasExtra = false;
    bool isShooterDying = false;    // the shooter's pawn was dead at the end of the shot's tick
    HudFireRecord record;           // its mode from the entry's flag bit 2
    bool hasPenaltyBefore = false;  // the firing weapon's m_fAccuracyPenalty on the tick before
    float penaltyBefore = 0.f;
    bool hasPenaltyAfter = false;  // and at the end of the shot's tick
    float penaltyAfter = 0.f;
    // The firing weapon's networked m_flRecoilIndex on the tick before (the table's offset 20, spec revision 2: not the
    // record's own index). Also in record.recoilIndex.
    bool hasRecoilIndexBefore = false;
    float recoilIndexBefore = 0.f;
    // The hit punch (m_unpredictableBaseAngle) at the end of the tick before and of the shot's tick, each with the
    // shot's attack time less that punch's base time, in ticks.
    bool hasPunchBefore = false;
    HudHitPunchState punchBefore;
    bool hasPunchAfter = false;
    HudHitPunchState punchAfter;
    // The shot took health from an enemy (version 7): a player_hurt by its gun, on its tick (tools/history). 1, 0, -1
    // unknown (an older file).
    int hitsEnemy = -1;
};

constexpr int kHudHistoryShotEntrySize = 80;

// Kill entry flags (version 6).
constexpr uint16_t kHudKillHeadshot = 1u << 0;
constexpr uint16_t kHudKillWallbang = 1u << 1;  // through a wall or another object
constexpr uint16_t kHudKillThroughSmoke = 1u << 2;
constexpr uint16_t kHudKillNoScope = 1u << 3;
constexpr uint16_t kHudKillAttackerBlind = 1u << 4;
constexpr uint16_t kHudKillTeamKill = 1u << 5;
constexpr uint16_t kHudKillInMatch = 1u << 6;  // as HudFileRecord::isInMatch
constexpr uint16_t kHudKillFlashAssist = 1u << 7;
constexpr uint16_t kHudKillAfterPlant = 1u << 8;  // the bomb was down: CS2's clock shows the bomb, not the time

// One death as the game reported it (player_death), version 6. tools/history/format.go writes it.
struct HudFileKill {
    int tick = 0;          // the file's tick, as the records
    int killer = -1;       // the player table's row, -1 the world (a fall, the bomb)
    int victim = 0;        // the player table's row
    int assister = -1;     // -1 none
    uint16_t itemDef = 0;  // the killing weapon's, 0 unknown (a grenade's entity is often gone by then)
    uint16_t flags = 0;
    int round = 0;  // 1 for the first round; 0 unknown
    // Seconds since the round's freeze time ended, and the round's length: CS2's clock shows the difference. Negative
    // when unknown (warmup, freeze time).
    float roundSeconds = -1.f;
    float roundTimeSeconds = -1.f;
    float distance = -1.f;  // units between killer and victim, negative unknown
    std::string weapon;     // the game's name for it ("AK-47", "HE Grenade", "World")
};

constexpr int kHudHistoryKillEntrySize = 64;

// One hit punch's start (version 9): a tick on which the pawn's m_pAimPunchServices.m_unpredictableBaseTick changed to
// another value than 0, on the same pawn as the tick before. A body hit sets it on the damage tick, a tick or two
// before the velocity modifier's hit flag (HudFileRecord::isHit); arm, leg and helmeted head hits set nothing.
struct HudFileKick {
    int player = 0;       // the player table's row
    int tick = 0;         // the file's tick, as the records: the tick m_unpredictableBaseTick changed on
    float angle[3] = {};  // m_pAimPunchServices.m_unpredictableBaseAngle at the end of that tick (pitch, yaw, roll)
};

constexpr int kHudHistoryKickEntrySize = 24;

// The player's latest kick on ticks fromTick..toTick, nullptr none. kicks sorted by tick, as HudHistoryFile::Kicks.
const HudFileKick* HudFindKick(const std::vector<HudFileKick>& kicks, int player, int fromTick, int toTick);

// Decodes one record of HudHistoryRecordSize(version) bytes, of a file of this version.
HudFileRecord HudDecodeHistoryRecord(const uint8_t* bytes, uint32_t version = kHudHistoryFileVersion);

class HudHistoryFile {
   public:
    HudHistoryFile() = default;
    ~HudHistoryFile();
    HudHistoryFile(const HudHistoryFile&) = delete;
    HudHistoryFile& operator=(const HudHistoryFile&) = delete;

    // Reads the header and the player table, and keeps the file open for Read. False, with the reason in error, when
    // it can't be opened (kNotOpened: not written yet, while the game starts), isn't a history file of this version or
    // is cut short.
    static constexpr const char* kNotOpened = "can't be opened";
    bool Open(const char* path, std::string* error);
#ifdef _WIN32
    // The same, by a wide path: what the launcher hands over can hold characters outside the ANSI code page.
    bool Open(const wchar_t* path, std::string* error);
#endif
    void Close();
    bool IsOpen() const { return file_ != nullptr; }

    int FirstTick() const { return firstTick_; }
    int LastTick() const { return firstTick_ + tickCount_ - 1; }
    float TickInterval() const { return tickInterval_; }
    int PlayerCount() const { return (int)players_.size(); }
    uint32_t Version() const { return version_; }
    uint32_t Flags() const { return flags_; }
    const std::string& MapName() const { return mapName_; }
    uint64_t PlayerSteamId(int player) const { return players_[player].steamId; }
    int PlayerControllerIndex(int player) const { return players_[player].controllerIndex; }
    const std::string& PlayerName(int player) const { return players_[player].name; }

    // The player's row: by Steam ID, or by controller entity index for a bot (Steam ID 0). -1 when not in the file.
    int FindPlayer(uint64_t steamId, int controllerIndex) const;

    // The records of ticks from..to of one player, out[i] for tick from + i. Ticks outside the file read as not
    // present. False when the file can't be read.
    bool Read(int player, int from, int to, std::vector<HudFileRecord>* out) const;

    // The shot table (version 5 with kHudHistoryShotTable): read whole by Open, a few hundred KB, sorted by tick and
    // player. Empty for older files.
    bool HasShotTable() const { return hasShotTable_; }
    const std::vector<HudFileShot>& Shots() const { return shots_; }
    // This player's first shot on this file tick, nullptr none; count: how many there are on it.
    const HudFileShot* ShotAt(int player, int tick, int* count = nullptr) const;

    // The kill table (version 6): read whole by Open, by tick. Empty for older files.
    bool HasKillTable() const { return hasKillTable_; }
    const std::vector<HudFileKill>& Kills() const { return kills_; }

    // The hit punch table (version 9): read whole by Open, sorted by tick and player. Empty for older files.
    bool HasKickTable() const { return hasKickTable_; }
    const std::vector<HudFileKick>& Kicks() const { return kicks_; }

   private:
    bool Read(std::FILE* file, std::string* error);
    struct Player {
        uint64_t steamId = 0;
        int controllerIndex = 0;
        std::string name;
    };

    std::FILE* file_ = nullptr;
    uint32_t version_ = 0;
    int recordSize_ = kHudHistoryRecordSize;
    uint32_t headerSize_ = 0;
    uint32_t playerEntrySize_ = 0;
    int firstTick_ = 0;
    int tickCount_ = 0;
    float tickInterval_ = 0.f;
    uint32_t flags_ = 0;
    std::string mapName_;
    std::vector<Player> players_;
    bool hasShotTable_ = false;
    std::vector<HudFileShot> shots_;
    bool hasKillTable_ = false;
    std::vector<HudFileKill> kills_;
    bool hasKickTable_ = false;
    std::vector<HudFileKick> kicks_;
};
