#pragma once

#include <cstdint>

#include "hud_csv_rows.h"

class HudShotTracker;
class HudSpeedHistory;
struct HudSnapshot;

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
