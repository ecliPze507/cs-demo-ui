#pragma once

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

#include "hud_shots.h"

constexpr int kHudSameShotTicks = 2;
static_assert(kHudSameShotTicks < kHudMinShotTicks);

struct HudFirstShotCounts {
    bool hasRound = false;
    bool isWarmup = false;
    bool isPartialRound = false;
    int roundAccurate = 0;
    int roundTotal = 0;
    int demoAccurate = 0;
    int demoTotal = 0;
    int recentCount = 0;
    HudShotVerdict recent[kHudStreakBursts] = {};
};

enum class HudTallyRecord : uint8_t {
    Added,
    Replaced,
    Duplicate,
};
inline const char* HudTallyRecordName(HudTallyRecord record) {
    return record == HudTallyRecord::Added ? "added" : record == HudTallyRecord::Replaced ? "replaced" : "duplicate";
}

constexpr int kHudLeadValues = 16;

class HudSteadyLead {
   public:
    void Update(bool isSkipping, float timeScale, int tick, bool hasLead, int lead);
    void Add(int lead);
    bool Has() const { return count_ > 0; }
    int Value() const { return value_; }
    void Clear() { count_ = 0; }

   private:
    struct Entry {
        int lead;
        int frames;
    };
    Entry entries_[kHudLeadValues] = {};
    int count_ = 0;
    int value_ = 0;
    float timeScale_ = 0.f;
    int tick_ = -1;
};

class HudFirstShotTally {
   public:
    HudTallyRecord Record(uint64_t player, int tick, int round, HudShotVerdict verdict, bool isWatched,
                          HudBurstStart start = HudBurstStart::Unknown, int windowTicks = kHudFallbackBurstGapTicks);
    void Watch(int tick, int round, bool isFreezePeriod = false);
    void Break() { hasLast_ = false; }
    HudFirstShotCounts Count(uint64_t player, int tick, int round, bool isWarmup) const;
    void Clear();

    bool IsWatched(int from, int to) const;

   private:
    struct Shot {
        int tick;
        int round;
        HudShotVerdict verdict;
        bool isWatched;
        HudBurstStart start;
        int windowTicks;
    };
    void AddWatched(int from, int to);

    std::unordered_map<uint64_t, std::vector<Shot>> shots_;
    std::vector<std::pair<int, int>> watched_;
    std::unordered_map<int, int> roundStart_;
    bool hasLast_ = false;
    int lastTick_ = 0;
    int lastRound_ = -1;
};
