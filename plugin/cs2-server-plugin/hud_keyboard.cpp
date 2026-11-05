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
                                  "Draws the keys panel (the keys held right now), 0 to hide it, 1 to show it.",
                                  true, OnHudKeyboardChanged);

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

static CConVar<Vector2D> hud_keys_pos("hud_keys_pos", FCVAR_RELEASE,
                                      "Position of the HUD keys panel as fractions of the screen size, \"x y\" from 0 0 "
                                      "(top left) to 1 1 (bottom right). -1 -1 (the default): docked under the main "
                                      "panel, following it.",
                                      Vector2D(-1.f, -1.f), true, Vector2D(-1.f, -1.f), true, Vector2D(1.f, 1.f),
                                      OnHudKeysPosChanged);
