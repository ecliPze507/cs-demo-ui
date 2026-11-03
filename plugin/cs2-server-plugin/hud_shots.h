#pragma once

#include <cstddef>
#include <cstdint>

// Shot feedback: was each shot of the spectated player fired at accurate speed, on the ground? Pure, so the unit tests
// use it.
//
// A shot is the active weapon's magazine (m_iClip1) going down. It's read when a network update ends, like the active
// weapon (hud_state.cpp), because TrueView's re-simulation at frame start can fire a shot a few ticks early and then
// take it back, which would count it twice.

// The magazine dropping by more than this in one update isn't shots (no weapon fires that fast); it's a state jump.
constexpr int kHudMaxShotsPerUpdate = 5;
// Updates further apart than this (a seek, a skipped stretch) start over instead of counting the difference as shots.
constexpr int kHudMaxShotUpdateTicks = 8;

// Turns the magazine count, seen at each network update, into shots.
class HudShotDetector {
public:
    // pawnIndex and weapon identify whose magazine this is (weapon: the active weapon's entity handle). Returns the
    // shots fired since the previous update; 0 after a switch of player or weapon, a reload, or a jump in ticks.
    int Update(int demoTick, int pawnIndex, uint32_t weapon, int clip);
    void Reset();

private:
    bool hasBaseline_ = false;
    int tick_ = 0;
    int pawnIndex_ = 0;
    uint32_t weapon_ = 0;
    int clip_ = 0;
};

enum class HudShotVerdict : uint8_t {
    Accurate,  // on the ground, at or below the weapon's accuracy threshold (HudIsAccurateSpeed)
    Moving,    // on the ground, above it
    InAir,     // airborne: inaccurate whatever the speed
};

HudShotVerdict HudShotVerdictFor(float speed, float threshold, bool isOnGround);
const char* HudShotVerdictName(HudShotVerdict verdict);

// Shots less than this many ticks apart (250 ms at 64 ticks) form one burst; the panel describes its first shot.
constexpr int kHudBurstGapTicks = 16;
// A moving shot's timing waits this long for the player to become accurate (0.5 s at 64 ticks), then says
// "no stop within 0.5 s".
constexpr int kHudLateStopTicks = 32;
// Shots kept for the graph's markers: more than fit in its 128 ticks with the fastest-firing weapon.
constexpr int kHudShotMarkers = 48;
// Bursts whose first-shot verdict the panel's streak strip shows, newest last.
constexpr int kHudBurstHistory = 12;

struct HudShotMarker {
    int tick;
    float speed;
    HudShotVerdict verdict;
};

// The first shot of the latest burst, for the panel's shot row.
struct HudShotSummary {
    bool hasShot = false;
    int tick = -1;
    float speed = 0.f;
    float threshold = 0.f;
    HudShotVerdict verdict = HudShotVerdict::Accurate;
    int burstShots = 0;
    // Accurate shot: ticks since the player became accurate (on the ground, at or below the threshold); -1 when that
    // was before tracking started.
    int ticksAccurateBefore = -1;
    // Moving or airborne shot: ticks until the player became accurate; kHudTimingPending until then, kHudKeptMoving
    // after kHudLateStopTicks.
    int ticksUntilAccurate = -1;
};

constexpr int kHudTimingPending = -1;
constexpr int kHudKeptMoving = -2;

// Follows the spectated player tick by tick: the markers for the graph and the summary for the shot row.
class HudShotTracker {
public:
    // Once per demo tick shown, in order. shots: shots seen since the previous call (HudShotDetector). hasThreshold
    // false (knife, grenade, Zeus, unknown weapon) ignores the shots: there's no accurate speed to compare with. A
    // repeated tick adds its shots to that tick.
    void Update(int tick, float speed, float threshold, bool hasThreshold, bool isOnGround, int shots);
    // A seek or a new player: forgets everything.
    void Clear();

    const HudShotSummary& Summary() const { return summary_; }
    int MarkerCount() const { return markerCount_; }
    // 0 is the oldest kept marker.
    const HudShotMarker& Marker(int i) const;

    // First shots of bursts since the last Clear: how many, and how many of them were accurate.
    int BurstCount() const { return burstCount_; }
    int AccurateBurstCount() const { return accurateBurstCount_; }
    // The verdicts of the last kHudBurstHistory bursts' first shots; 0 is the oldest kept.
    int RecentBurstCount() const { return burstCount_ < kHudBurstHistory ? burstCount_ : kHudBurstHistory; }
    HudShotVerdict RecentBurst(int i) const;

private:
    HudShotMarker markers_[kHudShotMarkers] = {};
    int markerStart_ = 0;
    int markerCount_ = 0;
    HudShotSummary summary_;
    int lastShotTick_ = -1;
    int lastTick_ = -1;
    // The first tick of the current accurate stretch; -1 while not accurate. isAccurateSinceKnown is false when the
    // stretch began before tracking did.
    int accurateSinceTick_ = -1;
    bool isAccurateSinceKnown_ = false;
    HudShotVerdict bursts_[kHudBurstHistory] = {};
    int burstCount_ = 0;
    int accurateBurstCount_ = 0;
};

// The shot row's timing text, e.g. "stopped 47 ms before", "31 ms too early", "no stop within 0.5 s". Empty while it
// isn't known yet, or when it can't be (accurate since before tracking started).
void HudFormatShotTiming(const HudShotSummary& summary, float tickInterval, char* out, size_t size);
