#pragma once

#include <cstdint>

#include "hud_panel_frame.h"
#include "hud_panel_layout.h"
#include "imgui.h"

// The cs-demo-ui panel, drawn in the buttons overlay's window (ui/buttons_panel.cpp's slot): same position convar,
// scale and background opacity; hud_overlay.cpp drags it. The buttons panel and the keys panel are drawn next to it,
// each with its own position (hud_buttons_pos, hud_keys_pos).

// Game thread: publishes the frame the render thread draws next.
void HudPublishPanelFrame(const HudPanelFrame& frame);

// The panel's menu (≡): opened and closed by its button, closed by a click elsewhere on the panel or when the cursor
// goes back to the camera.
bool HudIsMenuOpen();
void HudSetMenuOpen(bool isOpen);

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
    float tickInterval = kHudDefaultTickInterval;
    HudPanelGeometry geometry;  // in panel units, for hit testing the controls
    // The shots on the graph, in panel units, for a click on one (HudMarkerAt).
    int markerCount = 0;
    HudMarkerHit markers[kHudShotMarkers];
};

// Render thread: draws the last published frame. The open menu isn't drawn here: DrawHudPanelMenu, after the other
// panels, so it's on top of them.
HudPanelLayout DrawHudPanel(const HudPanelStyle& style, ImVec2 displaySize);
// Render thread, last: the open menu (≡) of the panel DrawHudPanel drew, with the same style.
void DrawHudPanelMenu(const HudPanelStyle& style, const HudPanelLayout& panel);

// The buttons panel (HudButtonsPanelLayoutFor): replay 2 s, the steps and the kill line, dragged apart from the main
// panel. Drawn only while the cursor is out. Same scale and fade as the main panel.
struct HudButtonsPanelStyle {
    float fractionX;  // the buttons row's right middle point, as fractions of the display size
    float fractionY;
    bool isDocked;  // never moved: it sits on top of the main panel and follows it, and fractionX/Y are unused
    bool isHighlighted;
    float backgroundOpacity;
    float scale;
    bool isMouseUsable = false;
    bool hasCursor = false;  // the cursor is over this panel, on top of the others: it lights up what's under it
    float cursorX = 0.f;
    float cursorY = 0.f;
    HudControl activeControl = HudControl::None;
};

struct HudButtonsPanelLayout {
    ImVec2 position;  // the drawn rect's top left: the kill line's, when there's one
    ImVec2 size;      // zero while hidden
    float scale = 1.f;
    float rowTop = 0.f;  // display pixels from position.y down to the row (the kill line's height)
    HudButtonsPanelGeometry geometry;
    // Where the row's top right corner would be docked, for a drop near it (HudIsNearDock).
    float dockedRight = 0.f;
    float dockedTop = 0.f;
};

// Render thread, right after DrawHudPanel (its frame, and its rect for docking).
HudButtonsPanelLayout DrawHudButtonsPanel(const HudButtonsPanelStyle& style, const HudPanelLayout& mainPanel,
                                          ImVec2 displaySize);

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
