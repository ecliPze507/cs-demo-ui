#pragma once

#include <cstdint>
#include <string>

#include "hud_history_file.h"
#include "hud_panel_frame.h"
#include "hud_state.h"

struct HudReviewFrame {
    const HudSnapshot& snapshot;
    bool isSeek;
    const std::wstring& historyFilePath;
    const HudHistoryFile& historyFile;
    bool (*fileOffset)(int tick, int* offset);
    // How far the server's tick count is ahead of the demo's.
    bool (*shownLead)(int tick, int* lead);
};

void HudStartFollow();
void HudUpdateFollow(const HudReviewFrame& frame);
void HudUpdateReview(const HudReviewFrame& frame, HudPanelFrame& panel);
void HudReviewOnDemoStop();

// Above 1x the game skips ticks (measurement spec G15).
bool HudResumeAtMostRealTime(float timeScale);

void HudRequestBadShotStep(int direction);
// One tick forward or back, paused after it.
void HudRequestTickStep(int direction);
void HudRequestShotReplay(int demoTick);
void HudRequestKillView(bool isVictim);
void HudRequestKillSheet();
