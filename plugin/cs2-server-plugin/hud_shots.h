#pragma once

#include <cstddef>
#include <cstdint>

// Shot feedback: was each shot of the spectated player fired at accurate speed, on the ground? Pure, so the unit tests
// use it.
//
// A shot is the active weapon's magazine (m_iClip1) going down. It's read when a network update ends, like the active
// weapon (hud_state.cpp), because TrueView's re-simulation at frame start can fire a shot a few ticks early and then
// take it back, which would count it twice.
//
// A shot fired on the tick a reload ends would take the magazine from empty to one short of full in one update: up,
// like a plain reload. The weapon's m_fLastShotTime changes with every shot, so a magazine going up while it changed
// counts as one shot. A guard: not seen in a demo yet (the miss that suggested it was a click on an empty magazine,
// docs/validation.md finding 15). A click on an empty magazine moves m_fLastShotTime too, but not the magazine, so it
// isn't a shot here either.

// The magazine dropping by more than this in one update isn't shots (no weapon fires that fast); it's a state jump.
constexpr int kHudMaxShotsPerUpdate = 5;
// Updates further apart than this (a seek, a skipped stretch) start over instead of counting the difference as shots.
constexpr int kHudMaxShotUpdateTicks = 8;

// Turns the magazine count, seen at each network update, into shots.
class HudShotDetector {
public:
    // pawnIndex and weapon identify whose magazine this is (weapon: the active weapon's entity handle). Returns the
    // shots fired since the previous update; 0 after a switch of player or weapon, a reload, or a jump in ticks.
    // hasLastShotTime false: the field isn't readable, the magazine alone counts.
    int Update(int demoTick, int pawnIndex, uint32_t weapon, int clip, bool hasLastShotTime = false,
               float lastShotTime = 0.f);
    void Reset();
    // The weapon whose magazine it follows for this pawn, so a caller can read it once more when the player switches
    // (a shot on the tick of the switch went down in that magazine, hud_state.cpp).
    bool IsFollowing(int pawnIndex) const { return hasBaseline_ && pawnIndex == pawnIndex_; }
    uint32_t Weapon() const { return weapon_; }

private:
    bool hasBaseline_ = false;
    int tick_ = 0;
    int pawnIndex_ = 0;
    uint32_t weapon_ = 0;
    int clip_ = 0;
    bool hasLastShotTime_ = false;
    float lastShotTime_ = 0.f;
};

enum class HudShotVerdict : uint8_t {
    Accurate,  // on the ground, at or below the weapon's accuracy threshold (HudIsAccurateSpeed)
    Moving,    // on the ground, above it
    InAir,     // airborne: inaccurate whatever the speed
    Unknown,   // the ground state couldn't be read: neither accurate nor not (measurement spec G5)
};

// isOnGround: 1 on the ground, 0 in the air, -1 unknown.
HudShotVerdict HudShotVerdictFor(float speed, float threshold, int isOnGround);
const char* HudShotVerdictName(HudShotVerdict verdict);

// Shots less than this many ticks apart (250 ms at 64 ticks) form one burst; the panel describes its first shot.
constexpr int kHudBurstGapTicks = 16;
// A moving shot's timing waits this long for the player to become accurate (0.5 s at 64 ticks), then says
// "no stop within 0.5 s".
constexpr int kHudLateStopTicks = 32;
// Shots kept for the graph's markers: more than fit in its 128 ticks with the fastest-firing weapon.
constexpr int kHudShotMarkers = 48;
// Bursts whose first-shot verdict the panel's streak strip shows, newest last (hud_tally.h).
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

// The limit a shot is judged by: the weapon's on the tick before the shot, as it was fired. A sniper rifle drops its
// scope on the tick it fires (judged unscoped, a scoped AWP shot at 50 u/s read accurate), and a player can switch
// to a grenade on that tick (the shot was dropped as "not a gun", 4 Nov 2026).
struct HudShotLimit {
    bool hasThreshold = false;
    float threshold = 0.f;
};

constexpr int kHudTimingPending = -1;
constexpr int kHudKeptMoving = -2;
// The ground state was unknown at the shot, or before the player became accurate: no timing to give.
constexpr int kHudTimingUnknown = -3;

// Follows the spectated player tick by tick: the markers for the graph and the summary for the shot row.
class HudShotTracker {
public:
    // Once per demo tick shown, in order. shots: shots seen since the previous call (HudShotDetector). hasThreshold
    // false (knife, grenade, Zeus, unknown weapon) ignores the shots: there's no accurate speed to compare with. A
    // repeated tick adds its shots to that tick. isOnGround: 1, 0 or -1 unknown; an unknown tick is never accurate,
    // and the next accurate stretch's start counts as unknown.
    void Update(int tick, float speed, float threshold, bool hasThreshold, int isOnGround, int shots);
    // The same, with the shots judged by shotLimit instead of this tick's threshold.
    void Update(int tick, float speed, float threshold, bool hasThreshold, int isOnGround, int shots,
                HudShotLimit shotLimit);
    // A seek or a new player: forgets everything.
    void Clear();

    const HudShotSummary& Summary() const { return summary_; }
    int MarkerCount() const { return markerCount_; }
    // 0 is the oldest kept marker.
    const HudShotMarker& Marker(int i) const;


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
    bool wasGroundUnknown_ = false;  // the previous tick's ground state wasn't known
};

// The shot row's timing text, e.g. "stopped 47 ms before", "31 ms too early", "no stop within 0.5 s". Empty while it
// isn't known yet, or when it can't be (accurate since before tracking started).
void HudFormatShotTiming(const HudShotSummary& summary, float tickInterval, char* out, size_t size);
