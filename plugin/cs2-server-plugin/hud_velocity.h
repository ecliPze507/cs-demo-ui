#pragma once

#include <cmath>
#include <cstdint>

#include "hud_ticks.h"

// Horizontal speed of the spectated player, from the networked velocity when the demo carries it and from the
// movement of the pawn otherwise. Pure logic, no SDK, so it is unit-tested without CS2.
//
// Rules (Implementation scope, "Velocity rules", after demoinfocs PR #709), adjusted after the first in-game run:
// 1. Use the networked m_vecServerVelocity once it has been seen filled for this pawn.
// 2. Otherwise divide the position change by the tick gap, over the shortest recent span of position changes covering
//    at least kHudDeltaMinTicks. Positions read in-game are interpolated, and under TrueView the spectated player is
//    re-simulated, so one-tick deltas jitter by tens of u/s and the simulation time can step backwards: it isn't used.
//    Pro GOTV demos send a snapshot every 6-7 ticks; there the span is one snapshot interval. Only ticks where the
//    position changed count, so snapshots every N ticks never under-report. Under TrueView the spectated player's
//    position is predicted every tick and every few ticks rolls back to the exact value of two ticks earlier; such
//    a repeat of a position already in the window is skipped, otherwise it reads as 50% or 150% of the real speed
//    (T2, 3 Nov 2026).
// 3. Report 0, never a spike, with no history, a dead or different pawn, a tick going backwards or jumping, a changed
//    interpolation frame (teleport, round restart) or any axis above kHudMaxAxisSpeed.
// 4. Hold the last value on frames without a new tick (pause, high frame rates).

// The speed the HUD shows: the velocity's horizontal length. The history file's alignment matches it bit for bit.
inline float HudHorizontalSpeed(float x, float y) { return std::sqrt(x * x + y * y); }

constexpr float kHudMaxAxisSpeed = 3500.f;
// More ticks than this without the pawn moving means it stands still, not that a snapshot is late. Pro GOTV demos
// snapshot every 6-7 ticks and occasionally skip one (gaps of 12-13 seen).
constexpr int kHudStationaryTicks = 16;
// Position changes kept for the delta speed, and the shortest span it is measured over: 94 ms at 64 tick, one
// snapshot interval in pro GOTV demos. Picked by replaying four logged runs (tests/replay.cpp): 4 ticks let
// TrueView prediction stalls and catch-ups through as 375 u/s spikes, 8 ticks lagged behind counter-strafes.
constexpr int kHudDeltaWindow = 8;
constexpr int kHudDeltaMinTicks = 6;
// Above this speed a step pointing backwards (more than 90 degrees from the previous one) is a prediction correction,
// not movement: stopping from 250 u/s takes several ticks of friction. Slower reversals (A/D strafing) count.
constexpr float kHudReversalMinSpeed = 100.f;
// The networked field counts as empty for this pawn after this many ticks reading 0 while the pawn moves faster than
// kHudEmptyFieldMinDeltaSpeed (older demos declare the field but never fill it).
constexpr int kHudEmptyFieldSnapshots = 8;
constexpr float kHudEmptyFieldMinDeltaSpeed = 30.f;

enum class HudSpeedSource : uint8_t {
    None,       // nothing known yet
    Networked,  // m_vecServerVelocity
    Delta,      // position change over the last few snapshots
    Zero,       // forced to 0 by a guard (rule 3)
};

const char* HudSpeedSourceName(HudSpeedSource source);

struct HudVelocityInput {
    int tick = 0;
    int pawnIndex = 0;
    bool isAlive = true;
    float x = 0.f, y = 0.f, z = 0.f;
    bool hasInterpolationFrame = false;
    uint8_t interpolationFrame = 0;
    bool hasNetworkedVelocity = false;
    float networkedX = 0.f, networkedY = 0.f, networkedZ = 0.f;
};

struct HudVelocityResult {
    float speed = 0.f;  // what the HUD shows
    HudSpeedSource source = HudSpeedSource::None;
    float networkedSpeed = -1.f;  // -1 when not available
    float deltaSpeed = -1.f;      // -1 when not available
    bool isNetworkedTrusted = false;
};

class HudVelocityTracker {
   public:
    explicit HudVelocityTracker(float tickInterval = kHudDefaultTickInterval) : tickInterval_(tickInterval) {}

    // Call once per frame. A frame in the same tick as the previous one returns the previous result.
    const HudVelocityResult& Update(const HudVelocityInput& input);
    void Reset();
    void SetTickInterval(float tickInterval) { tickInterval_ = tickInterval; }
    const HudVelocityResult& Last() const { return result_; }

   private:
    enum class NetworkedState : uint8_t { Unknown, Trusted, Empty };

    struct Sample {
        int tick;
        float x, y, z;
    };

    void ResetHistory(const HudVelocityInput& input);
    const Sample& SampleAt(int age) const;  // 0 = newest
    bool IsRollback(const HudVelocityInput& input) const;

    float tickInterval_;
    HudVelocityResult result_;

    bool hasLastTick_ = false;
    int lastTick_ = 0;
    int pawnIndex_ = -1;
    bool hasInterpolationFrame_ = false;
    uint8_t interpolationFrame_ = 0;

    // Ticks where the position changed, newest at samples_[newest_].
    Sample samples_[kHudDeltaWindow] = {};
    int sampleCount_ = 0;
    int newest_ = 0;
    float deltaSpeed_ = -1.f;
    // Velocity of the last accepted step, to recognize prediction corrections that step backwards.
    bool hasLastStep_ = false;
    bool wasLastSkipped_ = false;
    float lastStepVx_ = 0.f, lastStepVy_ = 0.f;

    NetworkedState networkedState_ = NetworkedState::Unknown;
    int emptyFieldSnapshots_ = 0;
};
