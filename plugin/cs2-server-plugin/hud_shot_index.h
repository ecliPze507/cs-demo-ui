#pragma once

#include <cstdint>
#include <vector>

#include "hud_history_file.h"
#include "hud_shots.h"

// Every burst a player fired in the whole demo, judged by the HUD's own rules (UX pass, 5 Nov 2026). The history file
// (hud_history_file.h) has every player's state on every tick, so this runs the HUD's shot tracker over it with the
// calls a live frame makes (HudRecordFromFile). Two uses:
// - jumping between bad shots: a coach with a 30-round demo couldn't get to them. Playing it through takes the length
//   of the match, and at 2x or 4x the panel can't judge shots ("tick skipped, play slower"). The panel's ◁ ▷ buttons
//   step through the bursts whose first shot is moving or in the air;
// - the launcher's summary when CS2 closes (launcher/src/summary.cpp).
// Pure, for the unit tests.

// What the movement keys did in the kHudMoveKeysWindow ticks up to a shot, for the launcher's "one thing to practise"
// (launcher/core/summary.h). Keys match the demo on every tick in the validation, so this counts, not guesses.
enum class HudMoveKeys : uint8_t {
    Unknown,          // no key data for some of those ticks
    Holding,          // a movement key held through the shot, its opposite not pressed: shooting while running
    Gliding,          // the key let go before the shot, its opposite never pressed: waiting for the speed to drop
    CounterStrafing,  // a key and its opposite both pressed: a counter-strafe, the shot before it had done its job
    Other,            // no movement key in the window (speed from a jump, a hit, a slope...)
};
constexpr int kHudMoveKeysWindow = 24;  // 375 ms at 64 ticks
// A counter-strafe brakes a rifle from full speed to a stop in about 6 ticks (friction 5.2 plus acceleration 5.5
// against it); the opposite key held longer than this is running the other way.
constexpr int kHudCounterStrafeTicks = 8;
const char* HudMoveKeysName(HudMoveKeys keys);

// keys[i] for the window's ticks, oldest first, the shot's tick last; known[i] false where the demo had none.
HudMoveKeys HudMoveKeysFor(const uint64_t* keys, const bool* known, int count);

// A burst's first shot as the shot row has it once its timing is final, in the file's ticks.
struct HudIndexedBurst {
    int fileTick = 0;
    HudShotVerdict verdict = HudShotVerdict::Accurate;
    int shots = 0;
    // As HudShotSummary: accurate, the ticks since the player became accurate (-1 since before the stretch began);
    // else the ticks until they did, kHudTimingPending (the stretch ended first: death or end of file),
    // kHudKeptMoving, or kHudTimingUnknown.
    int ticksAccurateBefore = -1;
    int ticksUntilAccurate = -1;
    bool isStopFromHit = false;
    float speed = 0.f;
    float threshold = 0.f;
    uint16_t itemDef = 0;   // the weapon on the shot's tick
    bool isInMatch = true;  // not warmup, nor before the first round (HudFileRecord::isInMatch)
    // As HudShotSummary: the game's record decided the verdict, what put a fresh penalty on a recovering shot and how
    // many ticks before, and the punch mark.
    bool isFromRecord = false;
    HudFreshCause freshCause = HudFreshCause::None;
    int freshTicks = -1;
    bool isPunched = false;
    float punchDegrees = 0.f;
    bool hasPunchTimes = false;  // and its times after the hit (HudShotGame)
    float punchShotTicks = 0.f;
    float punchCleanTicks = 0.f;
    float punchGoneTicks = 0.f;
    HudMoveKeys keys = HudMoveKeys::Unknown;
    // The speed on the two ticks before the shot, -1 unknown: for checking the keys against the movement physics.
    float speedBefore1 = -1.f;
    float speedBefore2 = -1.f;
};

// Moving, in the air or recovering (a fresh penalty): what ◁ ▷ step through and the graph marks as missed.
inline bool HudIsBadShot(HudShotVerdict verdict) {
    return verdict == HudShotVerdict::Moving || verdict == HudShotVerdict::InAir ||
           verdict == HudShotVerdict::Recovering;
}

// Feeds one player's records, tick by tick, through the tracker, as live frames do: ticks the file has nothing for
// are a gap (HudShotTracker::MarkGap); death, another pawn or a jump longer than a seek's start it over.
class HudBurstIndexer {
   public:
    // shot: the tick's first shot in the file's shot table (version 5), judged by the game's record of it; nullptr
    // without one. A shot on the tick its shooter died is the stretch's last.
    void Add(const HudFileRecord& record, int tick, const HudFileShot* shot = nullptr);
    const std::vector<HudIndexedBurst>& Bursts() const { return bursts_; }
    // The file's tick length, for the burst rule (HudShotTracker::SetTickInterval).
    void SetTickInterval(float tickInterval) {
        tracker_.SetTickInterval(tickInterval);
        tickInterval_ = tickInterval;
    }

