#include "hud_keyboard.h"

#include "convars.h"
#include "icvar.h"
#include "log.h"

static void OnHudKeyboardChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue,
                                 const bool* oldValue) {
    HudSetKeyboardVisible(*newValue);
    Log("HUD keyboard %s", *newValue ? "shown" : "hidden");
}

static CConVar<bool> hud_keyboard("hud_keyboard", FCVAR_RELEASE,
                                  "Draws the keyboard row under the HUD panel's key lanes, 0 to hide it, 1 to show it.",
                                  true, OnHudKeyboardChanged);
