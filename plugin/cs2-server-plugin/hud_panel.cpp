#include "hud_panel.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "hud_contract.h"
#include "hud_credit.h"
#include "hud_draw.h"
#include "hud_fonts.h"
#include "hud_input_bits.h"
#include "hud_settings.h"
#include "imgui_internal.h"
#include "log.h"
#include "maths.h"

constexpr float kPi = 3.14159265f;

constexpr double kCostReportSeconds = 30.0;

static std::mutex frameMutex;
// On the heap: a static one can land in read-only memory (finding 12).
static HudPanelFrame& publishedFrame = *new HudPanelFrame();
static HudPanelFrame& drawnFrame = *new HudPanelFrame();

static double costTotalMicroseconds = 0.0;
static double costMaxMicroseconds = 0.0;
static int costFrames = 0;
static std::chrono::steady_clock::time_point costWindowStart = std::chrono::steady_clock::now();

void HudPublishPanelFrame(const HudPanelFrame& frame) {
    std::lock_guard<std::mutex> lock(frameMutex);
    publishedFrame = frame;
}

constexpr HudRgba kInk = kHudInk;
constexpr HudRgba kBlack = {0, 0, 0, 255};
constexpr HudRgba kKeyText = {17, 17, 17, 255};
constexpr float kCapsSize = 10.f;
constexpr float kSmallSize = 13.f;
constexpr float kBodySize = 14.f;
constexpr float kWordSize = 17.f;
constexpr float kTimingSize = 19.f;
constexpr float kNumberSize = 60.f;
constexpr float kCreditLogoSize = 16.f;

constexpr float kMuted = 0.66f;
constexpr float kFaint = 0.40f;
constexpr float kGhost = 0.14f;
constexpr float kFadeAlpha = 0.72f;
constexpr float kFadeRightExtra = 0.06f;

static ImU32 Col(HudRgba color, float alpha = 1.f) {
    float a = (color.a / 255.f) * alpha;
    a = a < 0.f ? 0.f : (a > 1.f ? 1.f : a);
    return IM_COL32(color.r, color.g, color.b, (int)(a * 255.f + 0.5f));
}

enum class Align { Left, Right, Center };

static int NextCharacter(const char* text, unsigned int* codePoint) {
    int bytes = ImTextCharFromUtf8(codePoint, text, nullptr);
    return bytes > 0 ? bytes : 1;
}

static float TextWidth(ImFont* font, float size, const char* text, float tracking = 0.f) {
    if (tracking == 0.f) {
        return font->CalcTextSizeA(size, FLT_MAX, 0.f, text).x;
    }
    ImFontBaked* baked = font->GetFontBaked(size);
    float width = 0.f;
    int count = 0;
    for (const char* c = text; *c != '\0'; count++) {
        unsigned int codePoint = 0;
        c += NextCharacter(c, &codePoint);
        width += baked->GetCharAdvance((ImWchar)codePoint);
    }
    return width + (count > 1 ? (count - 1) * tracking : 0.f);
}

struct TextStyle {
    ImFont* font;
    float size;
    float tracking;
    bool hasShadow;
};

static float DrawLabel(ImDrawList* drawList, const TextStyle& style, float x, float baseline, ImU32 color,
                       const char* text, Align align, float s) {
    float width = TextWidth(style.font, style.size, text, style.tracking);
    float left = align == Align::Right ? x - width : (align == Align::Center ? x - width * 0.5f : x);
    float top = baseline - style.font->GetFontBaked(style.size)->Ascent;
    int alpha = (int)((color >> IM_COL32_A_SHIFT) & 0xFF);
    auto draw = [&](float dx, float dy, ImU32 ink) {
        if (style.tracking == 0.f) {
            drawList->AddText(style.font, style.size, ImVec2(left + dx, top + dy), ink, text);
            return;
        }
        ImFontBaked* baked = style.font->GetFontBaked(style.size);
        float cursor = left + dx;
        for (const char* c = text; *c != '\0';) {
            unsigned int codePoint = 0;
            int bytes = NextCharacter(c, &codePoint);
            // Tracking already decoded this character. Keep ImGui's glyph lookup and pixel snapping.
            if (codePoint != '\n' && codePoint != '\r') {
                style.font->RenderChar(drawList, style.size, ImVec2(cursor, top + dy), ink, (ImWchar)codePoint);
            }
            cursor += baked->GetCharAdvance((ImWchar)codePoint) + style.tracking;
            c += bytes;
        }
    };
    if (style.hasShadow) {
        draw(0.f, 1.f * s, IM_COL32(0, 0, 0, alpha * 85 / 100));
    }
    draw(0.f, 0.f, color);
    return width;
}

static float CapCenteredBaseline(const TextStyle& style, float middle) {
    ImFontBaked* baked = style.font->GetFontBaked(style.size);
    const ImFontGlyph* glyph = baked->FindGlyphNoFallback((ImWchar)'H');
    if (glyph == nullptr) {
        return middle + style.size * 0.25f;
    }
    // ImGui's glyph corners are offsets from the line's top; the baseline is Ascent below it.
    return middle - (glyph->Y0 + glyph->Y1) * 0.5f + baked->Ascent;
}

static void HorizontalGradient(ImDrawList* drawList, ImVec2 start, ImVec2 end, ImU32 from, ImU32 to) {
    drawList->AddRectFilledMultiColor(start, end, from, to, to, from);
}

// Neighbouring trapezoids share their vertical edge. Keep the same triangles and winding.
static void DrawArea(ImDrawList* drawList, const ImVec2* points, int count, float bottom, ImU32 color) {
    if (count < 2) {
        return;
    }
    drawList->PrimReserve((count - 1) * 6, count * 2);
    ImVec2 uv = drawList->_Data->TexUvWhitePixel;
    for (int i = 0; i < count; i++) {
        if (i > 0) {
            unsigned int right = drawList->_VtxCurrentIdx;
            drawList->PrimWriteIdx((ImDrawIdx)(right - 2));
            drawList->PrimWriteIdx((ImDrawIdx)right);
            drawList->PrimWriteIdx((ImDrawIdx)(right + 1));
            drawList->PrimWriteIdx((ImDrawIdx)(right - 2));
            drawList->PrimWriteIdx((ImDrawIdx)(right + 1));
            drawList->PrimWriteIdx((ImDrawIdx)(right - 1));
        }
        drawList->PrimWriteVtx(points[i], uv, color);
        drawList->PrimWriteVtx(ImVec2(points[i].x, bottom), uv, color);
    }
}

static void DrawIcon(ImDrawList* drawList, HudIcon icon, ImVec2 c, float r, ImU32 color, float thickness) {
    switch (icon) {
        case HudIcon::None:
            break;
        case HudIcon::Check: {
            ImVec2 points[3] = {ImVec2(c.x - r, c.y), ImVec2(c.x - r * 0.3f, c.y + r * 0.7f),
                                ImVec2(c.x + r, c.y - r * 0.7f)};
            drawList->AddPolyline(points, 3, color, thickness, 0);
            break;
        }
        case HudIcon::Cross:
            HudLine(drawList, ImVec2(c.x - r * 0.7f, c.y - r * 0.7f), ImVec2(c.x + r * 0.7f, c.y + r * 0.7f), color,
                    thickness);
            HudLine(drawList, ImVec2(c.x + r * 0.7f, c.y - r * 0.7f), ImVec2(c.x - r * 0.7f, c.y + r * 0.7f), color,
                    thickness);
            break;
        case HudIcon::Up: {
            ImVec2 points[3] = {ImVec2(c.x - r * 0.8f, c.y + r * 0.2f), ImVec2(c.x, c.y - r * 0.7f),
                                ImVec2(c.x + r * 0.8f, c.y + r * 0.2f)};
            drawList->AddPolyline(points, 3, color, thickness, 0);
            HudLine(drawList, ImVec2(c.x, c.y - r * 0.6f), ImVec2(c.x, c.y + r * 0.8f), color, thickness);
            break;
        }
        case HudIcon::Dash:
            HudLine(drawList, ImVec2(c.x - r * 0.7f, c.y), ImVec2(c.x + r * 0.7f, c.y), color, thickness);
            break;
        case HudIcon::Equal:
            HudLine(drawList, ImVec2(c.x - r * 0.7f, c.y - r * 0.35f), ImVec2(c.x + r * 0.7f, c.y - r * 0.35f), color,
                    thickness);
            HudLine(drawList, ImVec2(c.x - r * 0.7f, c.y + r * 0.35f), ImVec2(c.x + r * 0.7f, c.y + r * 0.35f), color,
                    thickness);
            break;
    }
}

static void DrawShotMark(ImDrawList* drawList, HudShotVerdict verdict, bool hitsEnemy, ImVec2 center, float s) {
    ImU32 color = Col(hitsEnemy ? kHudGreen : kInk);
    ImU32 outline = Col(kBlack, 0.9f);
    if (verdict == HudShotVerdict::Accurate) {
        drawList->AddCircleFilled(center, 4.9f * s, outline);
        drawList->AddCircleFilled(center, 3.8f * s, color);
        return;
    }
    HudIcon icon = HudLookOf(verdict).icon;
    DrawIcon(drawList, icon, center, 4.4f * s, outline, 4.2f * s);
    DrawIcon(drawList, icon, center, 4.4f * s, color, 2.4f * s);
}

static void DrawHitMark(ImDrawList* drawList, ImVec2 c, float s) {
    constexpr int kRays = 8;
    ImU32 outline = Col(kBlack, 0.85f);
    ImU32 color = Col(kHudHitColor);
    for (int pass = 0; pass < 2; pass++) {
        ImU32 ink = pass == 0 ? outline : color;
        float thickness = (pass == 0 ? 3.2f : 1.6f) * s;
        for (int i = 0; i < kRays; i++) {
            float angle = i * (2.f * kPi / kRays) + kPi / kRays;
            float inner = 2.6f * s;
            float outer = (i % 2 == 0 ? 6.2f : 4.6f) * s;
            ImVec2 direction = ImVec2(std::cos(angle), std::sin(angle));
            HudLine(drawList, ImVec2(c.x + direction.x * inner, c.y + direction.y * inner),
                    ImVec2(c.x + direction.x * outer, c.y + direction.y * outer), ink, thickness);
        }
        drawList->AddCircleFilled(c, (pass == 0 ? 2.4f : 1.5f) * s, ink);
    }
}

constexpr float kNoLimitMaxSpeed = 250.f;

static HudLiveState LiveStateOf(const HudPanelFrame& frame) {
    return HudLiveStateFor(frame.hasPlayer, frame.showsThreshold, frame.isOnGround, frame.speed, frame.threshold);
}

static HudRgba LiveColor(const HudPanelFrame& frame) {
    return HudLiveColor(LiveStateOf(frame), HudBarFraction(frame.speed, frame.maxSpeed));
}

struct Geometry {
    ImVec2 origin;
    float s;
    HudPanelGeometry p;
    float X(float x) const { return origin.x + x * s; }
    float Y(float y) const { return origin.y + y * s; }
};

struct ButtonsGeometry {
    ImVec2 origin;
    float s;
    HudButtonsPanelGeometry p;
    float X(float x) const { return origin.x + x * s; }
    float Y(float y) const { return origin.y + y * s; }
};

constexpr float kPunchStripHeight = 5.f;

