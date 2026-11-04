#pragma once

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

#include "hud_shots.h"

// First shots per round and per player (measurement spec G12). Every player's gun shots are kept for the whole demo,
// so the count survives seeks and switches of player, and a shot watched twice counts once. A burst is one player's
// shots less than kHudBurstGapTicks apart in one round; its first shot's verdict is what counts. Pure, so the unit
// tests use it.

// One player's shots this close are the same shot seen twice: the shot row and the reading of the other players can
// put it a tick apart (hud_state.cpp). The fastest guns fire about 4 ticks apart.
constexpr int kHudSameShotTicks = 2;

struct HudFirstShotCounts {
    bool hasRound = false;  // the game's round counter was readable
    bool isWarmup = false;
    // Part of this round, up to the tick shown, wasn't watched (a seek, fast-forward), so bursts may be missing.
    bool isPartialRound = false;
    // Bursts with a known verdict up to the tick shown: this round, and the whole demo.
    int roundAccurate = 0;
    int roundTotal = 0;
    int demoAccurate = 0;
    int demoTotal = 0;
    // The player's latest bursts up to the tick shown, oldest first, unknown verdicts included.
    int recentCount = 0;
    HudShotVerdict recent[kHudBurstHistory] = {};
};

// Why Record kept a shot or not, for the logs.
enum class HudTallyRecord : uint8_t {
    Added,
    Replaced,   // a watched shot took the place of the background reading of it
    Duplicate,  // already kept
};

class HudFirstShotTally {
public:
    // One update's shots of one player (several shots in one update are one record: only a burst's first matters).
    // round: the game's round counter, -1 unknown. isWatched: from the shot row (the spectated player, the panel's own
    // verdict), which replaces a background reading of the same shot; a background reading replaces nothing.
    HudTallyRecord Record(uint64_t player, int tick, int round, HudShotVerdict verdict, bool isWatched);
    // Once per frame while the demo plays, not fast-forwarding: the tick and round on screen. The ticks since the
    // previous call count as watched when they follow on (no seek), and a change of round between the two calls is
    // where that round began. isFreezePeriod: the round's freeze time, when nobody can shoot, so watching from there
    // misses nothing of the round either (a seek to a round start lands in it).
    void Watch(int tick, int round, bool isFreezePeriod = false);
    // Ends the watched stretch: a seek, fast-forward, or no demo. The next Watch starts a new one.
    void Break() { hasLast_ = false; }
    HudFirstShotCounts Count(uint64_t player, int tick, int round, bool isWarmup) const;
    void Clear();

    // Every tick from `from` to `to` was watched.
    bool IsWatched(int from, int to) const;

private:
    struct Shot {
        int tick;
        int round;
        HudShotVerdict verdict;
        bool isWatched;
    };
    void AddWatched(int from, int to);

    std::unordered_map<uint64_t, std::vector<Shot>> shots_;  // each player's, by tick
    std::vector<std::pair<int, int>> watched_;               // stretches of watched ticks, sorted and merged
    std::unordered_map<int, int> roundStart_;                // the first tick seen of each round, after the one before
    bool hasLast_ = false;
    int lastTick_ = 0;
    int lastRound_ = -1;
};
