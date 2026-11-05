#pragma once

#include <cstdint>

#include "hud_panel_layout.h"
#include "hud_panel_model.h"
#include "hud_shots.h"
#include "hud_tally.h"
#include "imgui.h"

// The cs-demo-ui panel, drawn in the buttons overlay's window (ui/buttons_panel.cpp's slot): same position convar,
// dragging, scale and background opacity. The keys panel is drawn next to it with its own position (hud_keys_pos).

// Whether the panel can step through bad shots: there's no history file (the buttons aren't drawn), it isn't indexed
// or lined up with the demo yet (drawn dim), or it is.
enum class HudBadShotState : uint8_t { NoFile, NotReady, Ready };

// Everything the panel draws for one frame. Built on the game thread, copied whole to the render thread.
struct HudPanelFrame {
    bool hasPlayer = false;
    float speed = 0.f;
    bool isSpeedNetworked = false;
    bool showsThreshold = false;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool isScoped = false;  // the pawn is scoped in (m_bIsScoped)
    int isOnGround = 1;     // 1, 0, or -1 unknown (measurement spec G5)
    char weaponName[40] = {};
    bool hasInputData = false;  // the decoder has a baseline for this player's buttons
    uint64_t buttons = 0;
    HudSpeedHistory history;
    HudShotTracker shots;           // markers on the graph, and the shot row
    HudFirstShotCounts firstShots;  // the first-shot count and streak (measurement spec G12)
    float tickInterval = 1.f / 64.f;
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
    // Jumping between bad shots (hud_shot_index.h), drawn with the controls: ◁ 4/17 ▷.
    HudBadShotState badShotState = HudBadShotState::NoFile;
    int badShotCount = 0;
    int badShotPosition = 0;  // the "4"
    bool hasPreviousBadShot = false;
    bool hasNextBadShot = false;
    // Paused where a jump landed (◁ ▷ or a marker click): the shot it went to, which the shot row stays on
    // (HudLandedBurst). -1 otherwise.
    int landedShotTick = -1;
};

// Game thread: publishes the frame the render thread draws next.
void HudPublishPanelFrame(const HudPanelFrame& frame);

struct HudPanelStyle {
    float fractionX;  // the panel's right middle point, as fractions of the display size
    float fractionY;
    bool isHighlighted;
    float backgroundOpacity;
    float scale;  // on top of the 1080p-relative scale
    // The cursor is out and over the game (CS2's demo controls, a menu): the panel draws its controls. Hidden while the
    // mouse turns the camera, so watching and recordings show the panel without them.
    bool isMouseUsable = false;
    float cursorX = 0.f;  // display pixels, when isMouseUsable
    float cursorY = 0.f;
    HudControl activeControl = HudControl::None;  // pressed, or being dragged
    int activeMarkerTick = -1;                    // the shot pressed, when activeControl is ShotMarker
};

struct HudPanelLayout {
    ImVec2 position;
    ImVec2 size;
    float scale = 1.f;  // display pixels per panel unit
    float tickInterval = 1.f / 64.f;
    HudPanelGeometry geometry;  // in panel units, for hit testing the controls
    // The shots on the graph, in panel units, for a click on one (HudMarkerAt).
    int markerCount = 0;
    HudMarkerHit markers[kHudShotMarkers];
    // ◁ ▷ were drawn: without a history file or a player they aren't, and their place takes no click.
    bool hasBadShotControls = false;
};

// Render thread: draws the last published frame.
HudPanelLayout DrawHudPanel(const HudPanelStyle& style, ImVec2 displaySize);

// The keys panel (hud_keyboard): the keys held right now, in a panel of its own that is dragged apart from the main
// one. Same scale and frame as the main panel.
struct HudKeysPanelStyle {
    float fractionX;  // the keys panel's right middle point, as fractions of the display size
    float fractionY;
    bool isDocked;  // never moved: it sits right under the main panel and follows it, and fractionX/Y are unused
    bool isHighlighted;
    float scale;
};

struct HudKeysPanelLayout {
    ImVec2 position;
    ImVec2 size;  // zero while hidden
};

// Render thread, right after DrawHudPanel (its frame, and its rect for docking).
HudKeysPanelLayout DrawHudKeysPanel(const HudKeysPanelStyle& style, const HudPanelLayout& mainPanel,
                                    ImVec2 displaySize);
