#pragma once

#include <cstdint>

struct HudSnapshot;

// Per-tick logs of what the HUD reads, for comparing against an offline parser (Implementation scope, test harness).
// Turned on by the hud_csv convar, or by the HUD_CSV=1 environment variable when the game starts (the developer
// console may be off). Next to cs2.exe:
//   hud-ticks.csv    the spectated player, one row per new demo tick
//   hud-players.csv  every alive player, one row per player per new demo tick (tests T1, T4)
//   hud-frames.csv   in slow motion only, the spectated player, one row per frame (measurement spec G4)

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
    // Key timing (M4): when this tick's snapshot was simulated, and the keys the HUD would show for this player.
    bool hasSimulationTime = false;
    float simulationTime = 0.f;
    uint64_t buttons = 0;
    bool hasButtons = false;
};

void HudCsvOnFrameStart();
bool HudCsvIsEnabled();
void HudCsvWriteRow(const HudSnapshot& snapshot);
// Every frame in slow motion (timescale up to kHudSmoothMaxTimeScale), to hud-frames.csv: what the panel draws
// between two ticks.
// A tick the game drew no frame on, filled in the key lanes from the decoder (measurement spec G13): hud-undrawn.csv.
// One player's shots at one update, as the first-shot tally took them (measurement spec G12): hud-shots.csv.
// source: "watched" (the spectated player, from the shot row) or "background" (everyone else). speed -1: unknown.
struct HudShotRow {
    int tick = 0;
    uint64_t steamId = 0;
    int round = -1;
    int shots = 0;
    float speed = -1.f;
    float threshold = 0.f;
    int isOnGround = -1;
    const char* verdict = "";
    const char* source = "";
    const char* record = "";  // added, replaced, duplicate
    // G15: the weapon's m_fLastShotTime and the shooter's m_flSimulationTime at the network update, -1 unknown.
    float lastShotTime = -1.f;
    float simulationTime = -1.f;
    bool isTickRead = true;  // false: the game never read the shot's tick, the verdict is from the readings around it
    // Appended columns verdict_source and cause (hud_game_shot.h): "fb" when the game's record decided the verdict,
    // else "speed"; a recovering shot's cause ("landing", "drew", "scoped"), else empty.
    const char* verdictSource = "";
    const char* cause = "";
    // Appended column facts (HudJudgeLiveShot): "file" (the history file's shot table), "extra" (the ticks read, with
    // Extra's attack time for the punch), "live" (the ticks read).
    const char* facts = "";
};
void HudCsvWriteShotRow(const HudShotRow& row);

void HudCsvWriteUndrawnRow(int tick, uint64_t steamId, int keysTick, bool hasButtons, uint64_t buttons);

void HudCsvWriteFrameRow(const HudSnapshot& snapshot);
// The whole graph and shot tracker as the panel draws them on this frame, to hud-graph.csv: one row per tick of the
// graph, per shot marker, and the last burst. reason: "restore" (just rebuilt after a seek or a switch of player,
// hud_history_store.h) or "tick" (a tick HUD_DEV_GRAPH_DUMPS asks for). For checking a rebuilt graph against the one
// watching left (tools/compare_graph.py).
class HudSpeedHistory;
class HudShotTracker;
void HudCsvWriteGraphDump(const char* reason, int frameTick, uint64_t steamId, const HudSpeedHistory& history,
                          const HudShotTracker& tracker);
// True once per new tick while logging: the caller then writes that tick's probe rows.
bool HudCsvIsProbing(int tick);
void HudCsvWriteProbeRow(const HudProbeRow& row);
void HudCsvOnDemoStopped();
