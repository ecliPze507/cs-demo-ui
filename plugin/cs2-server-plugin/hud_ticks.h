#pragma once

#include <cmath>

constexpr float kHudDefaultTickInterval = 1.f / 64.f;

constexpr int kHudMaxTickJump = 32;

inline float HudTickIntervalOrDefault(float tickInterval) {
    return tickInterval > 0.f ? tickInterval : kHudDefaultTickInterval;
}

// CS2 runs at 64 ticks, CS:GO's demos at up to 128. Rings that keep a span of time are sized for the highest rate.
#ifdef HUD_CSGO
constexpr int kHudMaxTickRate = 128;
#else
constexpr int kHudMaxTickRate = 64;
#endif

// The rules' windows are counted at 64 ticks: the same span of time at the demo's rate.
inline int HudScaledTicks(int ticksAt64, float tickInterval) {
    return (int)std::lround(ticksAt64 * (double)kHudDefaultTickInterval / HudTickIntervalOrDefault(tickInterval));
}

// Numbered as CMsgServerUserCmd.server_tick_executed.
inline int HudSimulationTick(float simulationTime, float tickInterval) {
    return (int)std::lround(simulationTime / tickInterval);
}

struct HudShownTickReading {
    bool isHltv = false;
    bool isAlive = false;
    int pawnIndex = -1;
    bool hasSimulationTime = false;
    float simulationTime = 0.f;
};

inline bool HudIsSimulationTimeSet(bool hasTime, float time) { return hasTime && std::isfinite(time) && time > 0.f; }

// TrueView runs the spectated player ahead, so the others' times come first (finding 50). By pawn index: a bot has no
// Steam ID.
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