static void DrawReadout(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g, bool areControlsShown) {
    float s = g.s;
    HudLiveState state = LiveStateOf(frame);
    const HudStateLook& look = HudLookOf(state);
    HudRgba color = LiveColor(frame);

    const char* weapon = "";
    char rest[160] = "";
    if (!frame.hasPlayer) {
        weapon = frame.arePlayersUnreadable ? "this CS2 needs a newer cs-demo-ui" : areControlsShown ? "No player" : "";
    } else if (HudIsOn(HudToggle::WeaponLine)) {
        weapon = frame.weaponName;
        if (frame.showsThreshold && frame.isLimitUnknown) {
            snprintf(rest, sizeof(rest), "limit unknown");
        } else if (frame.showsThreshold) {
            snprintf(rest, sizeof(rest), "%slimit %d", frame.isScoped ? "scoped  \xC2\xB7  " : "",
                     HudShownUnits(frame.threshold));
        }
    }
    if (frame.hasPlayer && frame.fieldsOff[0] != '\0') {
        size_t used = strlen(rest);
        snprintf(rest + used, sizeof(rest) - used, "%s%s", used > 0 ? "  \xC2\xB7  " : "", frame.fieldsOff);
    }
    char header[224];
    snprintf(header, sizeof(header), "%s%s%s", weapon, weapon[0] != '\0' && rest[0] != '\0' ? "  \xC2\xB7  " : "",
             rest);
    TextStyle headerStyle = {HudSemiBoldFont(), kSmallSize * s, 0.5f * s, true};
    float headerRight = areControlsShown ? g.p.headerRight : g.p.right;
    float room = g.X(headerRight) - g.X(g.p.headerLeft);
    float fullWidth = TextWidth(headerStyle.font, headerStyle.size, header, headerStyle.tracking);
    bool canDropWeapon = weapon[0] != '\0' && rest[0] != '\0';
    float restWidth = canDropWeapon ? TextWidth(headerStyle.font, headerStyle.size, rest, headerStyle.tracking) : 0.f;
    HudHeaderFit fit = HudFitHeader(fullWidth, restWidth, room);
    headerStyle.size *= fit.scale;
    headerStyle.tracking *= fit.scale;
    DrawLabel(drawList, headerStyle, g.X(headerRight), g.Y(g.p.headerBaseline), Col(kInk, kMuted),
              fit.hasWeapon ? header : rest, Align::Right, s);
    if (state == HudLiveState::NoPlayer) {
        return;
    }

    float wordRight = g.X(g.p.right);
    if (HudIsOn(HudToggle::SpeedReadout)) {
        char speed[16];
        snprintf(speed, sizeof(speed), "%d", HudShownUnits(frame.speed));
        float numberRight = g.X(g.p.right - 30.f);
        TextStyle number = {HudBoldFont(), kNumberSize * s, 0.f, true};
        float numberWidth =
            DrawLabel(drawList, number, numberRight, g.Y(g.p.numberBaseline), Col(color), speed, Align::Right, s);
        DrawLabel(drawList, {HudSemiBoldFont(), kSmallSize * s, 1.f * s, true}, g.X(g.p.right), g.Y(g.p.numberBaseline),
                  Col(kInk, kMuted), "U/S", Align::Right, s);

        float numberRoom = TextWidth(number.font, number.size, "888", number.tracking);
        wordRight = numberRight - (numberWidth > numberRoom ? numberWidth : numberRoom) - 14.f * s;
        ImU32 wordColor = state == HudLiveState::NoLimit ? Col(kInk, kMuted) : Col(color);
        float wordWidth = DrawLabel(drawList, {HudBoldFont(), kWordSize * s, 2.f * s, true}, wordRight,
                                    g.Y(g.p.wordBaseline), wordColor, look.word, Align::Right, s);
        if (look.icon != HudIcon::None) {
            ImVec2 center = ImVec2(wordRight - wordWidth - 13.f * s, g.Y(g.p.wordBaseline - 6.f));
            DrawIcon(drawList, look.icon, ImVec2(center.x, center.y + 1.f * s), 6.f * s, Col(kBlack, 0.8f), 2.2f * s);
            DrawIcon(drawList, look.icon, center, 6.f * s, Col(color), 2.2f * s);
        }
    }

    if (HudIsOn(HudToggle::LimitDistance)) {
        char distance[48];
        HudFormatLimitDistance(state, frame.speed, frame.threshold, frame.isLimitUnknown, distance, sizeof(distance));
        DrawLabel(drawList, {HudSemiBoldFont(), kBodySize * s, 0.5f * s, true}, wordRight, g.Y(g.p.distanceBaseline),
                  Col(kInk), distance, Align::Right, s);
    }

    char slowed[32];
    if (HudIsOn(HudToggle::Tagged) && HudFormatSlowed(frame.velocityModifier, slowed, sizeof(slowed))) {
        float left = g.X(0.f);
        DrawLabel(drawList, {HudBoldFont(), kSmallSize * s, 1.5f * s, true}, left, g.Y(g.p.wordBaseline),
                  Col(kHudHitColor), "TAGGED", Align::Left, s);
        DrawLabel(drawList, {HudSemiBoldFont(), kBodySize * s, 0.5f * s, true}, left, g.Y(g.p.distanceBaseline),
                  Col(kInk), slowed, Align::Left, s);
    }
}

static const TextStyle kLimitLabel = {nullptr, kCapsSize, 0.5f, true};

static bool LimitTickAt(const HudPanelFrame& frame, const Geometry& g, float* x) {
    if (!frame.showsThreshold || !frame.hasPlayer) {
        return false;
    }
    float x0 = g.X(g.p.barLeft), x1 = g.X(g.p.right);
    *x = x0 + (x1 - x0) * HudBarFraction(frame.threshold, frame.maxSpeed);
    return true;
}

// The limit's number under the bar, while the top line doesn't show it.
static bool LimitLabelAt(const HudPanelFrame& frame, const Geometry& g, float* x, char* text, size_t size) {
    if (HudIsOn(HudToggle::WeaponLine) || !LimitTickAt(frame, g, x)) {
        return false;
    }
    snprintf(text, size, "%d", HudShownUnits(frame.threshold));
    return true;
}

static bool LimitLabelSpan(const HudPanelFrame& frame, const Geometry& g, float* left, float* right) {
    float x = 0.f;
    char text[16];
    if (!LimitLabelAt(frame, g, &x, text, sizeof(text))) {
        return false;
    }
    float half = TextWidth(HudSemiBoldFont(), kLimitLabel.size * g.s, text, kLimitLabel.tracking * g.s) * 0.5f;
    *left = x - half;
    *right = x + half;
    return true;
}

static void DrawBar(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g) {
    float s = g.s;
    float x0 = g.X(g.p.barLeft), x1 = g.X(g.p.right), y = g.Y(g.p.barTop);
    HudFillRect(drawList, ImVec2(x0, y), ImVec2(x1, y + 5.f * s), Col(kInk, kGhost));
    float maxSpeed = frame.showsThreshold ? frame.maxSpeed : kNoLimitMaxSpeed;
    float fraction = frame.hasPlayer ? HudBarFraction(frame.speed, maxSpeed) : 0.f;
    if (fraction > 0.f) {
        HudRgba color = frame.showsThreshold ? LiveColor(frame) : kHudNeutralColor;
        HudFillRect(drawList, ImVec2(x0, y), ImVec2(x0 + (x1 - x0) * fraction, y + 5.f * s), Col(color));
    }
    float limitX = 0.f;
    if (!LimitTickAt(frame, g, &limitX)) {
        return;
    }
    HudFillRect(drawList, ImVec2(limitX - 1.f * s, y - 4.f * s), ImVec2(limitX + 1.f * s, y + 9.f * s), Col(kInk));
    char limit[16];
    if (!LimitLabelAt(frame, g, &limitX, limit, sizeof(limit))) {
        return;
    }
    TextStyle label = {HudSemiBoldFont(), kLimitLabel.size * s, kLimitLabel.tracking * s, kLimitLabel.hasShadow};
    DrawLabel(drawList, label, limitX, y + 19.f * s, Col(kInk, kMuted), limit, Align::Center, s);
}

struct PlotScale {
    float x0 = 0.f, x1 = 0.f, top = 0.f, bottom = 0.f, step = 0.f, shift = 0.f, graphMax = 1.f;
    int newest = -1;
    HudGraphLimit limit;
    float X(int tick) const { return x1 + shift - (float)(newest - tick) * step; }
    float Y(float speed) const { return bottom - ClampToRange(speed / graphMax, 0.f, 1.f) * (bottom - top); }
};

static PlotScale PlotScaleOf(const HudPanelFrame& frame, const Geometry& g) {
    PlotScale plot;
    const HudPanelGeometry& p = g.p;
    plot.x0 = g.X(p.plotLeft);
    plot.x1 = g.X(p.right);
    plot.top = g.Y(p.graphTop);
    plot.bottom = g.Y(p.graphBottom);
    plot.step = (plot.x1 - plot.x0) / p.shownSteps;
    plot.limit = HudGraphLimitOf(frame, p.shownTicks);
    plot.graphMax = (plot.limit.maxSpeed > 0.f ? plot.limit.maxSpeed : kNoLimitMaxSpeed) * 1.05f;
    plot.newest = frame.history.IsEmpty() ? -1 : frame.history.NewestTick();
    plot.shift = (1.f - ClampToRange(frame.tickFraction, 0.f, 1.f)) * plot.step;
    return plot;
}

static int CollectMarkers(const HudPanelFrame& frame, const Geometry& g, HudMarkerHit* out) {
    if (!frame.hasPlayer || frame.history.IsEmpty()) {
        return 0;
    }
    PlotScale plot = PlotScaleOf(frame, g);
    int count = 0;
    for (int i = 0; i < frame.shots.MarkerCount() && count < kHudShotMarkers; i++) {
        const HudShotMarker& marker = frame.shots.Marker(i);
        int age = plot.newest - marker.tick;
        float x = plot.X(marker.tick);
        if (age < 0 || age >= g.p.shownTicks || x > plot.x1 + 0.5f * g.s || x < plot.x0 - 0.5f * g.s) {
            continue;
        }
        out[count++] = {(x - g.origin.x) / g.s, (plot.Y(marker.speed) - g.origin.y) / g.s, marker.tick};
    }
    return count;
}

// Snapping the two edges of a fractional stroke independently can erase it as the graph moves.
static float RuleWidth(float s) { return std::max(1.f, std::round(s)); }

static void DrawTickAxis(ImDrawList* drawList, const Geometry& g, const PlotScale& plot, float interval) {
    if (plot.newest < 0) {
        return;
    }
    float s = g.s;
    const HudPanelGeometry& p = g.p;
    float top = g.Y(p.graphTop), plotBottom = g.Y(p.plotBottom);
    float tickNumbersBaseline = g.Y(p.tickNumbersBaseline);
    TextStyle axis = {HudSemiBoldFont(), kCapsSize * s, 0.4f * s, true};
    bool showsAllTicks = HudIsOn(HudToggle::AllTicks);
    int grid = HudGraphGridTicks(p.zoom, interval);

    float labelsRight = plot.x1;
    if (p.hasTickNumbers) {
        char newest[16];
        snprintf(newest, sizeof(newest), "%d", plot.newest);
        labelsRight -=
            DrawLabel(drawList, axis, plot.x1, tickNumbersBaseline, Col(kInk), newest, Align::Right, s) + 8.f * s;
    }
    float half = RuleWidth(s) * 0.5f;
    int stride = showsAllTicks ? 1 : grid;
    for (int age = plot.newest % stride; age <= p.shownTicks; age += stride) {
        int tick = plot.newest - age;
        float x = plot.X(tick);
        if (tick < 0 || x < plot.x0 - 0.5f * s) {
            break;
        }
        bool isNumbered = tick % grid == 0;
        if (x > plot.x1 + 0.5f * s) {
            continue;
        }
        float alpha = !isNumbered ? 0.07f : showsAllTicks ? 0.22f : 0.10f;
        HudFillRect(drawList, ImVec2(x - half, top), ImVec2(x + half, plotBottom), Col(kInk, alpha));
        if (!isNumbered || !p.hasTickNumbers) {
            continue;
        }
        char label[16];
        snprintf(label, sizeof(label), "%d", tick);
        float halfWidth = TextWidth(axis.font, axis.size, label, axis.tracking) * 0.5f;
        if (x + halfWidth > labelsRight || x - halfWidth < plot.x0) {
            continue;
        }
        DrawLabel(drawList, axis, x, tickNumbersBaseline, Col(kInk, kMuted), label, Align::Center, s);
    }
}

