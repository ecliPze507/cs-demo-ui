#pragma once

// Whether the HUD panel draws its keyboard row under the key lanes. The hud_keyboard convar sets it, and it's saved
// with the other settings in csdm_settings.json. On by default.
bool HudIsKeyboardVisible();
void HudSetKeyboardVisible(bool isVisible);
