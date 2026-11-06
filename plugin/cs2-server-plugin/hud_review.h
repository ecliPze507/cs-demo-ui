#pragma once

#include <cstdint>
#include <string>

#include "hud_history_file.h"
#include "hud_panel_frame.h"
#include "hud_state.h"

// The review buttons: stepping through the followed player's bad shots in the whole demo (hud_shot_index.h) or the
// kills (hud_kills.h), landing on one, the kill sheet, and the camera on one player (hud_follow.h). Game thread, but
// for the requests.

// What the review reads of this frame.
struct HudReviewFrame {
    const HudSnapshot& snapshot;          // its tick: the tick on screen
    bool isSeek;                          // the tick jumped this frame
    const std::wstring& historyFilePath;  // HUD_HISTORY_FILE, empty without one
    const HudHistoryFile& historyFile;
    // The file's tick for a demo tick: file tick = demo tick + offset. False until the file lines up.
    bool (*fileOffset)(int tick, int* offset);
};

// A demo starts: the player hud-launcher names, if any, is followed.
void HudStartFollow();
// After the spectated player is read.
void HudUpdateFollow(const HudReviewFrame& frame);
// The counter, the ◁ ▷ buttons, the kill line and the kill sheet's menu row for this frame, and what the mouse asked
// for since the last.
void HudUpdateReview(const HudReviewFrame& frame, HudPanelFrame& panel);
void HudReviewOnDemoStop();

// Plays on, at 1x at most: at 2x or 4x the panel can't judge the shots it plays ("tick skipped, play slower"). Slow
// motion stays. timeScale: the playback's now. True when it slows down to 1x.
bool HudResumeAtMostRealTime(float timeScale);

// Mouse handlers (hud_overlay.cpp): land on the followed player's previous (-1) or next (1) bad shot in the whole
// demo (hud_shot_index.h), or on the shot at this demo tick (a click on the graph): played into from 1.5 s before, at
// 1x at most, and paused 0.5 s after. Done on the next frame, which has the shots and the tick on screen.
void HudRequestBadShotStep(int direction);
void HudRequestShotReplay(int demoTick);
// The kill line's views (hud_kills.h): replay the kill landed on through the victim's eyes, or the killer's again.
void HudRequestKillView(bool isVictim);
// The menu's "Write kill sheet": the sheet made when the demo was indexed, written where the launcher said
// (HUD_KILL_SHEET, next to the demo) on a thread of its own, never over one that's there (shared/kill_sheet.h).
void HudRequestKillSheet();