static void DrawGraph(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g, int markedTick) {
    float s = g.s;
    const HudPanelGeometry& p = g.p;
    int shown = p.shownTicks;
    float x0 = g.X(p.plotLeft), x1 = g.X(p.right);
    float top = g.Y(p.graphTop), bottom = g.Y(p.graphBottom);
    float lanesTop = g.Y(p.lanesTop), lanesBottom = g.Y(p.lanesBottom);
    float plotBottom = g.Y(p.plotBottom);
    PlotScale plot = PlotScaleOf(frame, g);
    float step = plot.step;
    auto yFor = [&](float speed) { return plot.Y(speed); };
    float interval = HudTickIntervalOrDefault(frame.tickInterval);
    float rule = RuleWidth(s);
    float half = rule * 0.5f;

    if (frame.hasPlayer) {
        DrawTickAxis(drawList, g, plot, interval);
    }

    if (plot.limit.showsThreshold) {
        float y = yFor(plot.limit.threshold);
        for (float x = x0; x < x1; x += 6.f * s) {
            HudFillRect(drawList, ImVec2(x, y), ImVec2(x + 3.f * s < x1 ? x + 3.f * s : x1, y + rule),
                        Col(kInk, 0.38f));
        }
    }

    float laneHeight = (lanesBottom - lanesTop) / (float)kHudLaneKeys;
    bool hasKeys = frame.hasPlayer && frame.hasButtons;
    for (int i = 0; p.hasLanes && i < kHudLaneKeys; i++) {
        float y = lanesTop + i * laneHeight;
        float middle = y + laneHeight * 0.5f;
        HudFillRect(drawList, ImVec2(x0, middle - half), ImVec2(x1, middle + half), Col(kInk, kGhost));
        const HudKey& key = kHudKeys[i];
        bool isHeld = hasKeys && (frame.buttons & key.bit) != 0;
        TextStyle style = {HudBoldFont(), kCapsSize * s, 0.6f * s, !isHeld};
        float labelRight = x0 - 7.f * s;
        float baseline = y + laneHeight - 1.4f * s;
        if (isHeld) {
            float width = TextWidth(style.font, style.size, key.label, style.tracking);
            HudFillRect(drawList, ImVec2(labelRight - width - 3.f * s, y + 0.5f * s),
                        ImVec2(labelRight + 4.f * s, y + laneHeight - 0.5f * s), Col(kInk));
        }
        DrawLabel(drawList, style, labelRight, baseline, isHeld ? Col(kKeyText) : Col(kInk, kMuted), key.label,
                  Align::Right, s);
    }

    if (!frame.hasPlayer || frame.history.IsEmpty()) {
        return;
    }
    int newest = plot.newest;
    float shift = plot.shift;
    bool isClipped = ClampToRange(frame.tickFraction, 0.f, 1.f) < 1.f;
    bool isZoomed = p.zoom > 1.f;
    constexpr float kNewestMarkRoom = 10.f;
    if (isClipped || isZoomed) {
        drawList->PushClipRect(ImVec2(x0, top - 30.f * s),
                               ImVec2(isClipped ? x1 : x1 + kNewestMarkRoom * s, plotBottom + 1.f * s), true);
    }

    const HudHistorySample* visible[kHudHistoryTicks];
    for (int age = 0; age < shown; age++) {
        const HudHistorySample* sample = frame.history.At(newest - age);
        visible[age] = sample;
        if (sample != nullptr && !sample->isDrawn) {
            float x = x1 + shift - age * step;
            HudFillRect(drawList, ImVec2(x - half, bottom + 1.f * s), ImVec2(x + half, bottom + 3.5f * s),
                        Col(kInk, kFaint));
        }
    }

    constexpr int kHoldTicks = 4;
    if (p.hasLanes && hasKeys) {
        for (int i = 0; i < kHudLaneKeys; i++) {
            float y = lanesTop + i * laneHeight;
            int runStart = -1;
            bool wasHeld = false;
            int missing = 0;
            for (int age = shown - 1; age >= -1; age--) {
                const HudHistorySample* sample = age >= 0 ? visible[age] : nullptr;
                if (sample != nullptr && !sample->isDrawn && !sample->hasButtons) {
                    sample = nullptr;
                }
                bool isHeld = false;
                if (sample != nullptr) {
                    isHeld = sample->hasButtons && (sample->buttons & kHudKeys[i].bit) != 0;
                    missing = 0;
                } else if (age >= 0 && ++missing <= kHoldTicks) {
                    isHeld = wasHeld;
                }
                wasHeld = isHeld;
                if (isHeld && runStart < 0) {
                    runStart = age;
                }
                if (!isHeld && runStart >= 0) {
                    float from = x1 + shift - runStart * step;
                    float to = x1 + shift - (age + 1) * step;
                    if (to - from < 2.f * s) {
                        to = from + 2.f * s;
                    }
                    HudFillRect(drawList, ImVec2(from, y + 1.5f * s),
                                ImVec2(to < x1 ? to : x1, y + laneHeight - 1.5f * s), Col(kInk, 0.82f));
                    runStart = -1;
                }
            }
        }
    } else if (p.hasLanes) {
        DrawLabel(drawList, {HudSemiBoldFont(), kSmallSize * s, 0.3f * s, true}, (x0 + x1) * 0.5f,
                  (lanesTop + lanesBottom) * 0.5f + 4.f * s, Col(kInk, kMuted), "no key presses yet", Align::Center, s);
    }

    auto drawnAt = [&](int age) {
        // A hit can refer to the tick just before the visible window.
        const HudHistorySample* sample = age >= 0 && age < shown ? visible[age] : frame.history.At(newest - age);
        return sample != nullptr && sample->isDrawn ? sample : nullptr;
    };
    ImVec2 points[kHudHistoryTicks];
    int pointCount = 0;
    for (int age = shown - 1; age >= 0; age--) {
        if (const HudHistorySample* sample = drawnAt(age)) {
            points[pointCount++] = ImVec2(x1 + shift - age * step, yFor(sample->speed));
        }
    }
    DrawArea(drawList, points, pointCount, bottom, Col(kInk, 0.10f));
    bool showsHits = HudIsOn(HudToggle::HitMarks);
    auto impactOf = [&](int age, const HudHistorySample& hit, ImVec2* at) {
        int impactAge = age + hit.hitImpactBack;
        const HudHistorySample* sample = drawnAt(impactAge);
        if (sample == nullptr) {
            impactAge = age;
            sample = &hit;
        }
        *at = ImVec2(x1 + shift - impactAge * step, yFor(sample->speed));
        return impactAge < shown;
    };
    int runStart = 0;
    int point = 0;
    ImU32 runColor = 0;
    for (int age = shown - 1; age >= 0; age--) {
        const HudHistorySample* sample = drawnAt(age);
        if (sample == nullptr) {
            continue;
        }
        HudLiveState state =
            sample->showsThreshold ? HudGroundStateFor(sample->isOnGround, sample->accuracy) : HudLiveState::NoLimit;
        ImU32 color = Col(kInk);
        if (sample->isHit && showsHits) {
            color = Col(kHudHitColor);
        } else if (state != HudLiveState::Accurate) {
            color = Col(HudLiveColor(state, sample->fraction));
        }
        if (point > 0 && color != runColor) {
            if (point - runStart > 1) {
                drawList->AddPolyline(points + runStart, point - runStart, runColor, 1.8f * s, 0);
            }
            runStart = point - 1;
        }
        runColor = color;
        point++;
    }
    if (pointCount - runStart > 1) {
        drawList->AddPolyline(points + runStart, pointCount - runStart, runColor, 1.8f * s, 0);
    }

    for (int age = shown - 1; age >= 0 && showsHits; age--) {
        const HudHistorySample* sample = drawnAt(age);
        if (sample == nullptr || !sample->isHit) {
            continue;
        }
        ImVec2 impact;
        if (impactOf(age, *sample, &impact)) {
            DrawHitMark(drawList, impact, s);
        }
    }

    if (showsHits) {
        TextStyle label = {HudBoldFont(), kCapsSize * s, 0.3f * s, true};
        float baseline = top - 4.f * s;
        float limitLeft = 0.f, limitRight = 0.f;
        bool hasLimitLabel = LimitLabelSpan(frame, g, &limitLeft, &limitRight);
        float nextLeft = x1 + 100.f * s;
        for (int age = 0; age < shown; age++) {
            const HudHistorySample* sample = drawnAt(age);
            if (sample == nullptr || !sample->isHit || sample->hitPunchMs < 0) {
                continue;
            }
            ImVec2 impact;
            if (!impactOf(age, *sample, &impact)) {
                continue;
            }
            char text[16];
            snprintf(text, sizeof(text), "+%d ms", sample->hitPunchMs);
            float width = TextWidth(label.font, label.size, text, label.tracking);
            float left = ClampToRange(impact.x - width * 0.5f, x0, x1 - width);
            float right = left + width;
            bool coversLimitLabel = hasLimitLabel && right > limitLeft - 3.f * s && left < limitRight + 3.f * s;
            if (right > nextLeft - 4.f * s || coversLimitLabel) {
                continue;
            }
            DrawLabel(drawList, label, left, baseline, Col(kHudHitColor), text, Align::Left, s);
            nextLeft = left;
        }
    }

    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < frame.shots.MarkerCount(); i++) {
            const HudShotMarker& marker = frame.shots.Marker(i);
            int age = newest - marker.tick;
            if (age < 0 || age >= shown) {
                continue;
            }
            ImVec2 center = ImVec2(x1 + shift - age * step, yFor(marker.speed));
            if (pass == 0) {
                HudFillRect(drawList, ImVec2(center.x - half, center.y), ImVec2(center.x + half, plotBottom),
                            Col(kInk, 0.16f));
            } else {
                DrawShotMark(drawList, marker.verdict, marker.hitsEnemy == 1, center, s);
                if (marker.tick == markedTick) {
                    drawList->AddCircle(center, 7.5f * s - 0.5f, Col(kBlack, 0.85f), 20, 2.6f * s,
                                        ImDrawFlags_StrokeCenter);
                    drawList->AddCircle(center, 7.5f * s - 0.5f, Col(kInk), 20, 1.3f * s, ImDrawFlags_StrokeCenter);
                }
            }
        }
    }
    if (isClipped || isZoomed) {
        drawList->PopClipRect();
    }
}

static void DrawPunchStrip(ImDrawList* drawList, const Geometry& g, const HudBurst& shot, float alpha) {
    if (!shot.hasPunchTimes || !(shot.punchGoneTicks > 0.f)) {
        return;
    }
    float s = g.s;
    float x0 = g.X(g.p.plotLeft);
    float x1 = g.X(g.p.right);
    float y1 = g.Y(g.p.height);
    float y0 = y1 - kPunchStripHeight * s;
    auto at = [&](float ticks) {
        float f = ticks / shot.punchGoneTicks;
        f = f < 0.f ? 0.f : (f > 1.f ? 1.f : f);
        return x0 + f * (x1 - x0);
    };
    float clean = at(shot.punchCleanTicks);
    HudFillRect(drawList, ImVec2(x0, y0), ImVec2(x1, y1), Col(kInk, 0.12f * alpha));
    HudFillRect(drawList, ImVec2(x0, y0), ImVec2(clean, y1), Col(kHudHitColor, alpha));
    HudFillRect(drawList, ImVec2(clean, y0), ImVec2(x1, y1), Col(kHudHitColor, 0.3f * alpha));
    float x = at(shot.punchShotTicks);
    HudFillRect(drawList, ImVec2(x - 2.f * s, y0 - 4.f * s), ImVec2(x + 2.f * s, y1), Col(kBlack, 0.85f * alpha));
    HudFillRect(drawList, ImVec2(x - 1.f * s, y0 - 3.f * s), ImVec2(x + 1.f * s, y1), Col(kInk, alpha));
}

static void DrawShotRow(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g, const HudBurst& shot) {
    float s = g.s;
    if (!frame.hasPlayer || !g.p.hasShotInfo) {
        return;
    }
    float verdictBaseline = g.Y(g.p.verdictBaseline);
    float lineBaseline = g.Y(g.p.detailsBaseline);

    if (shot.hasShot && !frame.areShotsOff) {
        int newest = frame.history.IsEmpty() ? shot.tick : frame.history.NewestTick();
        float alpha = newest - shot.tick >= g.p.windowTicks ? 0.6f : 1.f;
        const HudStateLook& look = HudLookOf(shot.verdict);
        HudRgba color = look.color;
        bool isTagged = HudIsTaggedStop(shot);
        char timing[48];
        HudFormatShotTiming(shot, frame.tickInterval, timing, sizeof(timing));
        bool hasTiming = timing[0] != '\0';
        bool isWordShown =
            !hasTiming || shot.verdict == HudShotVerdict::InAir || shot.verdict == HudShotVerdict::Recovering;
        float right = g.X(g.p.right);
        float textLeft = right;
        if (hasTiming) {
            textLeft -= DrawLabel(drawList, {HudBoldFont(), kTimingSize * s, 0.3f * s, true}, right, verdictBaseline,
                                  Col(isTagged ? kHudHitColor : color, alpha), timing, Align::Right, s);
        } else {
            textLeft -= DrawLabel(drawList, {HudBoldFont(), kBodySize * s, 0.3f * s, true}, right, verdictBaseline,
                                  Col(kInk, alpha), HudShotNote(shot), Align::Right, s);
        }
        if (isWordShown) {
            float wordRight = textLeft - 10.f * s;
            textLeft = wordRight - DrawLabel(drawList, {HudBoldFont(), kBodySize * s, 1.5f * s, true}, wordRight,
                                             verdictBaseline, Col(color, alpha), look.word, Align::Right, s);
        }
        ImVec2 iconCenter = ImVec2(textLeft - 13.f * s, verdictBaseline - 6.f * s);
        DrawIcon(drawList, look.icon, ImVec2(iconCenter.x, iconCenter.y + 1.f * s), 5.5f * s, Col(kBlack, 0.8f * alpha),
                 2.2f * s);
        DrawIcon(drawList, look.icon, iconCenter, 5.5f * s, Col(color, alpha), 2.2f * s);

        float interval = HudTickIntervalOrDefault(frame.tickInterval);
        float seconds = (newest - shot.tick) * interval;
        char ago[24];
        if (seconds < 0.1f) {
            snprintf(ago, sizeof(ago), "just now");
        } else {
            snprintf(ago, sizeof(ago), "%.1f s ago", seconds);
        }
        char burst[24];
        if (shot.burstShots > 1) {
            snprintf(burst, sizeof(burst), "1st of %d", shot.burstShots);
        } else {
            snprintf(burst, sizeof(burst), "single shot");
        }
        char details[96];
        snprintf(details, sizeof(details), "%s%d u/s  \xC2\xB7  %s  \xC2\xB7  %s", shot.isTickRead ? "" : "~",
                 HudShownUnits(shot.speed), burst, ago);
        TextStyle detailsStyle = {HudSemiBoldFont(), kSmallSize * s, 0.3f * s, true};
        float detailsRight = right;
        if (shot.isPunched) {
            char punched[64];
            int length = snprintf(punched, sizeof(punched), "  \xC2\xB7  punched %.1f\xC2\xB0", shot.punchDegrees);
            if (shot.hasPunchTimes && length > 0 && length < (int)sizeof(punched)) {
                long early = std::lround(HudPunchCleanInMs(shot));
                snprintf(punched + length, sizeof(punched) - length, "  \xC2\xB7  clean in %ld ms",
                         early < 1 ? 1 : early);
            }
            TextStyle punchStyle = {HudBoldFont(), kSmallSize * s, 0.3f * s, true};
            detailsRight -= DrawLabel(drawList, punchStyle, right, lineBaseline, Col(kHudHitColor, alpha), punched,
                                      Align::Right, s);
            DrawPunchStrip(drawList, g, shot, alpha);
        }
        DrawLabel(drawList, detailsStyle, detailsRight, lineBaseline, Col(kInk, kMuted * alpha), details, Align::Right,
                  s);
    } else if (frame.showsThreshold || frame.areShotsOff) {
        DrawLabel(drawList, {HudSemiBoldFont(), kSmallSize * s, 0.3f * s, true}, g.X(g.p.right), verdictBaseline,
                  Col(kInk, kMuted), frame.areShotsOff ? "shots need a newer cs-demo-ui" : "no shot yet", Align::Right,
                  s);
    }
}

