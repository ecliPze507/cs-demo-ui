#pragma once

#include <cmath>

// The demo's tick length until it's known, and wherever a file or caller has none: 64 ticks a second.
constexpr float kHudDefaultTickInterval = 1.f / 64.f;

// A forward jump larger than this is a seek, not playback.
constexpr int kHudMaxTickJump = 32;

inline float HudTickIntervalOrDefault(float tickInterval) {
    return tickInterval > 0.f ? tickInterval : kHudDefaultTickInterval;
}

// The tick of a simulation time (m_flSimulationTime), the numbering of the user commands and the shot rules' ticks.
inline int HudSimulationTick(float simulationTime, float tickInterval) {
    return (int)std::lround(simulationTime / tickInterval);
}
