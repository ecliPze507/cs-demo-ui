#pragma once

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

#include "hud_shots.h"

// First shots per round and per player (measurement spec G12). Every player's gun shots are kept for the whole demo,
// so the count survives seeks and switches of player, and a shot watched twice counts once. A burst is one player's
// shots in one round, each fired before the gun recovered from the one before (hud_recovery.h); its first shot's
// verdict is what counts. Pure, so the unit tests use it.

// One player's shots this close are the same shot seen twice: the shot row and the reading of the other players can
// put it a tick apart (hud_state.cpp). The fastest guns fire about 4 ticks apart.
constexpr int kHudSameShotTicks = 2;

struct HudFirstShotCounts {
    bool hasRound = false;  // the game's round counter was readable
    bool isWarmup = false;
    // Part of this round, up to the tick shown, wasn't watched (a seek, fast-forward), so bursts may be missing.
    bool isPartialRound = false;
    // Bursts with a known verdict (not unknown or borderline) up to the tick shown: this round, and the whole demo.
    int roundAccurate = 0;
    int roundTotal = 0;
    int demoAccurate = 0;
    int demoTotal = 0;
    // The player's latest bursts up to the tick shown, oldest first, unknown and borderline verdicts included.
    int recentCount = 0;
    HudShotVerdict recent[kHudBurstHistory] = {};
};

// Why Record kept a shot or not, for the logs.
enum class HudTallyRecord : uint8_t {
    Added,
    Replaced,   // a watched shot took the place of the background reading of it
    Duplicate,  // already kept
};
inline const char* HudTallyRecordName(HudTallyRecord record) {
    return record == HudTallyRecord::Added ? "added" : record == HudTallyRecord::Replaced ? "replaced" : "duplicate";
}

// The tick on screen (in the simulation time's numbering, the shots' own) less the demo's tick counter, which the
// tally counts in, held steady: the most common over the demo's frames, kept until another is more common. At 1x it
// never changes. At fast playback a frame's state trails or leads the counter by 1 to 3 ticks on 25 to 40% of frames,
// and a shot filed by its frame's own lead was that far off (93 to 96% on the reference's tick at 4x, 4 Nov 2026). The
// most common of the last 64 frames still flipped for a while when the state lagged a tick for a few seconds: 19 of
// 634 shots a tick late on MM_1 at 4x.
constexpr int kHudLeadValues = 16;

class HudSteadyLead {
   public:
    // Once per frame. The lead is one per playback speed (at 4x a tick less than at 1x, 4 Nov 2026), so another speed,
    // or fast-forwarding, starts it over. hasLead: the tick on screen is known and the demo plays. Counted once per
    // demo tick, from its first frame: a frame repeating the tick has the next tick's state already (PublishPanel), a
    // lead one higher, and at 165 fps those are half the frames.
    void Update(bool isSkipping, float timeScale, int tick, bool hasLead, int lead);
    void Add(int lead);
    bool Has() const { return count_ > 0; }
    int Value() const { return value_; }
    // Another demo, or a seek.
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
    // One player's shot, or several on one tick (only a burst's first matters), on the demo's tick counter: the shot's
    // own tick through the steady lead (HudSteadyLead). round: the game's round counter, -1 unknown. isWatched: from
    // the shot row (the spectated player, the panel's own verdict), which replaces a background reading of the same
    // shot; a background reading replaces nothing. start: whether the gun had recovered from the player's shot before
    // (HudRecoveryClock); windowTicks: the longest the gun can take to (HudRecoveryWindowTicks). An unknown start
    // falls back to the shot before kept here, a new burst when it's more than the window before; a known one takes
    // the place of an unknown one of the same shot.
    HudTallyRecord Record(uint64_t player, int tick, int round, HudShotVerdict verdict, bool isWatched,
                          HudBurstStart start = HudBurstStart::Unknown, int windowTicks = kHudFallbackBurstGapTicks);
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
        HudBurstStart start;
        int windowTicks;
    };
    void AddWatched(int from, int to);

    std::unordered_map<uint64_t, std::vector<Shot>> shots_;  // each player's, by tick
    std::vector<std::pair<int, int>> watched_;               // stretches of watched ticks, sorted and merged
    std::unordered_map<int, int> roundStart_;                // the first tick seen of each round, after the one before
    bool hasLast_ = false;
    int lastTick_ = 0;
    int lastRound_ = -1;
};
