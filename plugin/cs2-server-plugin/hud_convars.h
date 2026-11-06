#pragma once

#include <nlohmann/json_fwd.hpp>

// The HUD's settings (hud_settings.h) in csdm_settings.json, with CS Demo Manager's (settings.cpp): written under
// their convars' names, and read back through the convars so their values match and their callbacks apply them.
void HudWriteSettings(nlohmann::json* settings);
void HudReadSettings(const nlohmann::json& settings);

// True when the settings file read said csdm_buttons_overlay false: the player hid the panel. Else the HUD shows it,
// as the developer console may be off.
bool HudIsPanelHiddenInSettings();
