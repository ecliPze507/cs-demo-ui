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

// One player's reading for the tick on screen (HudReadShownTick).
struct HudShownTickReading {
    bool isHltv = false;
    bool isAlive = false;
    int pawnIndex = -1;
    bool hasSimulationTime = false;
    float simulationTime = 0.f;
};

inline bool HudIsSimulationTimeSet(bool hasTime, float time) { return hasTime && std::isfinite(time) && time > 0.f; }

// The tick on screen from the players' readings (finding 50): the latest simulation time among the alive players other
// than SourceTV and the spectated pawn (left out by index: a bot has no Steam ID); else the spectated player's own,
// which TrueView can run ahead (*isOwn). False when neither has one.
inline bool HudShownTickOf(const HudShownTickReading* players, int count, int spectatedPawnIndex, bool hasOwnTime,
                           float ownTime, float tickInterval, int* tick, bool* isOwn) {
    bool found = false;
    float latest = 0.f;
    for (int i = 0; i < count; i++) {
        const HudShownTickReading& player = players[i];
        if (player.isHltv || !player.isAlive || player.pawnIndex == spectatedPawnIndex ||
            !HudIsSimulationTimeSet(player.hasSimulationTime, player.simulationTime)) {
            continue;
        }
        if (!found || player.simulationTime > latest) {
            latest = player.simulationTime;
            found = true;
        }
    }
    if (isOwn != nullptr) {
        *isOwn = !found;
    }
    if (!found) {
        if (!HudIsSimulationTimeSet(hasOwnTime, ownTime)) {
            return false;
        }
        latest = ownTime;
    }
    *tick = HudSimulationTick(latest, tickInterval);
    return true;
}
