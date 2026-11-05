#pragma once

// The HUD panel's display settings. Each has a convar (hud_keyboard.cpp) and is saved with the other settings in
// csdm_settings.json; the panel's own controls change them too (hud_panel.cpp, buttons_overlay.cpp).

// The keyboard cluster under the shot row (hud_keyboard). On by default.
bool HudIsKeyboardVisible();
void HudSetKeyboardVisible(bool isVisible);

// The key lanes under the speed graph (hud_key_lanes). On by default; the KEYS toggle left of the graph flips it.
bool HudIsKeyLanesVisible();
void HudSetKeyLanesVisible(bool isVisible);

// How many seconds the speed graph shows (hud_graph_seconds), 2 to 10, clamped. 2 by default; dragging the panel's
// left edge sets it.
float HudGraphSeconds();
void HudSetGraphSeconds(float seconds);
