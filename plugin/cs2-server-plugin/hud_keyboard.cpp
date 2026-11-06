#include "hud_keyboard.h"

#include "convars.h"
#include "hud_panel_layout.h"
#include "icvar.h"
#include "log.h"
#include "overlay_positions.h"

static void OnHudKeyboardChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue,
                                 const bool* oldValue) {
    HudSetKeyboardVisible(*newValue);
    Log("HUD keyboard %s", *newValue ? "shown" : "hidden");
}

static CConVar<bool> hud_keyboard("hud_keyboard", FCVAR_RELEASE,
                                  "Draws the keys panel (the keys held right now), 0 to hide it, 1 to show it.", true,
                                  OnHudKeyboardChanged);

static void OnHudKeyLanesChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue,
                                 const bool* oldValue) {
    HudSetKeyLanesVisible(*newValue);
    Log("HUD key lanes %s", *newValue ? "shown" : "hidden");
}

static CConVar<bool> hud_key_lanes("hud_key_lanes", FCVAR_RELEASE,
                                   "Draws the key lanes under the HUD panel's speed graph, 0 to hide them, 1 to show "
                                   "them.",
                                   true, OnHudKeyLanesChanged);

static void OnHudGraphSecondsChanged(CConVar<float>* convar, CSplitScreenSlot slot, const float* newValue,
                                     const float* oldValue) {
    HudSetGraphSeconds(*newValue);
    Log("HUD graph %.2f s", HudGraphSeconds());
}

static CConVar<float> hud_graph_seconds("hud_graph_seconds", FCVAR_RELEASE,
                                        "How many seconds the HUD panel's speed graph shows, 2 to 10. Dragging the "
                                        "panel's left edge sets it.",
                                        kHudGraphMinSeconds, true, kHudGraphMinSeconds, true, kHudGraphMaxSeconds,
                                        OnHudGraphSecondsChanged);

static void OnHudStepsChanged(CConVar<int32>* convar, CSplitScreenSlot slot, const int32* newValue,
                              const int32* oldValue) {
    HudSetStepMode(*newValue == 1 ? HudStepMode::Kills : HudStepMode::BadShots);
    Log("HUD steps: %s", *newValue == 1 ? "kills" : "bad shots");
}

static CConVar<int32> hud_steps("hud_steps", FCVAR_RELEASE,
                                "What the HUD panel's step buttons go through: 0 the bad shots of the player on "
                                "screen, 1 every kill in the demo.",
                                0, true, 0, true, 1, OnHudStepsChanged);

static void OnHudKillsOfPlayerChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue,
                                      const bool* oldValue) {
    HudSetKillsOfPlayerOnly(*newValue);
    Log("HUD kill steps: %s", *newValue ? "the player on screen's" : "everyone's");
}

static CConVar<bool> hud_kills_of_player("hud_kills_of_player", FCVAR_RELEASE,
                                         "With hud_steps 1: 1 steps through the kills of the player on screen only, "
                                         "0 through everyone's.",
                                         false, OnHudKillsOfPlayerChanged);

static void OnHudReplayButtonsChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue,
                                      const bool* oldValue) {
    HudSetReplayButtonsVisible(*newValue);
    Log("HUD replay buttons %s", *newValue ? "shown" : "hidden");
}

static CConVar<bool> hud_replay_buttons("hud_replay_buttons", FCVAR_RELEASE,
                                        "Draws the HUD panel's replay buttons (back or forward 2 s), 0 to hide them.",
                                        true, OnHudReplayButtonsChanged);

static void OnHudHitMarksChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue,
                                 const bool* oldValue) {
    HudSetHitMarksVisible(*newValue);
    Log("HUD hit marks %s", *newValue ? "shown" : "hidden");
}

static CConVar<bool> hud_hit_marks("hud_hit_marks", FCVAR_RELEASE,
                                   "Marks hits on the HUD panel's speed graph (the pink drop and impact), 0 to hide "
                                   "them.",
                                   true, OnHudHitMarksChanged);

static void OnHudPunchChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue,
                              const bool* oldValue) {
    HudSetPunchVisible(*newValue);
    Log("HUD punch line %s", *newValue ? "shown" : "hidden");
}

static CConVar<bool> hud_punch("hud_punch", FCVAR_RELEASE,
                               "Shows a punched shot's \"punched 1.4 deg, clean in 60 ms\" and its strip in the HUD "
                               "panel, 0 to hide them.",
                               true, OnHudPunchChanged);

static void OnHudShotDetailsChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue,
                                    const bool* oldValue) {
    HudSetShotDetailsVisible(*newValue);
    Log("HUD shot details %s", *newValue ? "shown" : "hidden");
}

static CConVar<bool> hud_shot_details("hud_shot_details", FCVAR_RELEASE,
                                      "Shows the shot row's details line (speed, burst, how long ago) in the HUD "
                                      "panel, 0 to hide it.",
                                      true, OnHudShotDetailsChanged);

// The default -1 -1 means docked. CS2 calls back with the default when it registers the convar, so the default can't be
// a real place: the panel would leave the main one before the settings are even read.
static void OnHudKeysPosChanged(CConVar<Vector2D>* convar, CSplitScreenSlot slot, const Vector2D* newValue,
                                const Vector2D* oldValue) {
    // The panel writing its own position back while it's dragged.
    if (IsMirroringOverlayPositions()) {
        return;
    }

    HudSetKeysPanelPosition(newValue->x, newValue->y);
    if (newValue->x < 0.f || newValue->y < 0.f) {
        Log("HUD keys panel docked under the main panel");
    } else {
        Log("HUD keys panel moved to %.3f %.3f", newValue->x, newValue->y);
    }
}

static CConVar<Vector2D> hud_keys_pos(
    "hud_keys_pos", FCVAR_RELEASE,
    "Position of the HUD keys panel as fractions of the screen size, \"x y\" from 0 0 "
    "(top left) to 1 1 (bottom right). -1 -1 (the default): docked under the main "
    "panel, following it.",
    Vector2D(-1.f, -1.f), true, Vector2D(-1.f, -1.f), true, Vector2D(1.f, 1.f), OnHudKeysPosChanged);

// As hud_keys_pos: -1 -1 is docked.
static void OnHudButtonsPosChanged(CConVar<Vector2D>* convar, CSplitScreenSlot slot, const Vector2D* newValue,
                                   const Vector2D* oldValue) {
    if (IsMirroringOverlayPositions()) {
        return;
    }

    HudSetButtonsPanelPosition(newValue->x, newValue->y);
    if (newValue->x < 0.f || newValue->y < 0.f) {
        Log("HUD buttons panel docked on the main panel");
    } else {
        Log("HUD buttons panel moved to %.3f %.3f", newValue->x, newValue->y);
    }
}

static CConVar<Vector2D> hud_buttons_pos(
    "hud_buttons_pos", FCVAR_RELEASE,
    "Position of the HUD buttons panel (replay 2 s, the steps) as fractions of the "
    "screen size, \"x y\" from 0 0 (top left) to 1 1 (bottom right). -1 -1 (the "
    "default): on top of the main panel, following it.",
    Vector2D(-1.f, -1.f), true, Vector2D(-1.f, -1.f), true, Vector2D(1.f, 1.f), OnHudButtonsPosChanged);
