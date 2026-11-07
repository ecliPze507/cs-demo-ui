#pragma once

// cs-demo-ui's panels in the place of CS Demo Manager's buttons overlay, which hands its calls over
// (buttons_overlay.cpp): the HUD panel, in the overlay's window and position, and its buttons panel, keys panel and
// menu. The render thread draws them and publishes where; the mouse handlers, on the game's main thread, drag the
// panels and press their controls (hud_panel_layout.h), shown while the cursor is out. A button acts on release, if
// the cursor is still on it; the main panel's left edge stretches the graph while it's dragged.

// isShown: the overlay is on and a demo plays.
void HudOverlayDrawFrame(float width, float height, bool isShown);
// While the overlay is on.
bool HudOverlayMouseDown(float x, float y);
bool HudOverlayMouseMove(float x, float y, bool isLeftButtonHeld);
bool HudOverlayMouseUp(float x, float y);
// The wheel over the main panel's graph zooms it (HudWheelGraphZoom). notches: up, away from the player, positive.
bool HudOverlayMouseWheel(float x, float y, float notches);
void HudOverlayCancelDrag();
// isOverlayOn: the overlay's setting.
bool HudOverlayIsMouseBusy(bool isOverlayOn);
