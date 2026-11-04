#pragma once

#include <cstdint>

#include "hud_panel_model.h"
#include "hud_shots.h"
#include "hud_tally.h"
#include "imgui.h"

// The cs-demo-ui panel, drawn in the buttons overlay's window (ui/buttons_panel.cpp's slot): same position convar,
// dragging, scale and background opacity.

// Everything the panel draws for one frame. Built on the game thread, copied whole to the render thread.
struct HudPanelFrame {
    bool hasPlayer = false;
    float speed = 0.f;
    bool isSpeedNetworked = false;
    bool showsThreshold = false;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool isScoped = false;  // the pawn is scoped in (m_bIsScoped)
    int isOnGround = 1;  // 1, 0, or -1 unknown (measurement spec G5)
    char weaponName[40] = {};
    bool hasInputData = false;  // the decoder has a baseline for this player's buttons
    uint64_t buttons = 0;
    HudSpeedHistory history;
    HudShotTracker shots;  // markers on the graph, and the shot row
    HudFirstShotCounts firstShots;  // the first-shot count and streak (measurement spec G12)
    float tickInterval = 1.f / 64.f;
    // Slow motion (HudTickClock): the speed of the tick before, and how far playback is from it to this one. The
    // render thread draws speed, bar and graph at that point; keys, shots and verdicts stay on the tick.
    float previousSpeed = 0.f;
    float tickFraction = 1.f;
};

// Game thread: publishes the frame the render thread draws next.
void HudPublishPanelFrame(const HudPanelFrame& frame);

struct HudPanelStyle {
    float fractionX;  // the panel's right middle point, as fractions of the display size
    float fractionY;
    bool isHighlighted;
    float backgroundOpacity;
    float scale;  // on top of the 1080p-relative scale
};

struct HudPanelLayout {
    ImVec2 position;
    ImVec2 size;
};

// Render thread: draws the last published frame.
HudPanelLayout DrawHudPanel(const HudPanelStyle& style, ImVec2 displaySize);
