#pragma once

#include <cstdint>

#include "hud_csv_rows.h"

class HudShotTracker;
class HudSpeedHistory;
struct HudSnapshot;

// Next to cs2.exe:
//   hud-ticks.csv    the spectated player per new demo tick, again after a frame without a player
//   hud-players.csv  every alive player per new demo tick
//   hud-frames.csv   the spectated player per frame, at timescales up to kHudSmoothMaxTimeScale
//   hud-undrawn.csv  ticks the game drew no frame on
//   hud-shots.csv    one player's shots per update, as the first-shot tally took them
//   hud-drawn.csv    with HUD_DEV_DRAWN=1, the spectated player per frame, just before drawing
//   hud-graph.csv    the drawn graph and shot tracker; reason: restore, after-restore, or tick (HUD_DEV_GRAPH_DUMPS)

void HudCsvOnFrameStart();
bool HudCsvIsEnabled();
void HudCsvWriteRow(const HudSnapshot& snapshot);
void HudCsvWriteFrameRow(const HudSnapshot& snapshot);
void HudCsvWriteUndrawnRow(int tick, uint64_t steamId, int keysTick, bool hasButtons, uint64_t buttons);
void HudCsvWriteShotRow(const HudShotRow& row);
bool HudCsvIsDrawnLogOn();
void HudCsvWriteDrawnRow(const HudDrawnRow& row);
void HudCsvWriteGraphDump(const char* reason, int frameTick, uint64_t steamId, const HudSpeedHistory& history,
                          const HudShotTracker& tracker);
bool HudCsvTakeProbeTick(int tick);
void HudCsvWriteProbeRow(const HudProbeRow& row);
void HudCsvOnDemoStopped();
