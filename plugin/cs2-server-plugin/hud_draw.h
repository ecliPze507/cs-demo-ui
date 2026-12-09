#pragma once

// Since 1.93, imgui draws exactly at the coordinates it gets. These keep our lines and fills where earlier versions
// put them, on whole pixels.

#include <cmath>

#include "imgui.h"

// The pixel edge the GPU put a fill's edge at v on: it rounds v to 1/256 of a pixel, then fills the pixels whose
// centre is at or past it.
inline float HudPixelEdge(float v) { return std::ceil(std::round(v * 256.f) / 256.f - 0.5f); }

// Rounded fills were anti-aliased before 1.93 too, so they stay where they are.
inline void HudFillRect(ImDrawList* drawList, ImVec2 a, ImVec2 b, ImU32 color, float rounding = 0.f,
                        ImDrawFlags flags = 0) {
    if (rounding > 0.f) {
        drawList->AddRectFilled(a, b, color, rounding, flags);
        return;
    }
    drawList->AddRectFilled(ImVec2(HudPixelEdge(a.x), HudPixelEdge(a.y)), ImVec2(HudPixelEdge(b.x), HudPixelEdge(b.y)),
                            color, rounding, flags);
}

// An outline centred half a pixel inside the box, as AddRect drew it before 1.93.
inline void HudStrokeRect(ImDrawList* drawList, ImVec2 a, ImVec2 b, ImU32 color, float rounding, float thickness) {
    drawList->AddRect(ImVec2(a.x + 0.5f, a.y + 0.5f), ImVec2(b.x - 0.5f, b.y - 0.5f), color, rounding, thickness,
                      ImDrawFlags_StrokeCenter);
}

// A line through the pixel centres from a to b, as AddLine drew it before 1.93.
inline void HudLine(ImDrawList* drawList, ImVec2 a, ImVec2 b, ImU32 color, float thickness) {
    drawList->AddLine(ImVec2(a.x + 0.5f, a.y + 0.5f), ImVec2(b.x + 0.5f, b.y + 0.5f), color, thickness);
}
