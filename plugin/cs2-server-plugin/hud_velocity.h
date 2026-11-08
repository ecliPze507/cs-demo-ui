#pragma once

#include <cmath>
#include <cstdint>

#include "hud_ticks.h"

// Speed from m_vecServerVelocity, else from position changes over at least kHudDeltaMinTicks: positions are
// interpolated, and TrueView re-simulates the spectated player, so one-tick deltas jitter.

inline float HudHorizontalSpeed(float x, float y) { return std::sqrt(x * x + y * y); }

constexpr float kHudMaxAxisSpeed = 3500.f;
// Pro GOTV demos skip a snapshot at times: gaps of 12-13 ticks.
constexpr int kHudStationaryTicks = 16;
constexpr int kHudDeltaWindow = 8;
// One pro GOTV snapshot interval.
constexpr int kHudDeltaMinTicks = 6;
// Over this speed CS2's friction can't turn a step back within a tick: such a step is a prediction correction.
constexpr float kHudReversalMinSpeed = 100.f;
// Older demos declare m_vecServerVelocity but never fill it.
constexpr int kHudEmptyFieldSnapshots = 8;
constexpr float kHudEmptyFieldMinDeltaSpeed = 30.f;

enum class HudSpeedSource : uint8_t {
    None,
    Networked,
    Delta,
    Zero,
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
    float speed = 0.f;
    HudSpeedSource source = HudSpeedSource::None;
    float networkedSpeed = -1.f;
    float deltaSpeed = -1.f;
    bool isNetworkedTrusted = false;
};

class HudVelocityTracker {
   public:
    explicit HudVelocityTracker(float tickInterval = kHudDefaultTickInterval) : tickInterval_(tickInterval) {}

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
    const Sample& SampleAt(int age) const;
    bool IsRollback(const HudVelocityInput& input) const;

    float tickInterval_;
    HudVelocityResult result_;

    bool hasLastTick_ = false;
    int lastTick_ = 0;
    int pawnIndex_ = -1;
    bool hasInterpolationFrame_ = false;
    uint8_t interpolationFrame_ = 0;

    Sample samples_[kHudDeltaWindow] = {};
    int sampleCount_ = 0;
    int newest_ = 0;
    float deltaSpeed_ = -1.f;
    bool hasLastStep_ = false;
    bool wasLastSkipped_ = false;
    float lastStepVx_ = 0.f, lastStepVy_ = 0.f;

    NetworkedState networkedState_ = NetworkedState::Unknown;
    int emptyFieldSnapshots_ = 0;
};
