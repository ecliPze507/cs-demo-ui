#pragma once

#include <cstdint>

#include "hud_panel_model.h"
#include "hud_shots.h"
#include "hud_speed_history.h"
#include "hud_ticks.h"

// Whether the panel can step through bad shots: there's no history file (the buttons aren't drawn), it isn't indexed
// or lined up with the demo yet (drawn dim), or it is.
enum class HudBadShotState : uint8_t { NoFile, NotReady, Ready };

// The menu's "Write kill sheet" (hud_kill_sheet.h; kill review, 6 Nov 2026: "add a button ... so we don't export
// every time"): not possible (no sheet path from the launcher, or the history file isn't indexed or has no kills),
// ready, being written, or how the last press went.
enum class HudKillSheetState : uint8_t { Unavailable, Ready, Writing, Written, WrittenToAppData, AlreadyThere, Failed };

// Everything the panel draws for one frame. Built on the game thread, copied whole to the render thread.
struct HudPanelFrame {
    bool hasPlayer = false;
    float speed = 0.f;
    bool showsThreshold = false;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool isScoped = false;         // the pawn is scoped in (m_bIsScoped)
    int isOnGround = 1;            // 1, 0, or -1 unknown (measurement spec G5)
    float velocityModifier = 1.f;  // a hit's slowdown on the tick shown, 1 none or unknown
    char weaponName[40] = {};
    bool hasInputData = false;  // the decoder has a baseline for this player's buttons
    uint64_t buttons = 0;
    HudSpeedHistory history;
    HudShotTracker shots;  // markers on the graph, and the shot row
    float tickInterval = kHudDefaultTickInterval;
    // Slow motion (HudTickClock): the speed of the tick before, and how far playback is from it to this one. The
    // render thread draws speed, bar and graph at that point; keys, shots and verdicts stay on the tick.
    float previousSpeed = 0.f;
    float tickFraction = 1.f;
    // What a CS2 update left the HUD unable to read (hud_fields.h): the header's note ("hits off"), a limit that
    // can't be known (a scoped gun without the scope flag or mode: judged unknown, as the ground state in G5), shots
    // that can't be read, and players that can't be read at all (a required field is missing).
    char fieldsOff[64] = {};
    bool isLimitUnknown = false;
    bool areShotsOff = false;
    bool arePlayersUnreadable = false;
    // The steps, drawn with the controls: ◁ 4/17 ▷ through the bad shots (hud_shot_index.h), or, with isKillSteps,
    // ◁ KILL 14/183 ▷ through the kills (hud_kills.h). The badShot fields are the steps' in either case.
    bool isKillSteps = false;
    HudBadShotState badShotState = HudBadShotState::NoFile;
    int badShotCount = 0;
    int badShotPosition = 0;  // the "4"
    bool hasPreviousBadShot = false;
    bool hasNextBadShot = false;
    // A kill landed on (◁ ▷ with isKillSteps), while playback is around it: its line above the buttons, shown with the
    // controls. "R14 1:37", the killer and the victim (an arrow drawn between), "M4A4 · HS"; and whose eyes the
    // camera is in.
    bool hasKillLine = false;
    char killLineLeft[24] = {};
    char killKiller[48] = {};
    char killVictim[48] = {};
    char killLineRight[64] = {};
    bool isVictimView = false;
    // Paused where a jump landed (◁ ▷ or a marker click): the shot it went to, which the shot row stays on
    // (HudLandedBurst). -1 otherwise.
    int landedShotTick = -1;
    HudKillSheetState killSheet = HudKillSheetState::Unavailable;
};

// One tick of the spectated player as the panel shows it: read in the game (hud_state.cpp) or logged (hud_preview).
struct HudPanelReading {
    int tick = -1;
    float speed = 0.f;
    bool showsThreshold = false;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool isScoped = false;
    const char* weaponClassName = nullptr;
    uint64_t buttons = 0;
    bool hasButtons = false;
    int isOnGround = -1;  // as judged: -1 also when the limit is unknown
    bool isHit = false;
    int hitPunchMs = -1;           // the hit's aim punch (HudHistorySample::hitPunchMs)
    float velocityModifier = 1.f;  // m_flVelocityModifier: a hit's slowdown, 1 none or unknown (hud_hits.h)
};

// The readout and the graph's newest tick for this reading. shownTick: the tick shown last, -1 none; the speed blend
// starts from it on the next tick only.
void HudShowReading(const HudPanelReading& reading, int* shownTick, HudPanelFrame* frame);

// Game thread: publishes the frame the render thread draws next (hud_panel.cpp).
void HudPublishPanelFrame(const HudPanelFrame& frame);
