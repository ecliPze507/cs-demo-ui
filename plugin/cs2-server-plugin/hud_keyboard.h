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

// What the panel's ◁ ▷ step through (hud_steps): the bad shots of the player on screen (the default), or every kill
// in the demo (hud_kills.h). The panel's menu (≡) switches it.
enum class HudStepMode : int { BadShots = 0, Kills = 1 };
HudStepMode HudGetStepMode();
void HudSetStepMode(HudStepMode mode);
// Kills: only the player on screen's (hud_kills_of_player), not everyone's. Off by default.
bool HudAreKillsOfPlayerOnly();
void HudSetKillsOfPlayerOnly(bool isOnly);

// Parts of the panel the menu (≡) can turn off, each on by default (kill review, 6 Nov 2026: "some config toggle now
// that allows us to activate/deactivate stuff so we don't get too crowded"): the replay buttons (hud_replay_buttons),
// the hit marks on the graph (hud_hit_marks), the punch line and strip (hud_punch), and the shot row's details line,
// "18 u/s · 1st of 2 · 0.1 s ago" (hud_shot_details).
bool HudAreReplayButtonsVisible();
void HudSetReplayButtonsVisible(bool isVisible);
bool HudAreHitMarksVisible();
void HudSetHitMarksVisible(bool isVisible);
bool HudIsPunchVisible();
void HudSetPunchVisible(bool isVisible);
bool HudAreShotDetailsVisible();
void HudSetShotDetailsVisible(bool isVisible);

// Where the keys panel is (hud_keys_pos): its right middle point as fractions of the display size, like the main
// panel's csdm_buttons_overlay_pos. Until it's first dragged or the convar is set, it is docked under the main panel
// and follows it. The state is in buttons_overlay.cpp, with the dragging.
void HudSetKeysPanelPosition(float fractionX, float fractionY);
// Negative fractions dock it again (hud_keys_pos -1 -1, the default). False while docked.
bool HudGetKeysPanelPosition(float* fractionX, float* fractionY);

// Where the buttons panel is (hud_buttons_pos): its row's right middle point as fractions of the display size. Until
// it's first dragged or the convar is set, it sits on top of the main panel and follows it; dropped back there, it
// docks again. Negative fractions dock it (the default). False while docked.
void HudSetButtonsPanelPosition(float fractionX, float fractionY);
bool HudGetButtonsPanelPosition(float* fractionX, float* fractionY);
