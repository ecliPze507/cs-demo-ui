#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

// The history file tools/history writes before the game starts (tools/history/format.go, the layout's other half):
// every player's state on every demo tick, so the graph can show the seconds before a seek or a switch of player
// (hud_history_store.h). Pure, so the unit tests use it.
//
// It holds what the plugin reads from the game, raw: the networked velocity, ground, scope, weapon mode, item
// definition and keys. The plugin turns them into speed, limit and colours with its own code (HudRecordFromFile).
// The file's ticks are the parser's, a few ticks from the demo's own (HudAlignHistoryFile finds by how much).

// Version 2 added the hit flag (the velocity modifier dropped on the tick, hud_hits.h), version 3 the match flag
// (isInMatch), version 4 the stance (isCrouched, for the burst rule). Older files still read: without hits, every tick
// in the match, the stance unknown (standing recovery times).
constexpr uint32_t kHudHistoryFileVersion = 4;
constexpr uint32_t kHudHistoryFileOldestVersion = 1;
// Header flags.
constexpr uint32_t kHudHistoryShotsFromGameEvents = 1u << 0;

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
};

constexpr int kHudHistoryRecordSize = 24;

// Decodes one record of kHudHistoryRecordSize bytes, of a file of this version.
HudFileRecord HudDecodeHistoryRecord(const uint8_t* bytes, uint32_t version = kHudHistoryFileVersion);

class HudHistoryFile {
   public:
    HudHistoryFile() = default;
    ~HudHistoryFile();
    HudHistoryFile(const HudHistoryFile&) = delete;
    HudHistoryFile& operator=(const HudHistoryFile&) = delete;

    // Reads the header and the player table, and keeps the file open for Read. False, with the reason in error, when
    // it isn't a history file of this version or is cut short.
    bool Open(const char* path, std::string* error);
    void Close();
    bool IsOpen() const { return file_ != nullptr; }

    int FirstTick() const { return firstTick_; }
    int LastTick() const { return firstTick_ + tickCount_ - 1; }
    float TickInterval() const { return tickInterval_; }
    int PlayerCount() const { return (int)players_.size(); }
    uint64_t DemoSize() const { return demoSize_; }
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

   private:
    struct Player {
        uint64_t steamId = 0;
        int controllerIndex = 0;
        std::string name;
    };

    std::FILE* file_ = nullptr;
    uint32_t version_ = 0;
    uint32_t headerSize_ = 0;
    uint32_t playerEntrySize_ = 0;
    int firstTick_ = 0;
    int tickCount_ = 0;
    float tickInterval_ = 0.f;
    uint64_t demoSize_ = 0;
    uint32_t flags_ = 0;
    std::string mapName_;
    std::vector<Player> players_;
};
