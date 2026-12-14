#pragma once

#include <cstdint>
#include <string>

#include "hud_history_file.h"
#include "hud_panel_frame.h"
#include "hud_settings.h"
#include "hud_state.h"

struct HudReviewFrame {
    const HudFrameReading& snapshot;
    bool isSeek;
    const std::wstring& historyFilePath;
    const HudHistoryFile& historyFile;
    bool (*fileOffset)(int tick, int* offset);
    bool (*shownLead)(int tick, int* lead);
};

void HudStartFollow();
void HudUpdateFollow(const HudReviewFrame& frame);
void HudUpdateReview(const HudReviewFrame& frame, HudPanelFrame& panel);
void HudReviewOnDemoStop();

bool HudResumeAtMostRealTime(float timeScale);

void HudRequestStep(HudStepMode mode, int direction);
void HudRequestTickStep(int direction);
void HudRequestShotReplay(int demoTick);
void HudRequestKillView(bool isVictim);
void HudRequestKillerPov();
