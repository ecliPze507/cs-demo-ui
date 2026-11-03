#pragma once

#include "imgui.h"

// The HUD panel's faces: Saira Semi Condensed Bold and SemiBold, embedded in the DLL (hud_fonts.rc), with the game's
// Noto Sans merged in for any glyph Saira lacks. Call after LoadOverlayFont, before the first frame.
void HudLoadFonts(const char* gameDirectory);

// Numbers, the state word and labels. Falls back to the overlay's font when the resource can't be read.
ImFont* HudBoldFont();
// Secondary text.
ImFont* HudSemiBoldFont();
