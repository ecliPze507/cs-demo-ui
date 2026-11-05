#include "hud_keyboard.h"

#include "convars.h"
#include "hud_panel_layout.h"
#include "icvar.h"
#include "log.h"

static void OnHudKeyboardChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue,
                                 const bool* oldValue) {
    HudSetKeyboardVisible(*newValue);
    Log("HUD keyboard %s", *newValue ? "shown" : "hidden");
}

static CConVar<bool> hud_keyboard("hud_keyboard", FCVAR_RELEASE,
                                  "Draws the keyboard under the HUD panel's shot row, 0 to hide it, 1 to show it.",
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