static void DrawMouse(ImDrawList* drawList, ImVec2 center, bool isLeft, ImU32 ink, float s) {
    float r = 4.5f * s;
    float left = center.x - r, right = center.x + r;
    float top = center.y - 7.f * s, bottom = center.y + 7.f * s;
    float buttonBottom = top + 6.f * s;
    // Clockwise: ImGui's anti-aliased fill needs it.
    if (isLeft) {
        drawList->PathLineTo(ImVec2(center.x, buttonBottom));
        drawList->PathLineTo(ImVec2(left, buttonBottom));
        drawList->PathArcTo(ImVec2(center.x, top + r), r, kPi, 1.5f * kPi, 8);
    } else {
        drawList->PathArcTo(ImVec2(center.x, top + r), r, -0.5f * kPi, 0.f, 8);
        drawList->PathLineTo(ImVec2(right, buttonBottom));
        drawList->PathLineTo(ImVec2(center.x, buttonBottom));
    }
    drawList->PathFillConvex(ink);
    HudStrokeRect(drawList, ImVec2(left, top), ImVec2(right, bottom), ink, r, 1.2f * s);
    HudLine(drawList, ImVec2(center.x, top), ImVec2(center.x, buttonBottom), ink, 1.f * s);
    HudLine(drawList, ImVec2(left, buttonBottom), ImVec2(right, buttonBottom), ink, 1.f * s);
}

constexpr HudRgba kCapFace = {27, 29, 33, 255};
constexpr HudRgba kCapRim = {200, 204, 210, 255};
constexpr float kKeysDockGap = 2.f;

static HudRgba Lighter(HudRgba color, float amount) {
    auto mix = [&](uint8_t channel) { return (uint8_t)(channel + (255 - channel) * amount + 0.5f); };
    return {mix(color.r), mix(color.g), mix(color.b), color.a};
}

static void DrawKeyCap(ImDrawList* drawList, ImVec2 a, ImVec2 b, float r, bool isHeld, float alpha, float s) {
    float inset = 0.6f * s;
    HudFillRect(drawList, ImVec2(a.x, a.y + 1.5f * s), ImVec2(b.x, b.y + 1.5f * s), Col(kBlack, 0.5f * alpha), r);
    if (isHeld) {
        HudRgba green = kHudGreen;
        HudFillRect(drawList, a, b, Col(green), r);
        HudFillRect(drawList, ImVec2(a.x + inset, a.y + inset), ImVec2(b.x - inset, (a.y + b.y) * 0.5f),
                    Col(kInk, 0.16f), r - inset, ImDrawFlags_RoundTop);
        HudStrokeRect(drawList, ImVec2(a.x + 0.5f * s, a.y + 0.5f * s), ImVec2(b.x - 0.5f * s, b.y - 0.5f * s),
                      Col(Lighter(green, 0.45f)), r, 1.2f * s);
        return;
    }
    HudFillRect(drawList, a, b, Col(kCapFace, 0.86f), r);
    HudFillRect(drawList, ImVec2(a.x + inset, a.y + inset), ImVec2(b.x - inset, (a.y + b.y) * 0.5f), Col(kInk, 0.05f),
                r - inset, ImDrawFlags_RoundTop);
    HudStrokeRect(drawList, ImVec2(a.x + 0.5f * s, a.y + 0.5f * s), ImVec2(b.x - 0.5f * s, b.y - 0.5f * s),
                  Col(kCapRim, 0.55f * alpha), r, 1.2f * s);
}

static void DrawKeys(ImDrawList* drawList, const HudPanelFrame& frame, const HudKeysPanelGeometry& parts, ImVec2 origin,
                     float s) {
    bool hasKeys = frame.hasPlayer && frame.hasButtons;
    float alpha = hasKeys ? 1.f : 0.4f;
    TextStyle letter = {HudBoldFont(), kBodySize * s, 0.8f * s, false};
    TextStyle word = {HudBoldFont(), kCapsSize * s, 0.9f * s, false};
    float letterBaseline = CapCenteredBaseline(letter, 0.f);
    float wordBaseline = CapCenteredBaseline(word, 0.f);
    float r = parts.keyRadius * s;
    for (const HudKeyCap& cap : parts.keys) {
        const HudKey& key = cap.key;
        float x = origin.x + cap.x * s;
        float y = origin.y + cap.y * s;
        float w = cap.width * s;
        float h = cap.height * s;
        bool isHeld = hasKeys && (frame.buttons & key.bit) != 0;
        DrawKeyCap(drawList, ImVec2(x, y), ImVec2(x + w, y + h), r, isHeld, alpha, s);
        ImU32 ink = isHeld ? Col(kKeyText) : Col(kInk, 0.92f * alpha);
        if (key.isMouse) {
            DrawMouse(drawList, ImVec2(x + w * 0.5f, y + h * 0.5f), key.bit == kHudInAttack,
                      isHeld ? Col(kKeyText) : Col(kInk, kMuted * alpha), s);
            continue;
        }
        bool isWord = key.label[1] != '\0';
        float baseline = y + h * 0.5f + (isWord ? wordBaseline : letterBaseline);
        DrawLabel(drawList, isWord ? word : letter, x + w * 0.5f, baseline, ink, key.label, Align::Center, s);
    }
}

static void DrawCircularArrow(ImDrawList* drawList, ImVec2 center, float r, bool isClockwise, ImU32 color, float s) {
    float gapStart = -kPi * 0.5f + 0.6f;
    float gapEnd = -kPi * 0.5f - 0.6f + 2.f * kPi;
    drawList->PathArcTo(center, r, gapStart, gapEnd, 20);
    drawList->PathStroke(color, 1.5f * s, 0);
    float end = isClockwise ? gapEnd : gapStart;
    ImVec2 tip = ImVec2(center.x + std::cos(end) * r, center.y + std::sin(end) * r);
    ImVec2 heading = isClockwise ? ImVec2(-std::sin(end), std::cos(end)) : ImVec2(std::sin(end), -std::cos(end));
    ImVec2 normal = ImVec2(-heading.y, heading.x);
    ImVec2 point = ImVec2(tip.x + heading.x * 2.8f * s, tip.y + heading.y * 2.8f * s);
    ImVec2 back = ImVec2(tip.x - heading.x * 0.9f * s, tip.y - heading.y * 0.9f * s);
    drawList->AddTriangleFilled(point, ImVec2(back.x + normal.x * 2.5f * s, back.y + normal.y * 2.5f * s),
                                ImVec2(back.x - normal.x * 2.5f * s, back.y - normal.y * 2.5f * s), color);
}

static void DrawControlBox(ImDrawList* drawList, ImVec2 a, ImVec2 b, bool isHovered, bool isPressed, float s) {
    HudFillRect(drawList, a, b, isPressed ? Col(kInk) : isHovered ? Col(kInk, 0.16f) : Col(kBlack, 0.45f));
    if (!isPressed) {
        HudStrokeRect(drawList, ImVec2(a.x + 0.5f * s, a.y + 0.5f * s), ImVec2(b.x - 0.5f * s, b.y - 0.5f * s),
                      Col(kInk, isHovered ? 0.7f : 0.28f), 0.f, 1.f * s);
    }
}

static void DrawStepArrow(ImDrawList* drawList, ImVec2 a, ImVec2 b, bool isPrevious, ImU32 ink, float s) {
    ImVec2 c = ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    float w = 3.6f * s, h = 4.6f * s;
    ImVec2 tip = ImVec2(isPrevious ? c.x - w : c.x + w, c.y);
    ImVec2 top = ImVec2(isPrevious ? c.x + w : c.x - w, c.y - h);
    ImVec2 bottom = ImVec2(isPrevious ? c.x + w : c.x - w, c.y + h);
    drawList->AddTriangle(tip, top, bottom, ink, 1.5f * s, ImDrawFlags_StrokeCenter);
}

static void DrawTickSteps(ImDrawList* drawList, const HudButtonsPanelStyle& style, const ButtonsGeometry& g,
                          HudControl hovered) {
    if (g.p.previousTick.IsEmpty()) {
        return;
    }
    float s = g.s;
    const HudButtonsPanelGeometry& p = g.p;
    for (int i = 0; i < 2; i++) {
        bool isPrevious = i == 0;
        HudControl control = isPrevious ? HudControl::PreviousTick : HudControl::NextTick;
        const HudRect& r = isPrevious ? p.previousTick : p.nextTick;
        ImVec2 a = ImVec2(g.X(r.x0), g.Y(r.y0)), b = ImVec2(g.X(r.x1), g.Y(r.y1));
        bool isHovered = hovered == control;
        bool isPressed = isHovered && style.activeControl == control;
        DrawControlBox(drawList, a, b, isHovered, isPressed, s);
        DrawStepArrow(drawList, a, b, isPrevious, isPressed ? Col(kKeyText) : Col(kInk, isHovered ? 1.f : kMuted), s);
    }
    if (p.tickLabel.IsEmpty()) {
        return;
    }
    TextStyle label = {HudBoldFont(), kCapsSize * s, 0.6f * s, true};
    float middleY = g.Y((p.tickLabel.y0 + p.tickLabel.y1) * 0.5f);
    DrawLabel(drawList, label, g.X((p.tickLabel.x0 + p.tickLabel.x1) * 0.5f), CapCenteredBaseline(label, middleY),
              Col(kInk, kMuted), "TICK", Align::Center, s);
}

static void DrawStepButton(ImDrawList* drawList, const ButtonsGeometry& g, const HudRect& r, bool isPrevious,
                           bool isEnabled, HudControl control, HudControl hovered, HudControl active) {
    float s = g.s;
    ImVec2 a = ImVec2(g.X(r.x0), g.Y(r.y0)), b = ImVec2(g.X(r.x1), g.Y(r.y1));
    bool isHovered = isEnabled && hovered == control;
    bool isPressed = isHovered && active == control;
    DrawControlBox(drawList, a, b, isHovered, isPressed, s);
    ImU32 ink = isPressed ? Col(kKeyText) : Col(kInk, !isEnabled ? kFaint : isHovered ? 1.f : kMuted);
    DrawStepArrow(drawList, a, b, isPrevious, ink, s);
}

static constexpr const char* kStepWords[kHudStepModeCount] = {"DUEL", "KILL", "DEATH", "BAD SHOT"};

static void FormatStepCounter(const HudSteps& steps, char* out, size_t size) {
    if (steps.state == HudStepsState::Ready) {
        snprintf(out, size, "%d/%d", steps.position, steps.count);
    } else {
        snprintf(out, size, "\xE2\x80\x93/\xE2\x80\x93");
    }
}

