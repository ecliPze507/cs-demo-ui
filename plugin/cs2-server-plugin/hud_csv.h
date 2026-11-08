#pragma once

#include <cstdint>

#include "hud_csv_rows.h"

class HudShotTracker;
class HudSpeedHistory;
struct HudSnapshot;

// Logs of what the HUD reads, for comparing against an offline parser (Implementation scope, test harness). Turned on
// by the hud_csv convar, or by the HUD_CSV=1 environment variable when the game starts (the developer console may be
// off). Next to cs2.exe, with their rows in hud_csv_rows.h:
//   hud-ticks.csv    the spectated player, one row per new demo tick
//   hud-players.csv  every alive player, one row per player per new demo tick (tests T1, T4)
//   hud-frames.csv   in slow motion only (timescale up to kHudSmoothMaxTimeScale), the spectated player, one row per
//                    frame: what the panel draws between two ticks (measurement spec G4)
//   hud-undrawn.csv  a tick the game drew no frame on, filled in the key lanes from the decoder (G13)
//   hud-shots.csv    one player's shots at one update, as the first-shot tally took them (G12)
//   hud-drawn.csv    with HUD_DEV_DRAWN=1 (hud_dev.h): the spectated player, one row per frame, read as it's about to
//                    be drawn (HudDrawnRow)
//   hud-graph.csv    the whole graph and shot tracker as the panel draws them on a frame. reason: "restore" (just
//                    rebuilt after a seek or a switch of player, hud_history_store.h), "after-restore", or "tick" (a
//                    tick HUD_DEV_GRAPH_DUMPS asks for). For checking a rebuilt graph against the one watching left
//                    (tools/compare_graph.py).

void HudCsvOnFrameStart();
bool HudCsvIsEnabled();
void HudCsvWriteRow(const HudSnapshot& snapshot);
void HudCsvWriteFrameRow(const HudSnapshot& snapshot);
void HudCsvWriteUndrawnRow(int tick, uint64_t steamId, int keysTick, bool hasButtons, uint64_t buttons);
void HudCsvWriteShotRow(const HudShotRow& row);
// True while hud-drawn.csv is written: the CSV logs and HUD_DEV_DRAWN=1.
bool HudCsvIsDrawnLogOn();
void HudCsvWriteDrawnRow(const HudDrawnRow& row);
void HudCsvWriteGraphDump(const char* reason, int frameTick, uint64_t steamId, const HudSpeedHistory& history,
                          const HudShotTracker& tracker);
// True once per new tick while logging: the caller then writes that tick's probe rows.
bool HudCsvIsProbing(int tick);
void HudCsvWriteProbeRow(const HudProbeRow& row);
void HudCsvOnDemoStopped();
