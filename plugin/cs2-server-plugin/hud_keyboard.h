#pragma once

// The HUD panel's display settings. Each has a convar (hud_keyboard.cpp) and is saved with the other settings in
// csdm_settings.json; the panel's own controls change them too (hud_panel.cpp, buttons_overlay.cpp).

// The keys panel (hud_keyboard): the keys held right now, in a panel of its own. On by default.
bool HudIsKeyboardVisible();
void HudSetKeyboardVisible(bool isVisible);

// The key lanes under the speed graph (hud_key_lanes). On by default; the KEYS toggle left of the graph flips it.
bool HudIsKeyLanesVisible();
void HudSetKeyLanesVisible(bool isVisible);

// How many seconds the speed graph shows (hud_graph_seconds), 2 to 10, clamped. 2 by default; dragging the panel's
// left edge sets it.
float HudGraphSeconds();
void HudSetGraphSeconds(float seconds);

// Where the keys panel is (hud_keys_pos): its right middle point as fractions of the display size, like the main
// panel's csdm_buttons_overlay_pos. Until it's first dragged or the convar is set, it is docked under the main panel
// and follows it. The state is in buttons_overlay.cpp, with the dragging.
void HudSetKeysPanelPosition(float fractionX, float fractionY);
// Negative fractions dock it again (hud_keys_pos -1 -1, the default). False while docked.
bool HudGetKeysPanelPosition(float* fractionX, float* fractionY);