static void DrawSteps(ImDrawList* drawList, const HudPanelFrame& frame, const HudButtonsPanelStyle& style,
                      const ButtonsGeometry& g, HudControl hovered) {
    const HudButtonsPanelGeometry& p = g.p;
    if (p.previousStep.IsEmpty()) {
        return;
    }
    float s = g.s;
    const HudSteps& steps = frame.steps[(int)HudStepMode::Duels];
    bool isReady = steps.state == HudStepsState::Ready;
    DrawStepButton(drawList, g, p.previousStep, true, isReady && steps.hasPrevious, HudControl::PreviousStep, hovered,
                   style.activeControl);
    DrawStepButton(drawList, g, p.nextStep, false, isReady && steps.hasNext, HudControl::NextStep, hovered,
                   style.activeControl);
    const char* word = kStepWords[(int)HudStepMode::Duels];
    char counter[32];
    FormatStepCounter(steps, counter, sizeof(counter));
    TextStyle caps = {HudBoldFont(), kCapsSize * s, 0.6f * s, true};
    TextStyle text = {HudSemiBoldFont(), kSmallSize * s, 0.3f * s, true};
    float gap = 5.f * s;
    float wordWidth = TextWidth(caps.font, caps.size, word, caps.tracking);
    float counterWidth = TextWidth(text.font, text.size, counter, text.tracking);
    float middleY = g.Y((p.stepLabel.y0 + p.stepLabel.y1) * 0.5f);
    float left = g.X((p.stepLabel.x0 + p.stepLabel.x1) * 0.5f) - (wordWidth + gap + counterWidth) * 0.5f;
    DrawLabel(drawList, caps, left, CapCenteredBaseline(caps, middleY), Col(kInk, kMuted), word, Align::Left, s);
    DrawLabel(drawList, text, left + wordWidth + gap, CapCenteredBaseline(text, middleY),
              Col(kInk, isReady ? 1.f : kFaint), counter, Align::Left, s);
}

static void DrawPopIcon(ImDrawList* drawList, ImVec2 a, ImVec2 b, bool pointsOut, ImU32 ink, float s) {
    ImVec2 c = ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    float half = 4.5f * s;
    ImVec2 boxMin = ImVec2(c.x - half, c.y - half + 1.5f * s), boxMax = ImVec2(c.x + half - 1.5f * s, c.y + half);
    drawList->AddLine(ImVec2(boxMin.x, boxMin.y), ImVec2(c.x - 0.5f * s, boxMin.y), ink, 1.25f * s);
    drawList->AddLine(ImVec2(boxMin.x, boxMin.y), ImVec2(boxMin.x, boxMax.y), ink, 1.25f * s);
    drawList->AddLine(ImVec2(boxMin.x, boxMax.y), ImVec2(boxMax.x, boxMax.y), ink, 1.25f * s);
    drawList->AddLine(ImVec2(boxMax.x, boxMax.y), ImVec2(boxMax.x, c.y + 0.5f * s), ink, 1.25f * s);
    ImVec2 inner = ImVec2(c.x - 0.5f * s, c.y + 0.5f * s), outer = ImVec2(c.x + half + 0.5f * s, c.y - half - 0.5f * s);
    ImVec2 tip = pointsOut ? outer : inner;
    ImVec2 tail = pointsOut ? inner : outer;
    drawList->AddLine(tail, tip, ink, 1.25f * s);
    float sign = pointsOut ? 1.f : -1.f;
    float head = 3.5f * s;
    drawList->AddLine(tip, ImVec2(tip.x - sign * head, tip.y), ink, 1.25f * s);
    drawList->AddLine(tip, ImVec2(tip.x, tip.y + sign * head), ink, 1.25f * s);
}

static void DrawCredit(ImDrawList* drawList, const Geometry& g, HudControl hovered) {
    float s = g.s;
    const HudRect& r = g.p.credit;
    float middleY = g.Y((r.y0 + r.y1) * 0.5f);
    float logo = kCreditLogoSize * s;
    float left = g.X(r.x0);
    HudDrawCreditLogo(drawList, ImVec2(left, middleY - logo * 0.5f), logo);
    bool isHovered = hovered == HudControl::Credit;
    TextStyle caps = {HudSemiBoldFont(), kSmallSize * s, 0.5f * s, true};
    float textLeft = left + logo + 6.f * s;
    float baseline = CapCenteredBaseline(caps, middleY);
    float width = DrawLabel(drawList, caps, textLeft, baseline, Col(kInk, isHovered ? 1.f : kMuted), "HOUNGOUNGAGNE",
                            Align::Left, s);
    if (isHovered) {
        HudFillRect(drawList, ImVec2(textLeft, baseline + 2.f * s),
                    ImVec2(textLeft + width, baseline + 2.f * s + RuleWidth(s)), Col(kInk));
    }
}

static void DrawControlPanelToggle(ImDrawList* drawList, const HudPanelStyle& style, const Geometry& g,
                                   HudControl hovered) {
    float s = g.s;
    const HudRect& r = g.p.controlPanelToggle;
    ImVec2 a = ImVec2(g.X(r.x0), g.Y(r.y0)), b = ImVec2(g.X(r.x1), g.Y(r.y1));
    bool isPoppedOut = HudIsOn(HudToggle::ControlPanel);
    HudControl control = HudToggleControl(HudToggle::ControlPanel);
    bool isHovered = hovered == control;
    bool isPressed = (isHovered && style.activeControl == control) || isPoppedOut;
    DrawControlBox(drawList, a, b, isHovered, isPressed, s);
    DrawPopIcon(drawList, a, b, !isPoppedOut, isPressed ? Col(kKeyText) : Col(kInk, isHovered ? 1.f : kMuted), s);
}

static void DrawMenuToggle(ImDrawList* drawList, const HudPanelStyle& style, const Geometry& g, HudControl hovered) {
    float s = g.s;
    const HudRect& r = g.p.menuToggle;
    ImVec2 a = ImVec2(g.X(r.x0), g.Y(r.y0)), b = ImVec2(g.X(r.x1), g.Y(r.y1));
    bool isOpen = !g.p.menu.IsEmpty();
    bool isHovered = hovered == HudControl::MenuToggle;
    bool isPressed = (isHovered && style.activeControl == HudControl::MenuToggle) || isOpen;
    DrawControlBox(drawList, a, b, isHovered, isPressed, s);
    ImU32 ink = isPressed ? Col(kKeyText) : Col(kInk, isHovered ? 1.f : kMuted);
    float middleX = (a.x + b.x) * 0.5f, middleY = (a.y + b.y) * 0.5f;
    for (int i = -1; i <= 1; i++) {
        float y = middleY + i * 4.f * s;
        HudFillRect(drawList, ImVec2(middleX - 5.f * s, y - 0.75f * s), ImVec2(middleX + 5.f * s, y + 0.75f * s), ink);
    }
}

static void DrawMenu(ImDrawList* drawList, const Geometry& g, HudControl hovered, float overlayScale) {
    const HudPanelGeometry& p = g.p;
    if (p.menu.IsEmpty()) {
        return;
    }
    float s = g.s;
    auto corner = [&](float x, float y) { return ImVec2(g.X(x), g.Y(y)); };
    ImVec2 a = corner(p.menu.x0, p.menu.y0), b = corner(p.menu.x1, p.menu.y1);
    HudFillRect(drawList, a, b, Col(kBlack, 0.92f));
    HudStrokeRect(drawList, ImVec2(a.x + 0.5f * s, a.y + 0.5f * s), ImVec2(b.x - 0.5f * s, b.y - 0.5f * s),
                  Col(kInk, 0.28f), 0.f, 1.f * s);

    TextStyle text = {HudSemiBoldFont(), kSmallSize * s, 0.3f * s, true};
    for (int i = 0; i < kHudMenuToggleRows; i++) {
        const HudRect& row = p.menuToggleRows[i];
        float middleY = g.Y((row.y0 + row.y1) * 0.5f);
        float left = g.X(row.x0) + 8.f * s;
        HudControl control = kHudMenuToggles[i];
        HudToggle toggle = HudToggle::KeysPanel;
        bool isOn = HudToggleOf(control, &toggle) && HudIsOn(toggle);
        bool isHovered = hovered == control;
        if (isHovered) {
            HudFillRect(drawList, corner(row.x0 + 2.f, row.y0), corner(row.x1 - 2.f, row.y1), Col(kInk, 0.16f));
        }
        float alpha = isHovered || isOn ? 1.f : kMuted;
        if (isOn) {
            ImVec2 center = ImVec2(left + 4.f * s, middleY);
            DrawIcon(drawList, HudIcon::Check, ImVec2(center.x, center.y + 1.f * s), 4.f * s, Col(kBlack, 0.8f),
                     2.f * s);
            DrawIcon(drawList, HudIcon::Check, center, 4.f * s, Col(kInk, alpha), 2.f * s);
        }
        DrawLabel(drawList, text, left + 14.f * s, CapCenteredBaseline(text, middleY), Col(kInk, alpha),
                  kHudToggles[(int)toggle].menuLabel, Align::Left, s);
    }

    float lineY = g.Y((p.menuToggleRows[kHudMenuToggleRows - 1].y1 + p.panelSizeRow.y0) * 0.5f);
    HudFillRect(drawList, ImVec2(g.X(p.menu.x0 + 8.f), lineY - 0.5f * s),
                ImVec2(g.X(p.menu.x1 - 8.f), lineY + 0.5f * s), Col(kInk, 0.2f));
    float middleY = g.Y((p.panelSizeRow.y0 + p.panelSizeRow.y1) * 0.5f);
    float baseline = CapCenteredBaseline(text, middleY);
    DrawLabel(drawList, text, g.X(p.panelSizeRow.x0) + 22.f * s, baseline, Col(kInk), "Panel size", Align::Left, s);
    char percent[8];
    snprintf(percent, sizeof(percent), "%d%%", (int)std::lround(overlayScale * 100.f));
    DrawLabel(drawList, text, g.X((p.panelSmaller.x1 + p.panelBigger.x0) * 0.5f), baseline, Col(kInk), percent,
              Align::Center, s);
    for (HudControl control : {HudControl::PanelSmaller, HudControl::PanelBigger}) {
        bool isBigger = control == HudControl::PanelBigger;
        const HudRect& r = isBigger ? p.panelBigger : p.panelSmaller;
        bool canStep = HudStepOverlayScale(overlayScale, isBigger ? 1 : -1) != overlayScale;
        bool isHovered = hovered == control && canStep;
        if (isHovered) {
            HudFillRect(drawList, corner(r.x0, r.y0), corner(r.x1, r.y1), Col(kInk, 0.16f));
        }
        ImU32 ink = Col(kInk, canStep ? (isHovered ? 1.f : kMuted) : 0.25f);
        float middleX = g.X((r.x0 + r.x1) * 0.5f);
        HudFillRect(drawList, ImVec2(middleX - 4.f * s, middleY - 0.75f * s),
                    ImVec2(middleX + 4.f * s, middleY + 0.75f * s), ink);
        if (isBigger) {
            HudFillRect(drawList, ImVec2(middleX - 0.75f * s, middleY - 4.f * s),
                        ImVec2(middleX + 0.75f * s, middleY + 4.f * s), ink);
        }
    }
}

// Fit one part of the kill line without splitting a UTF-8 character.
template <size_t N>
static const char* FitLabel(const TextStyle& style, const char (&text)[N], float room, char (&shortened)[N + 3]) {
    if (TextWidth(style.font, style.size, text, style.tracking) <= room) {
        return text;
    }
    float width = TextWidth(style.font, style.size, "...", style.tracking);
    if (width > room) {
        return "";
    }
    ImFontBaked* baked = style.font->GetFontBaked(style.size);
    const char* end = text;
    while (*end != '\0') {
        unsigned int codePoint = 0;
        int bytes = NextCharacter(end, &codePoint);
        width += baked->GetCharAdvance((ImWchar)codePoint) + style.tracking;
        if (width > room) {
            break;
        }
        end += bytes;
    }
    memcpy(shortened, text, end - text);
    memcpy(shortened + (end - text), "...", 4);
    return shortened;
}