   private:
    void Restart();
    void AddJudged(const HudFileRecord& record, int tick, const HudFileShot* shot);

    HudShotTracker tracker_;
    HudShotLimit previousLimit_;
    HudRecoveryInput previousGun_;
    HudFileRecord previousRecord_;  // the tick before's, for a shot's facts (HudJudgeFileShot)
    float tickInterval_ = kHudDefaultTickInterval;
    bool hasPrevious_ = false;
    int previousTick_ = 0;
    int pawn_ = -1;
    bool isLatestOpen_ = false;  // the last burst is the tracker's latest: its timing can still come
    std::vector<HudIndexedBurst> bursts_;
    // The last kHudMoveKeysWindow ticks' keys and speeds, by tick % window: the shot's tick and the ones before it.
    struct Recent {
        int tick = -1;
        bool hasKeys = false;
        uint64_t keys = 0;
        float speed = 0.f;
    };
    Recent recent_[kHudMoveKeysWindow] = {};
    void FillContext(HudIndexedBurst* burst, int tick) const;
};

// One player's bursts, oldest first, from the whole file (its row: HudHistoryFile::FindPlayer). False when the file
// can't be read.
bool HudIndexBursts(const HudHistoryFile& file, int player, std::vector<HudIndexedBurst>* out);

// Stepping through the bad ones, in demo ticks (sorted). A step from a shot just landed on goes from that shot
// (landed >= 0); else from the tick on screen: ◁ to the last bad shot at or before it (the one just seen included), ▷
// to the first after. -1 when there's none that way.
int HudPreviousBadShot(const std::vector<int>& demoTicks, int tick, int landed);
int HudNextBadShot(const std::vector<int>& demoTicks, int tick, int landed);
// The counter's "4" in "4/17": the shot landed on, else how many bad shots are at or before the tick.
int HudBadShotPosition(const std::vector<int>& demoTicks, int tick, int landed);

// Where a jump to a shot lands: playback from kHudLandLeadTicks before it, so the graph leads up to it, then paused
// kHudLateStopTicks after it, when its timing is final ("94 ms too early", or "no stop within 0.5 s").
constexpr int kHudLandLeadTicks = 96;  // 1.5 s at 64 ticks
struct HudLanding {
    int seekTick = 0;
    int pauseTick = 0;
};
HudLanding HudLandingFor(int shotTick);

// Whether the shot landed on (-1: none) is still the one the counter shows and ◁ ▷ step from at this tick: while
// playback is around it, from 1 s before its lead-in to 3 s after it, and all the while the landing is on its way
// (isLanding). CS2 starts a seek from the keyframe before it, so playback passes through an earlier tick first (129220
// on a seek to 130294 in FURIA vs NaVi m1 Ancient, in the game on 5 Nov 2026): dropping the shot there made every ◁
// land on the same one.
bool HudKeepsLandedShot(int landedShotTick, int tick, bool isLanding);

// A jump to a shot as the frames come (hud_state.cpp queues the seek and the resume): it pauses kHudLateStopTicks after
// the shot once playback has come through the lead-in, and drops when playback goes elsewhere or never gets there.
// Only a tick after the seek counts as the lead-in when the jump goes back: the tick on screen can already sit inside
// it (a marker just behind, or ▷ to a shot under 2 s on, review of 5 Nov 2026), and if playback ran on from there it
// paused before the seek had landed. A seek back shows a keyframe's tick on the way (129220 for 130294 in game).
enum class HudLandingStep : uint8_t {
    None,      // nothing to do
    Pause,     // pause now: playback is kHudLateStopTicks past the shot
    Dropped,   // playback went elsewhere (a seek of the viewer's)
    TimedOut,  // the seek never got there
};
constexpr double kHudLandingTimeoutSeconds = 30.0;

class HudLandingTracker {
   public:
    // tickOnScreen: the tick when the jump was asked for.
    void Start(int shotTick, int tickOnScreen);
    // A jump with its own landing (a kill's, hud_kills.h); anchorTick is what ShotTick() then says, for the logs.
    void Start(const HudLanding& landing, int anchorTick, int tickOnScreen);
    void Stop() { isActive_ = false; }
    bool IsActive() const { return isActive_; }
    const HudLanding& Landing() const { return landing_; }
    int ShotTick() const { return shotTick_; }
    // Once per frame. isSeek: this frame's tick jumped (back, or forward by more than a few ticks).
    HudLandingStep Update(int tick, bool isSeek, bool isSkipping, bool isPaused, double secondsSinceStart);

   private:
    bool isActive_ = false;
    HudLanding landing_;
    int shotTick_ = -1;
    bool isFresh_ = false;  // the frame that asked: the seek runs from a later one
    bool needsSeek_ = false;
    bool hasSeenSeek_ = false;
    bool hasReachedLeadIn_ = false;
};
