#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "hud_game_shot.h"

// Reads what tools/history/format.go writes: raw game values, judged by the plugin's own code (HudRecordFromFile).
// File ticks are the parser's, a few off the demo's (HudAlignHistoryFile). Versions: docs/history.md.
constexpr uint32_t kHudHistoryFileVersion = 9;
constexpr uint32_t kHudHistoryFileOldestVersion = 1;
constexpr uint32_t kHudHistoryShotsFromGameEvents = 1u << 0;
// Shots are FireBullets records, one per trigger pull: a record's shots are the shot table's for its player and tick.
constexpr uint32_t kHudHistoryShotTable = 1u << 1;

struct HudFileRecord {
    bool isPresent = false;  // the player had a pawn
    bool isAlive = false;    // m_lifeState 0
    bool hasVelocity = false;
    bool hasButtons = false;  // the demo had sent this player's keys by this tick
    float vx = 0.f;
    float vy = 0.f;
    uint64_t buttons = 0;    // InputBitMask_t
    uint16_t itemDef = 0;    // the active weapon's item definition index, 0 none
    uint16_t pawnIndex = 0;  // entity index, 0 none
    int isOnGround = -1;     // 1, 0, -1 unknown
    int isScoped = -1;
    int weaponMode = -1;  // m_weaponMode, -1 unknown
    int shots = 0;
    bool hasModifier = false;  // m_flVelocityModifier read on this tick and the one before
    bool isHit = false;        // it dropped since the tick before (hud_hits.h)
    bool isInMatch = true;     // past a round's freeze time, outside warmup
    int isCrouched = -1;       // FL_DUCKING: 1, 0, -1 unknown
    float modifier = -1.f;     // m_flVelocityModifier, -1 unknown
};

constexpr int kHudHistoryRecordSize = 28;
constexpr int HudHistoryRecordSize(uint32_t version) { return version >= 8 ? kHudHistoryRecordSize : 24; }

// A CMsgTEFireBullets record (hud_fire_bullets.h) with the shooter's fields. The writer's NaN reads as has... false.
struct HudFileShot {
    int player = 0;  // player row
    int tick = 0;    // file tick
    uint16_t itemDef = 0;
    bool hasExtra = false;
    bool isShooterDying = false;  // dead at the end of the shot's tick
    HudFireRecord record;
    bool hasPenaltyBefore = false;  // m_fAccuracyPenalty on the tick before
    float penaltyBefore = 0.f;
    bool hasPenaltyAfter = false;  // at the end of the shot's tick
    float penaltyAfter = 0.f;
    // The networked m_flRecoilIndex on the tick before, not the record's own. Also in record.recoilIndex.
    bool hasRecoilIndexBefore = false;
    float recoilIndexBefore = 0.f;
    // At the end of the tick before and of the shot's tick.
    bool hasPunchBefore = false;
    HudHitPunchState punchBefore;
    bool hasPunchAfter = false;
    HudHitPunchState punchAfter;
    int hitsEnemy = -1;  // took health from an enemy (player_hurt): 1, 0, -1 unknown
};

constexpr int kHudHistoryShotEntrySize = 80;

constexpr uint16_t kHudKillHeadshot = 1u << 0;
constexpr uint16_t kHudKillWallbang = 1u << 1;
constexpr uint16_t kHudKillThroughSmoke = 1u << 2;
constexpr uint16_t kHudKillNoScope = 1u << 3;
constexpr uint16_t kHudKillAttackerBlind = 1u << 4;
constexpr uint16_t kHudKillTeamKill = 1u << 5;
constexpr uint16_t kHudKillInMatch = 1u << 6;  // as HudFileRecord::isInMatch
constexpr uint16_t kHudKillFlashAssist = 1u << 7;
constexpr uint16_t kHudKillAfterPlant = 1u << 8;

// A player_death event.
struct HudFileKill {
    int tick = 0;          // file tick
    int killer = -1;       // player row, -1 the world
    int victim = 0;        // player row
    int assister = -1;     // -1 none
    uint16_t itemDef = 0;  // 0 unknown
    uint16_t flags = 0;
    int round = 0;  // from 1; 0 unknown
    // Since the freeze time ended, and the round's length; negative unknown.
    float roundSeconds = -1.f;
    float roundTimeSeconds = -1.f;
    float distance = -1.f;  // units, negative unknown
    std::string weapon;     // the game's name: "AK-47", "HE Grenade", "World"
};

constexpr int kHudHistoryKillEntrySize = 64;

// A tick m_unpredictableBaseTick changed to nonzero, on the same pawn as the tick before: a tick or two before
// HudFileRecord::isHit. Arm, leg and helmeted head hits set none.
struct HudFileKick {
    int player = 0;       // player row
    int tick = 0;         // file tick
    float angle[3] = {};  // m_unpredictableBaseAngle at the end of the tick: pitch, yaw, roll
};

constexpr int kHudHistoryKickEntrySize = 24;

// The player's latest kick in fromTick..toTick, nullptr none. kicks sorted by tick.
const HudFileKick* HudFindKick(const std::vector<HudFileKick>& kicks, int player, int fromTick, int toTick);

HudFileRecord HudDecodeHistoryRecord(const uint8_t* bytes, uint32_t version = kHudHistoryFileVersion);

class HudHistoryFile {
   public:
    HudHistoryFile() = default;
    ~HudHistoryFile();
    HudHistoryFile(const HudHistoryFile&) = delete;
    HudHistoryFile& operator=(const HudHistoryFile&) = delete;

    // Keeps the file open for Read. error kNotOpened: not written yet.
    static constexpr const char* kNotOpened = "can't be opened";
    bool Open(const char* path, std::string* error);
#ifdef _WIN32
    // For paths outside the ANSI code page.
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

    // By Steam ID, or by controller index for a bot (Steam ID 0). -1 none.
    int FindPlayer(uint64_t steamId, int controllerIndex) const;

    // out[i] is tick from + i. Ticks outside the file read as not present.
    bool Read(int player, int from, int to, std::vector<HudFileRecord>* out) const;

    // Sorted by tick and player.
    bool HasShotTable() const { return hasShotTable_; }
    const std::vector<HudFileShot>& Shots() const { return shots_; }
    // The player's first shot on this file tick, nullptr none; count: how many.
    const HudFileShot* ShotAt(int player, int tick, int* count = nullptr) const;

    // Sorted by tick.
    bool HasKillTable() const { return hasKillTable_; }
    const std::vector<HudFileKill>& Kills() const { return kills_; }

    // Sorted by tick and player.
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
