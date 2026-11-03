#pragma once

#include <cstdint>

struct HudSnapshot;

// Per-tick logs of what the HUD reads, for comparing against an offline parser (Implementation scope, test harness).
// Turned on by the hud_csv convar, or by the HUD_CSV=1 environment variable when the game starts (the developer
// console may be off). Next to cs2.exe:
//   hud-ticks.csv    the spectated player, one row per new demo tick
//   hud-players.csv  every alive player, one row per player per new demo tick (tests T1, T4)

struct HudProbeRow {
    int tick = 0;
    uint64_t steamId = 0;
    int pawnIndex = 0;
    float position[3] = {};
    bool hasServerVelocity = false;
    float serverVelocity[3] = {};
    int interpolationFrame = -1;
    const char* weaponClassName = nullptr;
    int weaponMode = -1;
    int isScoped = -1;
};

void HudCsvOnFrameStart();
bool HudCsvIsEnabled();
void HudCsvWriteRow(const HudSnapshot& snapshot);
// True once per new tick while logging: the caller then writes that tick's probe rows.
bool HudCsvIsProbing(int tick);
void HudCsvWriteProbeRow(const HudProbeRow& row);
void HudCsvOnDemoStopped();