static void DrawKillLine(ImDrawList* drawList, const HudPanelFrame& frame, const ButtonsGeometry& g) {
    const HudButtonsPanelGeometry& p = g.p;
    if (p.killLine.IsEmpty()) {
        return;
    }
    float s = g.s;
    float middleY = g.Y((p.killLine.y0 + p.killLine.y1) * 0.5f);
    TextStyle text = {HudSemiBoldFont(), kSmallSize * s, 0.3f * s, true};
    TextStyle names = {HudBoldFont(), kSmallSize * s, 0.3f * s, true};
    const char* separator = " \xC2\xB7 ";
    float arrow = 18.f * s;
    float leftWidth = TextWidth(text.font, text.size, frame.killLineLeft, text.tracking);
    float sepWidth = TextWidth(text.font, text.size, separator, text.tracking);
    float killerWidth = TextWidth(names.font, names.size, frame.killerName, names.tracking);
    float victimWidth = TextWidth(names.font, names.size, frame.victimName, names.tracking);
    float rightWidth = TextWidth(text.font, text.size, frame.killLineRight, text.tracking);
    float full =
        leftWidth + sepWidth + killerWidth + arrow + victimWidth + (rightWidth > 0.f ? sepWidth + rightWidth : 0.f);
    float x = g.X(p.killLine.x0 + 6.f);
    float room = g.X(p.killLine.x1 - 6.f) - x;
    float fit = HudFitHeader(full, 0.f, room, 0.8f).scale;
    text.size *= fit;
    text.tracking *= fit;
    names.size *= fit;
    names.tracking *= fit;
    arrow *= fit;
    // At small scales ImGui rounds the baked font size. Measure the actual advances again after fitting.
    const char* killer = frame.killerName;
    const char* victim = frame.victimName;
    const char* notes = frame.killLineRight;
    char shortKiller[sizeof(frame.killerName) + 3], shortVictim[sizeof(frame.victimName) + 3];
    char shortNotes[sizeof(frame.killLineRight) + 3];
    if (fit < 1.f) {
        float available = room - arrow - TextWidth(text.font, text.size, frame.killLineLeft, text.tracking) -
                          (rightWidth > 0.f ? 2.f : 1.f) * TextWidth(text.font, text.size, separator, text.tracking);
        float first = TextWidth(names.font, names.size, killer, names.tracking);
        float second = TextWidth(names.font, names.size, victim, names.tracking);
        notes = FitLabel(text, frame.killLineRight, std::max(available * 0.5f, available - first - second), shortNotes);
        float nameRoom = available - TextWidth(text.font, text.size, notes, text.tracking);
        killer = FitLabel(names, frame.killerName, std::max(nameRoom * 0.5f, nameRoom - second), shortKiller);
        victim = FitLabel(names, frame.victimName, std::max(nameRoom * 0.5f, nameRoom - first), shortVictim);
    }
    ImU32 muted = Col(kInk, kMuted);
    x += DrawLabel(drawList, text, x, CapCenteredBaseline(text, middleY), muted, frame.killLineLeft, Align::Left, s);
    x += DrawLabel(drawList, text, x, CapCenteredBaseline(text, middleY), muted, separator, Align::Left, s);
    x += DrawLabel(drawList, names, x, CapCenteredBaseline(names, middleY), Col(kInk), killer, Align::Left, s);
    float cx = x + arrow * 0.5f;
    float h = 3.5f * s * fit;
    drawList->AddTriangleFilled(ImVec2(cx + h * 0.85f, middleY), ImVec2(cx - h * 0.85f, middleY - h),
                                ImVec2(cx - h * 0.85f, middleY + h), Col(kInk, kMuted));
    x += arrow;
    x += DrawLabel(drawList, names, x, CapCenteredBaseline(names, middleY), Col(kInk), victim, Align::Left, s);
    if (notes[0] != '\0') {
        x += DrawLabel(drawList, text, x, CapCenteredBaseline(text, middleY), muted, separator, Align::Left, s);
        DrawLabel(drawList, text, x, CapCenteredBaseline(text, middleY), muted, notes, Align::Left, s);
    }
}

static void DrawSeenLine(ImDrawList* drawList, const HudPanelFrame& frame, const ButtonsGeometry& g) {
    const HudRect& line = g.p.seenLine;
    if (line.IsEmpty() || !frame.isSeenKnown) {
        return;
    }
    float s = g.s;
    char fired[16];
    char seen[16];
    char behind[16];
    snprintf(fired, sizeof(fired), "%ld", std::lround(frame.firedSpeed));
    snprintf(seen, sizeof(seen), "%ld", std::lround(frame.seenSpeed));
    snprintf(behind, sizeof(behind), "%ld ms",
             std::lround(frame.seenLatencyTicks * HudTickIntervalOrDefault(frame.tickInterval) * 1000.f));
    auto ink = [&](float speed) {
        bool isMoving =
            frame.hasKillerThreshold && HudSpeedAccuracyFor(speed, frame.killerThreshold) == HudSpeedAccuracy::Moving;
        return Col(isMoving ? kHudRed : kInk);
    };
    struct Piece {
        const char* text;
        ImU32 color;
    };
    ImU32 muted = Col(kInk, kMuted);
    const Piece pieces[] = {{"fired at ", muted},
                            {fired, ink(frame.firedSpeed)},
                            {" u/s  \xC2\xB7  on screen ", muted},
                            {seen, ink(frame.seenSpeed)},
                            {" u/s, ", muted},
                            {behind, Col(kInk)},
                            {" behind", muted}};
    TextStyle text = {HudSemiBoldFont(), kSmallSize * s, 0.3f * s, true};
    float full = 0.f;
    for (const Piece& piece : pieces) {
        full += TextWidth(text.font, text.size, piece.text, text.tracking);
    }
    float x = g.X(line.x0 + 6.f);
    float fit = HudFitHeader(full, 0.f, g.X(line.x1 - 6.f) - x, 0.6f).scale;
    text.size *= fit;
    text.tracking *= fit;
    float baseline = CapCenteredBaseline(text, g.Y((line.y0 + line.y1) * 0.5f));
    for (const Piece& piece : pieces) {
        x += DrawLabel(drawList, text, x, baseline, piece.color, piece.text, Align::Left, s);
    }
}

static void DrawReplayButtons(ImDrawList* drawList, const HudButtonsPanelStyle& style, const ButtonsGeometry& g,
                              HudControl hovered) {
    float s = g.s;
    const HudButtonsPanelGeometry& p = g.p;
    auto corner = [&](float x, float y) { return ImVec2(g.X(x), g.Y(y)); };
    TextStyle text = {HudSemiBoldFont(), kSmallSize * s, 0.3f * s, false};
    float arrowRadius = 4.5f * s;
    float gap = 3.5f * s;
    for (int row = 0; row < kHudReplayRows && !p.replayBack[row].IsEmpty(); row++) {
        char seconds[8];
        snprintf(seconds, sizeof(seconds), "%g s", kHudReplaySeconds[row]);
        float groupWidth = 2.f * arrowRadius + gap + TextWidth(text.font, text.size, seconds, text.tracking);
        for (int i = 0; i < 2; i++) {
            bool isBack = i == 0;
            HudControl control = HudReplayControl(row, isBack);
            const HudRect& r = isBack ? p.replayBack[row] : p.replayForward[row];
            ImVec2 a = corner(r.x0, r.y0), b = corner(r.x1, r.y1);
            bool isHovered = hovered == control;
            bool isPressed = style.activeControl == control && isHovered;
            DrawControlBox(drawList, a, b, isHovered, isPressed, s);
            ImU32 ink = isPressed ? Col(kKeyText) : Col(kInk, isHovered ? 1.f : kMuted);
            float middleY = (a.y + b.y) * 0.5f;
            float left = (a.x + b.x - groupWidth) * 0.5f;
            float arrowX = isBack ? left + arrowRadius : left + groupWidth - arrowRadius;
            float textX = isBack ? left + 2.f * arrowRadius + gap : left;
            DrawCircularArrow(drawList, ImVec2(arrowX, middleY + 0.5f * s), arrowRadius, !isBack, ink, s);
            DrawLabel(drawList, text, textX, CapCenteredBaseline(text, middleY), ink, seconds, Align::Left, s);
        }
    }
}

static void DrawControls(ImDrawList* drawList, const HudPanelStyle& style, const Geometry& g, HudControl hovered) {
    float s = g.s;
    const HudPanelGeometry& p = g.p;
    auto corner = [&](float x, float y) { return ImVec2(g.X(x), g.Y(y)); };

    for (int i = 0; i < 2; i++) {
        bool isKeys = i == 0;
        const HudRect& r = isKeys ? p.lanesToggle : p.infoToggle;
        HudControl control = isKeys ? HudControl::LanesToggle : HudToggleControl(HudToggle::ShotInfo);
        bool isOpen = isKeys ? p.hasLanes : p.hasShotInfo;
        ImVec2 a = corner(r.x0, r.y0), b = corner(r.x1, r.y1);
        bool isHovered = hovered == control;
        if (isHovered) {
            HudFillRect(drawList, a, b, Col(kInk, 0.16f));
        }
        ImU32 ink = Col(kInk, isHovered ? 1.f : kMuted);
        float chevronX = b.x - 5.f * s;
        float middleY = (a.y + b.y) * 0.5f;
        if (isOpen) {
            ImVec2 points[3] = {ImVec2(chevronX - 3.f * s, middleY - 1.5f * s), ImVec2(chevronX, middleY + 1.5f * s),
                                ImVec2(chevronX + 3.f * s, middleY - 1.5f * s)};
            drawList->AddPolyline(points, 3, ink, 1.5f * s, 0);
        } else {
            ImVec2 points[3] = {ImVec2(chevronX - 1.5f * s, middleY - 3.f * s), ImVec2(chevronX + 1.5f * s, middleY),
                                ImVec2(chevronX - 1.5f * s, middleY + 3.f * s)};
            drawList->AddPolyline(points, 3, ink, 1.5f * s, 0);
        }
        TextStyle label = {HudBoldFont(), kCapsSize * s, 0.6f * s, true};
        DrawLabel(drawList, label, chevronX - 6.f * s, CapCenteredBaseline(label, middleY), ink,
                  isKeys ? "KEYS" : "INFO", Align::Right, s);
    }

    {
        const HudRect& r = p.resizeHandle;
        bool isActive = style.activeControl == HudControl::GraphResize;
        bool isHovered = hovered == HudControl::GraphResize || isActive;
        float top = g.Y(r.y0), bottom = g.Y(r.y1);
        float middleX = g.X((r.x0 + r.x1) * 0.5f);
        float middleY = (top + bottom) * 0.5f;
        if (isHovered) {
            float edge = g.X(r.x0);
            HudFillRect(drawList, ImVec2(edge, top), ImVec2(edge + RuleWidth(s), bottom),
                        Col(kInk, isActive ? 0.9f : 0.5f));
        }
        HudFillRect(drawList, ImVec2(middleX - 1.25f * s, middleY - 12.f * s),
                    ImVec2(middleX + 1.25f * s, middleY + 12.f * s), Col(kInk, isHovered ? 1.f : kMuted), 1.25f * s);
        if (isHovered) {
            char label[24];
            snprintf(label, sizeof(label), "%.1f s shown", p.windowSeconds);
            TextStyle chip = {HudBoldFont(), kCapsSize * s, 0.4f * s, false};
            float width = TextWidth(chip.font, chip.size, label, chip.tracking);
            float x = g.X(p.plotLeft);
            float chipMiddle = g.Y(p.graphTop - 9.f);
            HudFillRect(drawList, ImVec2(x - 4.f * s, chipMiddle - 6.5f * s),
                        ImVec2(x + width + 4.f * s, chipMiddle + 6.5f * s), Col(kBlack, 0.85f), 2.f * s);
            DrawLabel(drawList, chip, x, CapCenteredBaseline(chip, chipMiddle), Col(kInk), label, Align::Left, s);
        }
    }

    DrawControlPanelToggle(drawList, style, g, hovered);
    DrawMenuToggle(drawList, style, g, hovered);
}

static void RecordCost(double microseconds) {
    costTotalMicroseconds += microseconds;
    costMaxMicroseconds = microseconds > costMaxMicroseconds ? microseconds : costMaxMicroseconds;
    costFrames++;

    auto now = std::chrono::steady_clock::now();
    double elapsed = std::chrono::duration<double>(now - costWindowStart).count();
    if (elapsed >= kCostReportSeconds) {
        Log("%s%.1f%s, %.1f us max over %d frames", kHudLogPanelCost, costTotalMicroseconds / costFrames,
            kHudLogAverage, costMaxMicroseconds, costFrames);
        costTotalMicroseconds = 0.0;
        costMaxMicroseconds = 0.0;
        costFrames = 0;
        costWindowStart = now;
    }
}

static float ScaleFor(float userScale, ImVec2 displaySize) { return displaySize.y / 1080.f * userScale; }

static void DrawFade(ImDrawList* drawList, float backgroundOpacity, ImVec2 a, ImVec2 b, float s) {
    float fade = ClampToRange(backgroundOpacity * 0.9f, kFadeAlpha, 0.94f);
    float fadeEnd = a.x + 36.f * s;
    HorizontalGradient(drawList, a, ImVec2(fadeEnd, b.y), Col(kBlack, 0.f), Col(kBlack, fade));
    HorizontalGradient(drawList, ImVec2(fadeEnd, a.y), b, Col(kBlack, fade), Col(kBlack, fade + kFadeRightExtra));
}

static void DrawHighlight(ImDrawList* drawList, bool isHighlighted, ImVec2 a, ImVec2 b, float s) {
    if (isHighlighted) {
        HudStrokeRect(drawList, a, b, Col(kInk, 0.35f), 0.f, 1.f * s);
    }
}

static HudRect RectOf(const HudPanelLayout& panel) {
    return {panel.position.x, panel.position.y, panel.position.x + panel.size.x, panel.position.y + panel.size.y};
}

