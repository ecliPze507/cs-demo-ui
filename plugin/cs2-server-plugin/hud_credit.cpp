#include "hud_credit.h"

#include <algorithm>
#include <cmath>

#include "hud_credit_logo.generated.h"

// The logo is drawn at its pixel size: the atlas has no mipmaps, so a big copy scaled down by the GPU would shimmer.
static ImFontAtlasRectId logoRect = ImFontAtlasRectId_Invalid;
static int logoPixels = 0;

static float Overlap(float from, float to, int pixel) {
    return std::max(0.f, std::min(to, pixel + 1.f) - std::max(from, (float)pixel));
}

// Each target pixel averages the source pixels under it, weighted by how much of each it covers.
static void Shrink(unsigned char* target, int pitch, int pixels) {
    float step = (float)kHudCreditLogoSize / (float)pixels;
    for (int y = 0; y < pixels; y++) {
        float y0 = y * step, y1 = y0 + step;
        unsigned char* row = target + y * pitch;
        for (int x = 0; x < pixels; x++) {
            float x0 = x * step, x1 = x0 + step;
            float sum[3] = {};
            for (int sy = (int)y0; sy < std::min(kHudCreditLogoSize, (int)std::ceil(y1)); sy++) {
                float wy = Overlap(y0, y1, sy);
                for (int sx = (int)x0; sx < std::min(kHudCreditLogoSize, (int)std::ceil(x1)); sx++) {
                    float w = wy * Overlap(x0, x1, sx);
                    const unsigned char* source = kHudCreditLogoRgb + (sy * kHudCreditLogoSize + sx) * 3;
                    for (int c = 0; c < 3; c++) {
                        sum[c] += source[c] * w;
                    }
                }
            }
            for (int c = 0; c < 3; c++) {
                row[x * 4 + c] = (unsigned char)std::lround(std::min(255.f, sum[c] / (step * step)));
            }
            row[x * 4 + 3] = 255;
        }
    }
}

void HudDrawCreditLogo(ImDrawList* drawList, ImVec2 at, float size) {
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    if (atlas->TexData == nullptr || atlas->TexData->Format != ImTextureFormat_RGBA32) {
        return;
    }
    int pixels = std::clamp((int)std::lround(size), 1, kHudCreditLogoSize);
    ImFontAtlasRect rect;
    if (logoRect == ImFontAtlasRectId_Invalid || logoPixels != pixels) {
        if (logoRect != ImFontAtlasRectId_Invalid) {
            atlas->RemoveCustomRect(logoRect);
        }
        // May grow the texture: TexData is read again after.
        logoRect = atlas->AddCustomRect(pixels, pixels, &rect);
        logoPixels = pixels;
        if (logoRect == ImFontAtlasRectId_Invalid) {
            return;
        }
        ImTextureData* texture = atlas->TexData;
        atlas->TexPixelsUseColors = texture->UseColors = true;
        Shrink((unsigned char*)texture->GetPixelsAt(rect.x, rect.y), texture->GetPitch(), pixels);
    } else if (!atlas->GetCustomRect(logoRect, &rect)) {
        logoRect = ImFontAtlasRectId_Invalid;
        return;
    }
    // On whole pixels, one texel to one pixel; bigger than the source, the GPU scales it up.
    ImVec2 from = ImVec2(std::round(at.x), std::round(at.y));
    float shown = size > kHudCreditLogoSize ? size : (float)pixels;
    drawList->AddImage(atlas->TexRef, from, ImVec2(from.x + shown, from.y + shown), rect.uv0, rect.uv1);
}
