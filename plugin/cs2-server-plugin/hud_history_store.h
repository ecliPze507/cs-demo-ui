#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "hud_history_file.h"
#include "hud_shots.h"
#include "hud_speed_history.h"

int HudFindFilePlayer(const HudHistoryFile& file, uint64_t key);

constexpr int kHudTickCalls = 4;

struct HudTickRecord {
    int tick = -1;
    uint64_t player = 0;
    int pawnIndex = 0;
    uint32_t pass = 0;
    bool isFromFile = false;
    bool hasSample = false;
    HudHistorySample sample = {};
    int callCount = 0;
    HudTrackerCall calls[kHudTickCalls];
    bool isCallsCut = false;
    bool isNetworked = false;
    float timeScale = 0.f;
    int shownTick = -1;
    HudShotLimit limit;
    HudRecoveryInput recovery;
};

void HudRecordCall(HudTickRecord* record, const HudTrackerCall& call);

void HudReplayRecord(const HudTickRecord& record, HudSpeedHistory* history, HudShotTracker* tracker);

constexpr int kHudRetainedSeekBackTicks = 22 * 64;
constexpr int kHudRetainedTicks = kHudRetainedSeekBackTicks + kHudHistoryTicks;

class HudRetention {
   public:
    HudRetention();
    HudTickRecord& Live(int tick, uint64_t player, int pawnIndex, uint32_t pass);
    const HudTickRecord* Find(int tick, uint64_t player) const;
    void Clear();
    int Capacity() const { return (int)slots_.size(); }
    const HudTickRecord& Slot(int i) const { return slots_[(size_t)i]; }

   private:
    friend bool HudShownLead(const HudRetention& retention, float timeScale, int* lead);

    struct ShownLeadMemo {
        uint64_t writes;
        float timeScale;
        bool hasLead;
        int lead;
    };

    std::vector<HudTickRecord> slots_;
    uint64_t writes_ = 0;
    mutable std::optional<ShownLeadMemo> shownLead_;
};

HudTickRecord HudRecordFromFile(const HudFileRecord& fileRecord, int demoTick, uint64_t player,
                                const HudShotLimit* previousLimit, const HudRecoveryInput* previousRecovery = nullptr,
                                const HudShotGame* game = nullptr, int hitPunchMs = -1, int hitImpactBack = 1);

int HudFileHitPunchMs(const HudHistoryFile& file, int row, int fileTick, bool isHit, int* kickBefore = nullptr);

HudShotGame HudJudgeFileShot(const HudFileShot& shot, const HudFileRecord& record, const HudFileRecord* before,
                             float tickInterval);

float HudFileSpeed(const HudFileRecord& fileRecord);

// file tick = shown tick + shownOffset. The shown tick is the simulation time's: the demo's tick counter jitters
// against it at 4x (docs/validation.md).
struct HudAlignment {
    bool isLinedUp = false;
    int shownOffset = 0;
    int compared = 0;
    int matched = 0;
    int exact = 0;
    int secondBest = 0;
};

constexpr int kHudAlignMaxOffset = 8;
constexpr int kHudAlignMinTicks = 64;
constexpr float kHudAlignMinShare = 0.95f;
// The game decodes the networked velocity a hair larger than the parser (docs/history.md).
constexpr float kHudAlignTolerance = 0.01f;
constexpr float kHudAlignMinSpeed = 5.f;
constexpr int kHudLeadMinTicks = 16;
constexpr int kHudLeadMinSeen = 3;

HudAlignment HudAlignHistoryFile(const HudRetention& retention, const HudHistoryFile& file);

bool HudShownLead(const HudRetention& retention, float timeScale, int* lead);
constexpr int kHudRestoreTicks = 2 * kHudHistoryTicks;

struct HudRestoreRequest {
    int tick = 0;
    uint64_t player = 0;
    int pawnIndex = 0;
    int ticks = kHudRestoreTicks;
    const HudRetention* retention = nullptr;
    const HudHistoryFile* file = nullptr;
    int fileOffset = 0;
};

struct HudRestoreResult {
    int liveTicks = 0;
    int fileTicks = 0;
    int firstTick = -1;
    int shots = 0;
    bool hasLast = false;
    HudTickRecord last;
};

HudRestoreResult HudRestoreGraph(const HudRestoreRequest& request, HudSpeedHistory* history, HudShotTracker* tracker);

constexpr int kHudFollowMaxStep = 64;
constexpr int kHudFollowMaxGap = 8;

class HudFileFollower {
   public:
    // Stays on the life's last tick: the file has the death before TrueView draws it.
    bool Follow(const HudHistoryFile& file, int fileOffset, uint64_t player, int tick);
    void Clear();

    int Tick() const { return tick_; }
    const HudSpeedHistory& History() const { return history_; }
    const HudShotTracker& Tracker() const { return tracker_; }
    const HudFileRecord& State() const { return state_; }
    const HudTickRecord& Record() const { return record_; }

   private:
    HudSpeedHistory history_;
    HudShotTracker tracker_;
    uint64_t player_ = 0;
    int fileOffset_ = 0;
    int tick_ = -1;
    int filePawn_ = -1;
    bool isStopped_ = false;
    int gapTicks_ = 0;
    HudFileRecord state_;
    HudTickRecord record_;
    std::vector<HudFileRecord> read_;
};