static void DrawLatency(ImDrawList* drawList, const HudPanelFrame& frame, float s) {
    if (!HudIsOn(HudToggle::Latency) || !frame.hasPlayer || !(frame.latencyTicks > 0.f)) {
        return;
    }
    float ms = frame.latencyTicks * HudTickIntervalOrDefault(frame.tickInterval) * 1000.f;
    char text[64];
    snprintf(text, sizeof(text), "latency %ld ms  \xC2\xB7  %.1f ticks", std::lround(ms), frame.latencyTicks);
    DrawLabel(drawList, {HudSemiBoldFont(), kBodySize * s, 0.5f * s, true}, 10.f * s, 20.f * s, Col(kInk), text,
              Align::Left, s);
}

static float shownZoom = 1.f;
static float secondsWithoutPlayer = kHudNoPlayerHoldSeconds;
static bool wasPanelDrawn = false;
static bool wasMenuOpen = false;
static float menuScreenTop = 0.f;
static float menuScreenRight = 0.f;
static float menuScale = 1.f;

HudPanelLayout DrawHudPanel(const HudPanelStyle& style, ImVec2 displaySize) {
    HudPanelLayout layout = {};
    if (displaySize.x <= 0.f || displaySize.y <= 0.f) {
        return layout;
    }

    auto start = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lock(frameMutex);
        drawnFrame = publishedFrame;
    }
    drawnFrame.speed = HudDrawnSpeed(drawnFrame.previousSpeed, drawnFrame.speed, drawnFrame.tickFraction);
    const HudPanelFrame& frame = drawnFrame;

    float s = ScaleFor(style.scale, displaySize);
    HudPanelOptions options;
    options.graphSeconds = HudGraphSeconds();
    options.tickInterval = frame.tickInterval;
    options.showsLanes = HudIsOn(HudToggle::KeyLanes);
    options.isMenuOpen = style.showsControls && style.isMenuOpen;
    shownZoom = HudEaseGraphZoom(shownZoom, style.graphZoom, ImGui::GetIO().DeltaTime);
    options.zoom = shownZoom;
    options.showsSpeed = HudIsOn(HudToggle::SpeedReadout);
    options.showsDistance = HudIsOn(HudToggle::LimitDistance);
    options.showsTagged = HudIsOn(HudToggle::Tagged);
    options.showsTickNumbers = HudIsOn(HudToggle::TickNumbers);
    options.showsShotInfo = HudIsOn(HudToggle::ShotInfo);
    HudPanelGeometry parts = HudPanelGeometryFor(options);
    if (parts.width * s > displaySize.x) {
        options.graphSeconds = HudGraphSecondsForWidth(displaySize.x / s, frame.tickInterval);
        parts = HudPanelGeometryFor(options);
    }
    ImVec2 panelSize = ImVec2(parts.width * s, parts.height * s);
    HudRect placed =
        HudPlacedRect(style.fractionX, style.fractionY, panelSize.x, panelSize.y, displaySize.x, displaySize.y);
    ImVec2 panelPosition = ImVec2(placed.x0, placed.y0);
    if (options.isMenuOpen) {
        options.menuBounds = {-panelPosition.x / s, -panelPosition.y / s, (displaySize.x - panelPosition.x) / s,
                              (displaySize.y - panelPosition.y) / s};
        if (wasMenuOpen && s != menuScale && style.hasCursor) {
            menuScreenTop = HudScaleAround(menuScreenTop, style.cursorY, s / menuScale);
            menuScreenRight = HudScaleAround(menuScreenRight, style.cursorX, s / menuScale);
        }
        options.hasMenuPlace = wasMenuOpen;
        options.menuTop = (menuScreenTop - panelPosition.y) / s;
        options.menuRight = (menuScreenRight - panelPosition.x) / s;
        parts = HudPanelGeometryFor(options);
        menuScreenTop = panelPosition.y + parts.menu.y0 * s;
        menuScreenRight = panelPosition.x + parts.menu.x1 * s;
        menuScale = s;
    }
    wasMenuOpen = options.isMenuOpen;
    layout.position = panelPosition;
    layout.size = panelSize;
    layout.scale = s;
    layout.tickInterval = frame.tickInterval;
    layout.geometry = parts;
    secondsWithoutPlayer =
        frame.hasPlayer ? 0.f : std::min(kHudNoPlayerHoldSeconds, secondsWithoutPlayer + ImGui::GetIO().DeltaTime);
    layout.isDrawn =
        HudIsPanelShown(frame.hasPlayer, frame.arePlayersUnreadable, style.showsControls, secondsWithoutPlayer);
    if (layout.isDrawn != wasPanelDrawn) {
        wasPanelDrawn = layout.isDrawn;
        Log("HUD: panel %s", layout.isDrawn ? "shown" : "hidden, no player");
    }
    if (!layout.isDrawn) {
        return layout;
    }
    ImVec2 panelEnd = ImVec2(panelPosition.x + panelSize.x, panelPosition.y + panelSize.y);
    Geometry g = {panelPosition, s, parts};

    HudControl hovered = HudControl::None;
    if (style.showsControls && style.hasCursor) {
        hovered = HudControlAt(parts, (style.cursorX - panelPosition.x) / s, (style.cursorY - panelPosition.y) / s);
    }

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    DrawFade(drawList, style.backgroundOpacity, panelPosition, panelEnd, s);
    DrawHighlight(drawList, style.isHighlighted, panelPosition, panelEnd, s);

    layout.markerCount = CollectMarkers(frame, g, layout.markers);
    int markedTick = -1;
    if (style.activeControl == HudControl::ShotMarker) {
        markedTick = style.activeMarkerTick;
    } else if (style.showsControls && style.hasCursor && hovered == HudControl::None &&
               style.activeControl == HudControl::None) {
        int i = HudMarkerAt(layout.markers, layout.markerCount, (style.cursorX - panelPosition.x) / s,
                            (style.cursorY - panelPosition.y) / s);
        markedTick = i >= 0 ? layout.markers[i].tick : -1;
    }
    const HudBurst* markedBurst = markedTick >= 0 ? frame.shots.BurstAt(markedTick) : nullptr;
    if (markedBurst == nullptr) {
        markedBurst = HudLandedBurst(frame.shots, frame.landedShotTick);
        markedTick = markedBurst != nullptr ? markedBurst->tick : -1;
    }
    const HudBurst& shownBurst = markedBurst != nullptr ? *markedBurst : frame.shots.LatestBurst();

    DrawReadout(drawList, frame, g, style.showsControls);
    DrawCredit(drawList, g, hovered);
    DrawBar(drawList, frame, g);
    DrawGraph(drawList, frame, g, markedTick);
    DrawShotRow(drawList, frame, g, shownBurst);
    DrawLatency(drawList, frame, s);
    if (style.showsControls) {
        DrawControls(drawList, style, g, hovered);
    }

    RecordCost(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
    return layout;
}

void DrawHudPanelMenu(const HudPanelStyle& style, const HudPanelLayout& panel) {
    if (!style.showsControls || !panel.isDrawn || panel.geometry.menu.IsEmpty()) {
        return;
    }
    Geometry g = {panel.position, panel.scale, panel.geometry};
    float s = panel.scale;
    HudControl hovered =
        HudControlAt(panel.geometry, (style.cursorX - panel.position.x) / s, (style.cursorY - panel.position.y) / s);
    DrawMenu(ImGui::GetForegroundDrawList(), g, hovered, style.scale);
}

constexpr float kButtonsDockGap = 2.f;

HudButtonsPanelLayout DrawHudButtonsPanel(const HudButtonsPanelStyle& style, const HudPanelLayout& mainPanel,
                                          ImVec2 displaySize) {
    HudButtonsPanelLayout layout = {};
    if (displaySize.x <= 0.f || displaySize.y <= 0.f) {
        return layout;
    }

    auto start = std::chrono::steady_clock::now();
    const HudPanelFrame& frame = drawnFrame;
    float s = ScaleFor(style.scale, displaySize);
    HudButtonsPanelOptions options;
    options.showsReplayButtons = HudIsOn(HudToggle::ReplayButtons);
    options.showsSteps = frame.steps[(int)HudStepMode::Duels].state != HudStepsState::NoFile;
    options.hasKillLine = frame.hasKillLine;
    options.hasSeenLine = frame.hasSeenLine;
    HudButtonsPanelGeometry parts = HudButtonsPanelGeometryFor(options);
    if (parts.width <= 0.f) {
        return layout;
    }

    float width = parts.width * s;
    float rowHeight = parts.rowHeight * s;
    float aboveHeight = parts.AboveHeight() * s;
    float lineRoom = (parts.stepsRowHeight + kHudKillLineHeight + kHudSeenLineHeight) * s;
    HudRect docked = HudDockedButtonsRow(RectOf(mainPanel), width, rowHeight, lineRoom, kButtonsDockGap * s,
                                         displaySize.x, displaySize.y);
    ImVec2 row;
    if (style.isDocked && mainPanel.size.x > 0.f) {
        row = ImVec2(docked.x0, docked.y0);
    } else {
        HudRect placed =
            HudPlacedRect(style.fractionX, style.fractionY, width, rowHeight, displaySize.x, displaySize.y, lineRoom);
        row = ImVec2(placed.x0, placed.y0);
    }
    ImVec2 position = ImVec2(row.x, row.y - aboveHeight);
    ImVec2 end = ImVec2(row.x + width, row.y + rowHeight);
    layout.position = position;
    layout.size = ImVec2(width, rowHeight + aboveHeight);
    layout.scale = s;
    layout.rowTop = aboveHeight;
    layout.geometry = parts;
    layout.dockedRight = docked.x1;
    layout.dockedTop = docked.y0;
    if (!style.showsControls) {
        return layout;
    }
    layout.isDrawn = true;
    ButtonsGeometry g = {row, s, parts};

    HudControl hovered = HudControl::None;
    if (style.hasCursor) {
        hovered = HudButtonsPanelControlAt(parts, (style.cursorX - row.x) / s, (style.cursorY - row.y) / s);
    }

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    DrawFade(drawList, style.backgroundOpacity, position, end, s);
    DrawHighlight(drawList, style.isHighlighted, position, end, s);
    DrawReplayButtons(drawList, style, g, hovered);
    DrawSteps(drawList, frame, style, g, hovered);
    DrawTickSteps(drawList, style, g, hovered);
    DrawKillLine(drawList, frame, g);
    DrawSeenLine(drawList, frame, g);

    costTotalMicroseconds +=
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    return layout;
}

static void DrawPlayPauseIcon(ImDrawList* drawList, ImVec2 a, ImVec2 b, bool isPaused, ImU32 ink, float s) {
    ImVec2 c = ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    if (isPaused) {
        float h = 5.f * s;
        drawList->AddTriangleFilled(ImVec2(c.x - h * 0.7f, c.y - h), ImVec2(c.x + h, c.y),
                                    ImVec2(c.x - h * 0.7f, c.y + h), ink);
        return;
    }
    float h = 4.5f * s, w = 2.f * s, gap = 1.75f * s;
    HudFillRect(drawList, ImVec2(c.x - gap - w, c.y - h), ImVec2(c.x - gap, c.y + h), ink);
    HudFillRect(drawList, ImVec2(c.x + gap, c.y - h), ImVec2(c.x + gap + w, c.y + h), ink);
}

static void DrawSectionLabel(ImDrawList* drawList, float x, float baseline, const char* text, float s) {
    TextStyle caps = {HudBoldFont(), kCapsSize * s, 0.8f * s, true};
    DrawLabel(drawList, caps, x, baseline, Col(kInk, kMuted), text, Align::Left, s);
}

static void DrawDivider(ImDrawList* drawList, float x0, float x1, float y, float s) {
    HudFillRect(drawList, ImVec2(x0, y), ImVec2(x1, y + RuleWidth(s)), Col(kInk, kGhost));
}

static void DrawGrip(ImDrawList* drawList, const ButtonsGeometry& g, const HudRect& r, ImU32 ink) {
    float s = g.s;
    float cx = g.X((r.x0 + r.x1) * 0.5f), cy = g.Y((r.y0 + r.y1) * 0.5f);
    float dot = 1.f * s;
    for (int column = -1; column <= 1; column += 2) {
        for (int row = -1; row <= 1; row++) {
            float x = cx + column * 2.5f * s, y = cy + row * 4.f * s;
            HudFillRect(drawList, ImVec2(x - dot, y - dot), ImVec2(x + dot, y + dot), ink);
        }
    }
}

