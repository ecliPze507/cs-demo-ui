#pragma once

#include <cstdint>

#include "hud_panel_frame.h"
#include "hud_panel_layout.h"
#include "imgui.h"

struct HudPanelStyle {
    float fractionX;
    float fractionY;
    bool isHighlighted;
    float backgroundOpacity;
    float scale;
    bool showsControls = false;
    bool hasCursor = false;
    float cursorX = 0.f;
    float cursorY = 0.f;
    HudControl activeControl = HudControl::None;
    int activeMarkerTick = -1;
    bool isMenuOpen = false;
    float graphZoom = 1.f;
};

// position and size are the panel's place even while it isn't drawn.
struct HudPanelLayout {
    ImVec2 position;
    ImVec2 size;
    bool isDrawn = false;
    float scale = 1.f;
    float tickInterval = kHudDefaultTickInterval;
    HudPanelGeometry geometry;
    int markerCount = 0;
    HudMarkerHit markers[kHudShotMarkers];
};

HudPanelLayout DrawHudPanel(const HudPanelStyle& style, ImVec2 displaySize);
void DrawHudPanelMenu(const HudPanelStyle& style, const HudPanelLayout& panel);

struct HudButtonsPanelStyle {
    float fractionX;
    float fractionY;
    bool isDocked;
    bool isHighlighted;
    float backgroundOpacity;
    float scale;
    bool showsControls = false;
    bool hasCursor = false;
    float cursorX = 0.f;
    float cursorY = 0.f;
    HudControl activeControl = HudControl::None;
};

struct HudButtonsPanelLayout {
    ImVec2 position;
    ImVec2 size;
    bool isDrawn = false;
    float scale = 1.f;
    float rowTop = 0.f;
    HudButtonsPanelGeometry geometry;
    float dockedRight = 0.f;
    float dockedTop = 0.f;
};

HudButtonsPanelLayout DrawHudButtonsPanel(const HudButtonsPanelStyle& style, const HudPanelLayout& mainPanel,
                                          ImVec2 displaySize);

struct HudControlPanelStyle {
    float fractionX;
    float fractionY;
    bool isPlaced;
    bool isHighlighted;
    float backgroundOpacity;
    float scale;
    bool hasCursor = false;
    float cursorX = 0.f;
    float cursorY = 0.f;
    HudControl activeControl = HudControl::None;
    bool isPaused = false;
    float timeScale = 1.f;
    bool isXrayOn = true;
};

struct HudControlPanelLayout {
    ImVec2 position;
    ImVec2 size;
    bool isDrawn = false;
    float scale = 1.f;
    float bodyTop = 0.f;
    HudControlPanelGeometry geometry;
};

HudControlPanelLayout DrawHudControlPanel(const HudControlPanelStyle& style, ImVec2 displaySize);

struct HudKeysPanelStyle {
    float fractionX;
    float fractionY;
    bool isDocked;
    bool isHighlighted;
    float scale;
};

struct HudKeysPanelLayout {
    ImVec2 position;
    ImVec2 size;
};

HudKeysPanelLayout DrawHudKeysPanel(const HudKeysPanelStyle& style, const HudPanelLayout& mainPanel,
                                    ImVec2 displaySize);
