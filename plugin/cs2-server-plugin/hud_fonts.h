#pragma once

#include "imgui.h"

// Call after LoadOverlayFont: ImGui's default font is the first one added.
void HudLoadFonts(const char* gameDirectory);

ImFont* HudBoldFont();
ImFont* HudSemiBoldFont();