static void DrawSpeedSection(ImDrawList* drawList, const HudControlPanelStyle& style, const ButtonsGeometry& g,
                             const HudControlPanelGeometry& p, HudControl hovered) {
    float s = g.s;
    char value[16];
    HudFormatTimeScale(style.timeScale, value, sizeof(value));
    TextStyle text = {HudSemiBoldFont(), kSmallSize * s, 0.3f * s, true};
    DrawLabel(drawList, text, g.X(p.speedPresets[kHudSpeedPresetCount - 1].x1), g.Y(p.speedLabelBaseline), Col(kInk),
              value, Align::Right, s);
    for (int i = 0; i < kHudSpeedPresetCount; i++) {
        HudControl control = HudSpeedPresetControl(i);
        const HudRect& preset = p.speedPresets[i];
        ImVec2 a = ImVec2(g.X(preset.x0), g.Y(preset.y0)), b = ImVec2(g.X(preset.x1), g.Y(preset.y1));
        bool isCurrent = HudIsSameTimeScale(style.timeScale, kHudSpeedPresets[i]);
        bool isHovered = hovered == control;
        DrawControlBox(drawList, a, b, isHovered, isCurrent || (isHovered && style.activeControl == control), s);
        char label[16];
        HudFormatTimeScale(kHudSpeedPresets[i], label, sizeof(label));
        ImU32 ink = isCurrent ? Col(kKeyText) : Col(kInk, isHovered ? 1.f : kMuted);
        TextStyle presetText = {HudSemiBoldFont(), kSmallSize * s, 0.3f * s, false};
        DrawLabel(drawList, presetText, (a.x + b.x) * 0.5f, CapCenteredBaseline(presetText, (a.y + b.y) * 0.5f), ink,
                  label, Align::Center, s);
    }
}

static void DrawKillerPov(ImDrawList* drawList, const HudPanelFrame& frame, const HudControlPanelStyle& style,
                          const ButtonsGeometry& g, const HudControlPanelGeometry& p, HudControl hovered) {
    float s = g.s;
    ImVec2 a = ImVec2(g.X(p.killerPov.x0), g.Y(p.killerPov.y0)), b = ImVec2(g.X(p.killerPov.x1), g.Y(p.killerPov.y1));
    bool isReady = frame.isKillerPovReady;
    bool isHovered = isReady && hovered == HudControl::KillerPov;
    bool isPressed = isHovered && style.activeControl == HudControl::KillerPov;
    HudFillRect(drawList, a, b, isPressed ? Col(kInk) : isHovered ? Col(kInk, 0.22f) : Col(kBlack, 0.45f));
    if (!isPressed) {
        HudStrokeRect(drawList, ImVec2(a.x + 0.5f * s, a.y + 0.5f * s), ImVec2(b.x - 0.5f * s, b.y - 0.5f * s),
                      Col(kInk, !isReady    ? kGhost
                                : isHovered ? 1.f
                                            : 0.7f),
                      0.f, 1.f * s);
    }
    ImU32 ink = isPressed ? Col(kKeyText) : Col(kInk, isReady ? 1.f : kFaint);
    TextStyle caps = {HudBoldFont(), kSmallSize * s, 1.2f * s, false};
    float arrow = 5.f * s;
    float gap = 7.f * s;
    char back[64];
    snprintf(back, sizeof(back), "BACK TO %s", frame.homeName);
    const char* word = !frame.isKillerPovBack ? "KILLER POV" : back;
    float width = 2.f * arrow + gap + TextWidth(caps.font, caps.size, word, caps.tracking);
    if (frame.isKillerPovBack && width > b.x - a.x - 2.f * gap) {
        word = "BACK";
        width = 2.f * arrow + gap + TextWidth(caps.font, caps.size, word, caps.tracking);
    }
    float left = (a.x + b.x - width) * 0.5f;
    float middleY = (a.y + b.y) * 0.5f;
    DrawCircularArrow(drawList, ImVec2(left + arrow, middleY + 0.5f * s), arrow, false, ink, s);
    DrawLabel(drawList, caps, left + 2.f * arrow + gap, CapCenteredBaseline(caps, middleY), ink, word, Align::Left, s);
}

// X-RAY with its state in a square at the right: filled with a check while on.
static void DrawXray(ImDrawList* drawList, const HudControlPanelStyle& style, const ButtonsGeometry& g,
                     const HudControlPanelGeometry& p, HudControl hovered) {
    float s = g.s;
    ImVec2 a = ImVec2(g.X(p.xray.x0), g.Y(p.xray.y0)), b = ImVec2(g.X(p.xray.x1), g.Y(p.xray.y1));
    bool isHovered = hovered == HudControl::Xray;
    bool isPressed = isHovered && style.activeControl == HudControl::Xray;
    DrawControlBox(drawList, a, b, isHovered, isPressed, s);
    ImU32 ink = isPressed ? Col(kKeyText) : Col(kInk, isHovered || style.isXrayOn ? 1.f : kMuted);
    float middleY = (a.y + b.y) * 0.5f;
    TextStyle caps = {HudBoldFont(), kCapsSize * s, 0.8f * s, false};
    DrawLabel(drawList, caps, a.x + 10.f * s, CapCenteredBaseline(caps, middleY), ink, "X-RAY", Align::Left, s);
    float half = 5.f * s;
    ImVec2 boxMin = ImVec2(b.x - 10.f * s - 2.f * half, middleY - half),
           boxMax = ImVec2(b.x - 10.f * s, middleY + half);
    if (style.isXrayOn) {
        HudFillRect(drawList, boxMin, boxMax, ink);
        DrawIcon(drawList, HudIcon::Check, ImVec2((boxMin.x + boxMax.x) * 0.5f, middleY), 3.f * s,
                 isPressed ? Col(kInk) : Col(kKeyText), 1.75f * s);
    } else {
        HudStrokeRect(drawList, ImVec2(boxMin.x + 0.5f * s, boxMin.y + 0.5f * s),
                      ImVec2(boxMax.x - 0.5f * s, boxMax.y - 0.5f * s), ink, 0.f, 1.f * s);
    }
}

// One row per step mode: ◁ WORD   3/12 ▷.
static void DrawModeSteps(ImDrawList* drawList, const HudPanelFrame& frame, const HudControlPanelStyle& style,
                          const ButtonsGeometry& g, const HudControlPanelGeometry& p, HudControl hovered) {
    float s = g.s;
    TextStyle caps = {HudBoldFont(), kCapsSize * s, 0.6f * s, true};
    TextStyle text = {HudSemiBoldFont(), kSmallSize * s, 0.3f * s, true};
    for (int mode = 0; mode < kHudStepModeCount; mode++) {
        const HudSteps& steps = frame.steps[mode];
        bool isReady = steps.state == HudStepsState::Ready;
        for (int i = 0; i < 2; i++) {
            bool isPrevious = i == 0;
            const HudRect& r = isPrevious ? p.previousSteps[mode] : p.nextSteps[mode];
            DrawStepButton(drawList, g, r, isPrevious, isReady && (isPrevious ? steps.hasPrevious : steps.hasNext),
                           HudModeStepControl((HudStepMode)mode, isPrevious), hovered, style.activeControl);
        }
        const HudRect& label = p.stepLabels[mode];
        float middleY = g.Y((label.y0 + label.y1) * 0.5f);
        DrawLabel(drawList, caps, g.X(label.x0 + 8.f), CapCenteredBaseline(caps, middleY), Col(kInk, kMuted),
                  kStepWords[mode], Align::Left, s);
        char counter[32];
        FormatStepCounter(steps, counter, sizeof(counter));
        DrawLabel(drawList, text, g.X(label.x1 - 8.f), CapCenteredBaseline(text, middleY),
                  Col(kInk, isReady ? 1.f : kFaint), counter, Align::Right, s);
    }
}

HudControlPanelLayout DrawHudControlPanel(const HudControlPanelStyle& style, ImVec2 displaySize) {
    HudControlPanelLayout layout = {};
    if (displaySize.x <= 0.f || displaySize.y <= 0.f) {
        return layout;
    }

    auto start = std::chrono::steady_clock::now();
    const HudPanelFrame& frame = drawnFrame;
    float s = ScaleFor(style.scale, displaySize);
    HudControlPanelOptions options;
    options.hasKillLine = frame.hasKillLine;
    options.hasSeenLine = frame.hasSeenLine;
    HudControlPanelGeometry parts = HudControlPanelGeometryFor(options);

    float width = parts.width * s;
    float height = parts.height * s;
    float aboveHeight = parts.AboveHeight() * s;
    HudRect body = style.isPlaced ? HudPlacedRect(style.fractionX, style.fractionY, width, height, displaySize.x,
                                                  displaySize.y, aboveHeight)
                                  : HudControlPanelHome(width, height, displaySize.x, displaySize.y);
    ImVec2 origin = ImVec2(body.x0, body.y0);
    ImVec2 position = ImVec2(origin.x, origin.y - aboveHeight);
    ImVec2 end = ImVec2(body.x1, body.y1);
    layout.position = position;
    layout.size = ImVec2(width, height + aboveHeight);
    layout.scale = s;
    layout.bodyTop = aboveHeight;
    layout.geometry = parts;
    layout.isDrawn = true;
    ButtonsGeometry g = {origin, s, parts.strip};

    HudControl hovered = HudControl::None;
    if (style.hasCursor) {
        hovered = HudControlPanelControlAt(parts, (style.cursorX - origin.x) / s, (style.cursorY - origin.y) / s);
    }
    HudButtonsPanelStyle stripStyle = {0.f, 0.f, false, false, style.backgroundOpacity, style.scale};
    stripStyle.activeControl = style.activeControl;

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    DrawFade(drawList, style.backgroundOpacity, position, end, s);
    DrawHighlight(drawList, style.isHighlighted, position, end, s);

    float left = g.X(parts.grip.x0), right = g.X(parts.close.x1);
    DrawGrip(drawList, g, parts.grip, Col(kInk, style.isHighlighted ? 1.f : kFaint));
    {
        const HudRect& r = parts.close;
        ImVec2 a = ImVec2(g.X(r.x0), g.Y(r.y0)), b = ImVec2(g.X(r.x1), g.Y(r.y1));
        bool isHovered = hovered == HudControl::ControlPanelClose;
        bool isPressed = isHovered && style.activeControl == HudControl::ControlPanelClose;
        DrawControlBox(drawList, a, b, isHovered, isPressed, s);
        DrawPopIcon(drawList, a, b, false, isPressed ? Col(kKeyText) : Col(kInk, isHovered ? 1.f : kMuted), s);
    }
    DrawReplayButtons(drawList, stripStyle, g, hovered);
    DrawTickSteps(drawList, stripStyle, g, hovered);
    {
        const HudRect& r = parts.playPause;
        ImVec2 a = ImVec2(g.X(r.x0), g.Y(r.y0)), b = ImVec2(g.X(r.x1), g.Y(r.y1));
        bool isHovered = hovered == HudControl::PlayPause;
        bool isPressed = isHovered && style.activeControl == HudControl::PlayPause;
        DrawControlBox(drawList, a, b, isHovered, isPressed, s);
        DrawPlayPauseIcon(drawList, a, b, style.isPaused, isPressed ? Col(kKeyText) : Col(kInk, isHovered ? 1.f : 0.9f),
                          s);
    }

    DrawDivider(drawList, left, right, g.Y(parts.speedDivider), s);
    DrawSectionLabel(drawList, left, g.Y(parts.speedLabelBaseline), "SPEED", s);
    DrawSpeedSection(drawList, style, g, parts, hovered);

    DrawDivider(drawList, left, right, g.Y(parts.reviewDivider), s);
    DrawKillerPov(drawList, frame, style, g, parts, hovered);
    DrawXray(drawList, style, g, parts, hovered);
    DrawModeSteps(drawList, frame, style, g, parts, hovered);

    DrawKillLine(drawList, frame, g);
    DrawSeenLine(drawList, frame, g);

    costTotalMicroseconds +=
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    return layout;
}

HudKeysPanelLayout DrawHudKeysPanel(const HudKeysPanelStyle& style, const HudPanelLayout& mainPanel,
                                    ImVec2 displaySize) {
    HudKeysPanelLayout layout = {};
    if (!HudIsOn(HudToggle::KeysPanel) || !mainPanel.isDrawn || displaySize.x <= 0.f || displaySize.y <= 0.f) {
        return layout;
    }

    auto start = std::chrono::steady_clock::now();
    const HudPanelFrame& frame = drawnFrame;
    float s = ScaleFor(style.scale, displaySize);
    HudKeysPanelGeometry parts = HudKeysPanelGeometryFor();
    ImVec2 size = ImVec2(parts.width * s, parts.height * s);
    ImVec2 position;
    if (style.isDocked && mainPanel.size.x > 0.f) {
        HudRect docked =
            HudDockedKeysPanel(RectOf(mainPanel), size.x, size.y, kKeysDockGap * s, displaySize.x, displaySize.y);
        position = ImVec2(docked.x0, docked.y0);
    } else {
        HudRect placed = HudPlacedRect(style.fractionX, style.fractionY, size.x, size.y, displaySize.x, displaySize.y);
        position = ImVec2(placed.x0, placed.y0);
    }

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    DrawHighlight(drawList, style.isHighlighted, position, ImVec2(position.x + size.x, position.y + size.y), s);
    DrawKeys(drawList, frame, parts, position, s);

    layout.position = position;
    layout.size = size;
    costTotalMicroseconds +=
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    return layout;
}
