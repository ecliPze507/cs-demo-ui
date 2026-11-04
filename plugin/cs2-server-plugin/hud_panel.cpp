#include "hud_panel.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "hud_fonts.h"
#include "hud_keyboard.h"
#include "imgui_internal.h"
#include "log.h"
#include "maths.h"

// The "Panorama" panel: drawn like part of CS2's own HUD, with no box, a black fade behind the content and the speed
// set like the health number. Top to bottom it answers what a viewer asks while a demo plays:
//   1. Can they shoot accurately right now? (state word and the speed's color)
//   2. How far off are they? ("27 under limit", the bar)
//   3. What happened on the last shot, and how to fix it? (verdict and timing, then speed, burst and age)
//   4. Why? (speed and the movement keys on one time axis, the last shot's gap to accuracy shaded)
//   5. How consistent are they? (first shots accurate)
// Green, amber and red mean the accuracy state and nothing else. Nothing moves on its own: every mark is the demo's
// value for the tick on screen.

// InputBitMask_t values, as in ui/buttons_panel.cpp.
constexpr uint64_t BUTTON_ATTACK = 0x1;
constexpr uint64_t BUTTON_JUMP = 0x2;
constexpr uint64_t BUTTON_DUCK = 0x4;
constexpr uint64_t BUTTON_FORWARD = 0x8;
constexpr uint64_t BUTTON_BACK = 0x10;
constexpr uint64_t BUTTON_MOVE_LEFT = 0x200;
constexpr uint64_t BUTTON_MOVE_RIGHT = 0x400;
constexpr uint64_t BUTTON_ATTACK2 = 0x800;
constexpr uint64_t BUTTON_SPEED = 0x10000;

// Reported to the log every this often while the panel is drawn (target: under 0.3 ms per frame).
constexpr double kCostReportSeconds = 30.0;

// Panel size at 1080p, times the resolution scale and the user's scale.
constexpr float kPanelWidth = 360.f;
constexpr float kPanelHeight = 284.f;
constexpr float kKeyboardHeight = 30.f;

static std::mutex frameMutex;
// On the heap, not static objects: with link-time code generation, MSVC 14.51 put a static HudPanelFrame (4.9 KB,
// constant-initialized, written only by whole-object copies) in read-only memory, and the first publish crashed the
// game (access violation in memcpy, 3 Nov 2026). The 3.9 KB frame before it was placed in .data.
static HudPanelFrame& publishedFrame = *new HudPanelFrame();
// Only touched by the render thread.
static HudPanelFrame& drawnFrame = *new HudPanelFrame();
static std::atomic<bool> isKeyboardVisible{true};

static double costTotalMicroseconds = 0.0;
static double costMaxMicroseconds = 0.0;
static int costFrames = 0;
static std::chrono::steady_clock::time_point costWindowStart = std::chrono::steady_clock::now();

void HudPublishPanelFrame(const HudPanelFrame& frame) {
    std::lock_guard<std::mutex> lock(frameMutex);
    publishedFrame = frame;
}

bool HudIsKeyboardVisible() { return isKeyboardVisible; }

void HudSetKeyboardVisible(bool isVisible) { isKeyboardVisible = isVisible; }

// --- Colors -----------------------------------------------------------------------------------------------------

constexpr HudRgba kInk = {242, 242, 242, 255};
constexpr HudRgba kBlack = {0, 0, 0, 255};
constexpr HudRgba kKeyText = {17, 17, 17, 255};
// Text and marks at these alphas over the fade.
constexpr float kMuted = 0.66f;
constexpr float kFaint = 0.40f;
constexpr float kGhost = 0.14f;
// The fade: transparent at the panel's far left, at least this dark under all of its content.
constexpr float kFadeAlpha = 0.72f;
constexpr float kFadeRightExtra = 0.06f;

static ImU32 Col(HudRgba color, float alpha = 1.f) {
    float a = (color.a / 255.f) * alpha;
    a = a < 0.f ? 0.f : (a > 1.f ? 1.f : a);
    return IM_COL32(color.r, color.g, color.b, (int)(a * 255.f + 0.5f));
}

static HudRgba VerdictColor(HudShotVerdict verdict) {
    switch (verdict) {
        case HudShotVerdict::Accurate:
            return HudZoneColor(0.f);
        case HudShotVerdict::Moving:
            return HudZoneColor(0.5f);
        case HudShotVerdict::Unknown:
            return kHudNeutralColor;
        case HudShotVerdict::Borderline:
            return kHudBorderlineColor;
        default:
            return HudZoneColor(1.f);
    }
}

// --- Text -------------------------------------------------------------------------------------------------------

enum class Align { Left, Right, Center };

// Letter-spaced text goes character by character: UTF-8, so the separators ("\xC2\xB7", the minus sign) stay whole.
// Returns the bytes of the character at text, and its code point.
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
    bool hasShadow;  // over the scene's bright spots the fade alone isn't always enough
};

// Draws text on a baseline, like the rest of CS2's HUD lines up its numbers. Returns its width.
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
            drawList->AddText(style.font, style.size, ImVec2(cursor, top + dy), ink, c, c + bytes);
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

// --- Shapes -----------------------------------------------------------------------------------------------------

// A rectangle shaded from one color to another, alpha included, left to right.
static void HorizontalGradient(ImDrawList* drawList, ImVec2 start, ImVec2 end, ImU32 from, ImU32 to) {
    drawList->AddRectFilledMultiColor(start, end, from, to, to, from);
}

// A quad from a segment of the curve down to the graph's floor, without anti-aliased edges.
static void AreaQuad(ImDrawList* drawList, ImVec2 left, ImVec2 right, float bottom, ImU32 color) {
    ImVec2 uv = drawList->_Data->TexUvWhitePixel;
    ImDrawIdx index = (ImDrawIdx)drawList->_VtxCurrentIdx;
    drawList->PrimWriteIdx(index);
    drawList->PrimWriteIdx((ImDrawIdx)(index + 1));
    drawList->PrimWriteIdx((ImDrawIdx)(index + 2));
    drawList->PrimWriteIdx(index);
    drawList->PrimWriteIdx((ImDrawIdx)(index + 2));
    drawList->PrimWriteIdx((ImDrawIdx)(index + 3));
    drawList->PrimWriteVtx(left, uv, color);
    drawList->PrimWriteVtx(right, uv, color);
    drawList->PrimWriteVtx(ImVec2(right.x, bottom), uv, color);
    drawList->PrimWriteVtx(ImVec2(left.x, bottom), uv, color);
}

// Equal: at the limit (borderline).
enum class Icon { Check, Cross, Up, Dash, Equal };

static Icon IconFor(HudShotVerdict verdict) {
    return verdict == HudShotVerdict::Accurate     ? Icon::Check
           : verdict == HudShotVerdict::Moving     ? Icon::Cross
           : verdict == HudShotVerdict::Unknown    ? Icon::Dash
           : verdict == HudShotVerdict::Borderline ? Icon::Equal
                                                   : Icon::Up;
}

static void DrawIcon(ImDrawList* drawList, Icon icon, ImVec2 c, float r, ImU32 color, float thickness) {
    switch (icon) {
        case Icon::Check: {
            ImVec2 points[3] = {ImVec2(c.x - r, c.y), ImVec2(c.x - r * 0.3f, c.y + r * 0.7f),
                                ImVec2(c.x + r, c.y - r * 0.7f)};
            drawList->AddPolyline(points, 3, color, 0, thickness);
            break;
        }
        case Icon::Cross:
            drawList->AddLine(ImVec2(c.x - r * 0.7f, c.y - r * 0.7f), ImVec2(c.x + r * 0.7f, c.y + r * 0.7f), color,
                              thickness);
            drawList->AddLine(ImVec2(c.x + r * 0.7f, c.y - r * 0.7f), ImVec2(c.x - r * 0.7f, c.y + r * 0.7f), color,
                              thickness);
            break;
        case Icon::Up: {
            ImVec2 points[3] = {ImVec2(c.x - r * 0.8f, c.y + r * 0.2f), ImVec2(c.x, c.y - r * 0.7f),
                                ImVec2(c.x + r * 0.8f, c.y + r * 0.2f)};
            drawList->AddPolyline(points, 3, color, 0, thickness);
            drawList->AddLine(ImVec2(c.x, c.y - r * 0.6f), ImVec2(c.x, c.y + r * 0.8f), color, thickness);
            break;
        }
        case Icon::Dash:
            drawList->AddLine(ImVec2(c.x - r * 0.7f, c.y), ImVec2(c.x + r * 0.7f, c.y), color, thickness);
            break;
        case Icon::Equal:
            drawList->AddLine(ImVec2(c.x - r * 0.7f, c.y - r * 0.35f), ImVec2(c.x + r * 0.7f, c.y - r * 0.35f), color,
                              thickness);
            drawList->AddLine(ImVec2(c.x - r * 0.7f, c.y + r * 0.35f), ImVec2(c.x + r * 0.7f, c.y + r * 0.35f), color,
                              thickness);
            break;
    }
}

// A shot on the graph: dot when accurate, cross when moving, chevron in the air, "=" at the limit, so the shape alone
// tells them apart.
static void DrawShotMark(ImDrawList* drawList, HudShotVerdict verdict, ImVec2 center, float s) {
    ImU32 color = Col(VerdictColor(verdict));
    ImU32 outline = Col(kBlack, 0.85f);
    if (verdict == HudShotVerdict::Accurate) {
        drawList->AddCircleFilled(center, 4.6f * s, outline);
        drawList->AddCircleFilled(center, 3.2f * s, color);
        return;
    }
    DrawIcon(drawList, IconFor(verdict), center, 4.f * s, outline, 4.f * s);
    DrawIcon(drawList, IconFor(verdict), center, 4.f * s, color, 2.f * s);
}

// --- What the panel says ----------------------------------------------------------------------------------------

using LiveState = HudLiveState;

static LiveState LiveStateOf(const HudPanelFrame& frame) {
    return HudLiveStateFor(frame.hasPlayer, frame.showsThreshold, frame.isOnGround, frame.speed, frame.threshold);
}

static HudRgba LiveColor(const HudPanelFrame& frame) {
    switch (LiveStateOf(frame)) {
        case LiveState::Accurate:
            return HudZoneColor(0.f);
        case LiveState::Moving:
            return HudInaccurateColor(HudBarFraction(frame.speed, frame.maxSpeed));
        case LiveState::InAir:
            return HudZoneColor(1.f);
        case LiveState::Unknown:
            return kHudNeutralColor;
        case LiveState::Borderline:
            return kHudBorderlineColor;
        default:
            return kInk;
    }
}

static const char* VerdictWord(HudShotVerdict verdict) {
    switch (verdict) {
        case HudShotVerdict::Accurate:
            return "ACCURATE";
        case HudShotVerdict::Moving:
            return "MOVING";
        case HudShotVerdict::Unknown:
            return "UNKNOWN";
        case HudShotVerdict::Borderline:
            return "AT LIMIT";
        default:
            return "IN AIR";
    }
}

// The tick the player became accurate around the latest burst's first shot: before it for an accurate shot, after it
// for a missed stop. -1 when unknown (not yet, never within half a second, or before tracking began).
static int AccurateTickOf(const HudShotSummary& shot) {
    if (shot.verdict == HudShotVerdict::Accurate) {
        return shot.ticksAccurateBefore >= 0 ? shot.tick - shot.ticksAccurateBefore : -1;
    }
    return shot.ticksUntilAccurate > 0 ? shot.tick + shot.ticksUntilAccurate : -1;
}

// --- Layout -----------------------------------------------------------------------------------------------------

struct Geometry {
    ImVec2 origin;  // the panel's top left
    float s;        // scale
    float X(float x) const { return origin.x + x * s; }
    float Y(float y) const { return origin.y + y * s; }
};

// 1080p coordinates of the parts, from the panel's top left.
constexpr float kRight = kPanelWidth - 6.f;  // the right edge every line aligns to
constexpr float kLeft = 20.f;                // the streak's left edge
constexpr float kPlotLeft = 56.f;            // where the bar, graph and lanes start (lane labels to the left)
constexpr float kBarTop = 82.f;
constexpr float kGraphTop = 106.f;
constexpr float kGraphBottom = 166.f;
constexpr float kLanesTop = 170.f;
constexpr float kLanesBottom = 224.f;
constexpr float kAxisBaseline = 236.f;
constexpr float kShotTop = 242.f;
constexpr float kKeysTop = 288.f;

struct Lane {
    uint64_t bit;
    const char* label;
};
static const Lane lanes[6] = {
    {BUTTON_FORWARD, "W"},   {BUTTON_MOVE_LEFT, "A"}, {BUTTON_BACK, "S"},
    {BUTTON_MOVE_RIGHT, "D"}, {BUTTON_SPEED, "WALK"}, {BUTTON_DUCK, "DUCK"},
};

// --- Parts ------------------------------------------------------------------------------------------------------

// 1 and 2: the speed, the state word, how far from the limit; the weapon above.
static void DrawReadout(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g) {
    float s = g.s;
    LiveState state = LiveStateOf(frame);
    HudRgba color = LiveColor(frame);

    char header[96];
    if (!frame.hasPlayer) {
        snprintf(header, sizeof(header), "No player");
    } else if (!frame.showsThreshold) {
        snprintf(header, sizeof(header), "%s", frame.weaponName);
    } else {
        snprintf(header, sizeof(header), "%s  \xC2\xB7  %slimit %d", frame.weaponName,
                 frame.isScoped ? "scoped  \xC2\xB7  " : "", HudShownUnits(frame.threshold));
    }
    DrawLabel(drawList, {HudSemiBoldFont(), 13.f * s, 0.5f * s, true}, g.X(kRight), g.Y(14.f), Col(kInk, kMuted), header,
             Align::Right, s);
    if (state == LiveState::NoPlayer) {
        return;
    }

    char speed[16];
    snprintf(speed, sizeof(speed), "%d", HudShownUnits(frame.speed));
    float numberRight = g.X(kRight - 30.f);
    float numberWidth =
        DrawLabel(drawList, {HudBoldFont(), 60.f * s, 0.f, true}, numberRight, g.Y(62.f), Col(color), speed, Align::Right, s);
    DrawLabel(drawList, {HudSemiBoldFont(), 13.f * s, 1.f * s, true}, g.X(kRight), g.Y(62.f), Col(kInk, kMuted), "U/S",
             Align::Right, s);

    float wordRight = numberRight - numberWidth - 14.f * s;
    const char* word = state == LiveState::Accurate     ? "ACCURATE"
                       : state == LiveState::InAir      ? "IN AIR"
                       : state == LiveState::Moving     ? "MOVING"
                       : state == LiveState::Unknown    ? "UNKNOWN"
                       : state == LiveState::Borderline ? "AT LIMIT"
                                                        : "SPEED";
    ImU32 wordColor = state == LiveState::NoLimit ? Col(kInk, kMuted) : Col(color);
    float wordWidth =
        DrawLabel(drawList, {HudBoldFont(), 17.f * s, 2.f * s, true}, wordRight, g.Y(40.f), wordColor, word, Align::Right, s);
    if (state != LiveState::NoLimit) {
        Icon icon = state == LiveState::Accurate     ? Icon::Check
                    : state == LiveState::InAir      ? Icon::Up
                    : state == LiveState::Unknown    ? Icon::Dash
                    : state == LiveState::Borderline ? Icon::Equal
                                                     : Icon::Cross;
        ImVec2 center = ImVec2(wordRight - wordWidth - 13.f * s, g.Y(34.f));
        DrawIcon(drawList, icon, ImVec2(center.x, center.y + 1.f * s), 6.f * s, Col(kBlack, 0.8f), 2.2f * s);
        DrawIcon(drawList, icon, center, 6.f * s, Col(color), 2.2f * s);
    }

    char distance[48];
    HudFormatLimitDistance(state, frame.speed, frame.threshold, distance, sizeof(distance));
    DrawLabel(drawList, {HudSemiBoldFont(), 14.f * s, 0.5f * s, true}, wordRight, g.Y(61.f), Col(kInk), distance,
             Align::Right, s);
}

// 2: speed as a fraction of the max speed, the limit marked.
static void DrawBar(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g) {
    float s = g.s;
    float x0 = g.X(kPlotLeft), x1 = g.X(kRight), y = g.Y(kBarTop);
    drawList->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + 5.f * s), Col(kInk, kGhost));
    float maxSpeed = frame.showsThreshold ? frame.maxSpeed : 250.f;
    float fraction = frame.hasPlayer ? HudBarFraction(frame.speed, maxSpeed) : 0.f;
    if (fraction > 0.f) {
        HudRgba color = frame.showsThreshold ? LiveColor(frame) : kHudNeutralColor;
        drawList->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + (x1 - x0) * fraction, y + 5.f * s), Col(color));
    }
    if (!frame.showsThreshold || !frame.hasPlayer) {
        return;
    }
    float limitX = x0 + (x1 - x0) * HudBarFraction(frame.threshold, frame.maxSpeed);
    drawList->AddRectFilled(ImVec2(limitX - 1.f * s, y - 4.f * s), ImVec2(limitX + 1.f * s, y + 9.f * s), Col(kInk));
    char limit[16];
    snprintf(limit, sizeof(limit), "%d", HudShownUnits(frame.threshold));
    DrawLabel(drawList, {HudSemiBoldFont(), 11.f * s, 0.5f * s, true}, limitX, y + 19.f * s, Col(kInk, kMuted), limit,
             Align::Center, s);
}

// 4: the last 128 ticks, newest at the right edge: speed over the limit line, shots on the curve, the movement keys
// underneath on the same axis, and the last shot's gap to accuracy shaded across both.
static void DrawTimeline(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g) {
    float s = g.s;
    float x0 = g.X(kPlotLeft), x1 = g.X(kRight);
    float top = g.Y(kGraphTop), bottom = g.Y(kGraphBottom);
    float lanesTop = g.Y(kLanesTop), lanesBottom = g.Y(kLanesBottom);
    float step = (x1 - x0) / (float)(kHudHistoryTicks - 1);
    float graphMax = (frame.showsThreshold && frame.maxSpeed > 0.f ? frame.maxSpeed : 250.f) * 1.05f;
    auto yFor = [&](float speed) { return bottom - ClampToRange(speed / graphMax, 0.f, 1.f) * (bottom - top); };
    float interval = frame.tickInterval > 0.f ? frame.tickInterval : 1.f / 64.f;

    // Seconds back, as faint verticals through the graph and lanes.
    for (int second = 1; second <= 2; second++) {
        float x = x1 - (second / interval) * step;
        if (x >= x0) {
            drawList->AddRectFilled(ImVec2(x, top), ImVec2(x + 1.f * s, lanesBottom), Col(kInk, 0.10f));
        }
    }
    if (frame.showsThreshold && frame.hasPlayer) {
        float y = yFor(frame.threshold);
        for (float x = x0; x < x1; x += 6.f * s) {
            drawList->AddRectFilled(ImVec2(x, y), ImVec2(x + 3.f * s < x1 ? x + 3.f * s : x1, y + 1.f * s),
                                    Col(kInk, 0.38f));
        }
    }

    // Lane guides and labels; a label lights up while its key is held.
    float laneHeight = (lanesBottom - lanesTop) / 6.f;
    bool hasKeys = frame.hasPlayer && frame.hasInputData;
    for (int i = 0; i < 6; i++) {
        float y = lanesTop + i * laneHeight;
        drawList->AddRectFilled(ImVec2(x0, y + laneHeight * 0.5f - 0.5f * s), ImVec2(x1, y + laneHeight * 0.5f + 0.5f * s),
                                Col(kInk, kGhost));
        bool isHeld = hasKeys && (frame.buttons & lanes[i].bit) != 0;
        TextStyle style = {HudBoldFont(), (lanes[i].label[1] != '\0' ? 9.f : 10.5f) * s, 0.6f * s, !isHeld};
        float labelRight = x0 - 7.f * s;
        float baseline = y + laneHeight - 1.4f * s;
        if (isHeld) {
            float width = TextWidth(style.font, style.size, lanes[i].label, style.tracking);
            drawList->AddRectFilled(ImVec2(labelRight - width - 3.f * s, y + 0.5f * s),
                                    ImVec2(labelRight + 4.f * s, y + laneHeight - 0.5f * s), Col(kInk));
        }
        DrawLabel(drawList, style, labelRight, baseline, isHeld ? Col(kKeyText) : Col(kInk, kFaint), lanes[i].label,
                 Align::Right, s);
    }

    // Time axis.
    TextStyle axis = {HudSemiBoldFont(), 10.f * s, 0.4f * s, true};
    DrawLabel(drawList, axis, x0, g.Y(kAxisBaseline), Col(kInk, kFaint), "\xE2\x88\x92" "2 s", Align::Left, s);
    DrawLabel(drawList, axis, x1 - (1.f / interval) * step, g.Y(kAxisBaseline), Col(kInk, kFaint), "\xE2\x88\x92" "1 s",
             Align::Center, s);
    DrawLabel(drawList, axis, x1, g.Y(kAxisBaseline), Col(kInk, kFaint), "now", Align::Right, s);

    if (!frame.hasPlayer || frame.history.IsEmpty()) {
        return;
    }
    int newest = frame.history.NewestTick();
    // Slow motion: the axis ends between the tick before and the newest one (HudTickClock), so the graph glides a
    // fraction of a step each frame. What lies past "now" is clipped: the curve ends at the blended speed, and a key or
    // shot on the newest tick slides in.
    float fraction = ClampToRange(frame.tickFraction, 0.f, 1.f);
    float shift = (1.f - fraction) * step;
    bool isClipped = fraction < 1.f;
    if (isClipped) {
        drawList->PushClipRect(ImVec2(x0, top - 30.f * s), ImVec2(x1, lanesBottom + 1.f * s), true);
    }
    auto xForTick = [&](int tick) { return x1 + shift - (newest - tick) * step; };

    // The last shot's gap to accuracy: a band from the shot to the tick they became accurate, through the graph and
    // the lanes, labelled on a leader at the top. Readable even when the gap is a single tick.
    const HudShotSummary& shot = frame.shots.Summary();
    int accurateTick = shot.hasShot ? AccurateTickOf(shot) : -1;
    if (accurateTick >= 0 && newest - shot.tick < kHudHistoryTicks && newest - accurateTick < kHudHistoryTicks &&
        accurateTick <= newest) {
        float a = xForTick(shot.tick < accurateTick ? shot.tick : accurateTick);
        float b = xForTick(shot.tick < accurateTick ? accurateTick : shot.tick);
        if (b - a < 3.f * s) {
            float middle = (a + b) * 0.5f;
            a = middle - 1.5f * s;
            b = middle + 1.5f * s;
        }
        HudRgba color = VerdictColor(shot.verdict);
        drawList->AddRectFilled(ImVec2(a, top), ImVec2(b, lanesBottom), Col(color, b - a > 6.f * s ? 0.22f : 0.4f));
        // The same text as the shot row (one formatter, measurement spec G10).
        char label[48];
        HudFormatShotTiming(shot, frame.tickInterval, label, sizeof(label));
        TextStyle style = {HudSemiBoldFont(), 12.f * s, 0.3f * s, true};
        float width = TextWidth(style.font, style.size, label, style.tracking);
        bool isOnLeft = b + 8.f * s + width > x1;
        float labelX = isOnLeft ? a - 8.f * s - width : b + 8.f * s;
        float baseline = top + 9.f * s;
        float leaderFrom = isOnLeft ? labelX + width + 2.f * s : b;
        float leaderTo = isOnLeft ? a : labelX - 2.f * s;
        drawList->AddRectFilled(ImVec2(leaderFrom, baseline - 4.f * s), ImVec2(leaderTo, baseline - 3.f * s), Col(color));
        DrawLabel(drawList, style, labelX, baseline, Col(color), label, Align::Left, s);
    }

    // Ticks the game drew no frame on (measurement spec G13): a faint mark under the graph. Their keys come from the
    // decoder; their speed was never read, so the curve passes straight over them.
    for (int age = 0; age < kHudHistoryTicks; age++) {
        const HudHistorySample* sample = frame.history.At(newest - age);
        if (sample != nullptr && !sample->isDrawn) {
            float x = x1 + shift - age * step;
            drawList->AddRectFilled(ImVec2(x - 0.5f * s, bottom + 1.f * s), ImVec2(x + 0.5f * s, bottom + 3.5f * s),
                                    Col(kInk, kFaint));
        }
    }

    // Key runs. A tick without keys (no sample, or an undrawn tick the decoder had nothing for) keeps the keys of the
    // tick before, for a few ticks.
    constexpr int kHoldTicks = 4;
    if (hasKeys) {
        for (int i = 0; i < 6; i++) {
            float y = lanesTop + i * laneHeight;
            int runStart = -1;
            bool wasHeld = false;
            int missing = 0;
            for (int age = kHudHistoryTicks - 1; age >= -1; age--) {
                const HudHistorySample* sample = age >= 0 ? frame.history.At(newest - age) : nullptr;
                if (sample != nullptr && !sample->isDrawn && !sample->hasButtons) {
                    sample = nullptr;
                }
                bool isHeld = false;
                if (sample != nullptr) {
                    isHeld = sample->hasButtons && (sample->buttons & lanes[i].bit) != 0;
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
                    drawList->AddRectFilled(ImVec2(from, y + 1.5f * s), ImVec2(to < x1 ? to : x1, y + laneHeight - 1.5f * s),
                                            Col(kInk, 0.82f));
                    runStart = -1;
                }
            }
        }
    } else {
        DrawLabel(drawList, {HudSemiBoldFont(), 12.f * s, 0.3f * s, true}, (x0 + x1) * 0.5f,
                 (lanesTop + lanesBottom) * 0.5f + 4.f * s, Col(kInk, kMuted), "no key data in this demo",
                 Align::Center, s);
    }

    // Area under the curve, then the curve: neutral while accurate, amber or red above the limit and in the air.
    auto drawnAt = [&](int tick) {
        const HudHistorySample* sample = frame.history.At(tick);
        return sample != nullptr && sample->isDrawn ? sample : nullptr;
    };
    int samples = 0;
    for (int age = kHudHistoryTicks - 1; age >= 0; age--) {
        samples += drawnAt(newest - age) != nullptr ? 1 : 0;
    }
    if (samples > 1) {
        drawList->PrimReserve((samples - 1) * 6, (samples - 1) * 4);
        const HudHistorySample* previous = nullptr;
        float previousX = 0.f;
        for (int age = kHudHistoryTicks - 1; age >= 0; age--) {
            const HudHistorySample* sample = drawnAt(newest - age);
            if (sample == nullptr) {
                continue;
            }
            float x = x1 + shift - age * step;
            if (previous != nullptr) {
                AreaQuad(drawList, ImVec2(previousX, yFor(previous->speed)), ImVec2(x, yFor(sample->speed)), bottom,
                         Col(kInk, 0.10f));
            }
            previous = sample;
            previousX = x;
        }
    }
    ImVec2 points[kHudHistoryTicks];
    int pointCount = 0;
    ImU32 runColor = 0;
    for (int age = kHudHistoryTicks - 1; age >= 0; age--) {
        const HudHistorySample* sample = drawnAt(newest - age);
        if (sample == nullptr) {
            continue;
        }
        ImU32 color = Col(kInk);
        if (sample->hasZone && sample->isOnGround < 0) {
            color = Col(kHudNeutralColor);
        } else if (sample->hasZone && sample->isOnGround == 0) {
            color = Col(HudZoneColor(1.f));
        } else if (sample->hasZone && sample->accuracy == HudSpeedAccuracy::Borderline) {
            color = Col(kHudBorderlineColor);
        } else if (sample->hasZone && sample->accuracy != HudSpeedAccuracy::Accurate) {
            color = Col(HudInaccurateColor(sample->fraction));
        }
        ImVec2 point = ImVec2(x1 + shift - age * step, yFor(sample->speed));
        if (pointCount > 0 && color != runColor) {
            if (pointCount > 1) {
                drawList->AddPolyline(points, pointCount, runColor, 0, 1.8f * s);
            }
            points[0] = points[pointCount - 1];
            pointCount = 1;
        }
        runColor = color;
        points[pointCount++] = point;
    }
    if (pointCount > 1) {
        drawList->AddPolyline(points, pointCount, runColor, 0, 1.8f * s);
    }

    // Shots: a guide down through the lanes, then the mark.
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < frame.shots.MarkerCount(); i++) {
            const HudShotMarker& marker = frame.shots.Marker(i);
            int age = newest - marker.tick;
            if (age < 0 || age >= kHudHistoryTicks) {
                continue;
            }
            ImVec2 center = ImVec2(x1 + shift - age * step, yFor(marker.speed));
            if (pass == 0) {
                drawList->AddRectFilled(ImVec2(center.x - 0.5f * s, center.y), ImVec2(center.x + 0.5f * s, lanesBottom),
                                        Col(kInk, 0.16f));
            } else {
                DrawShotMark(drawList, marker.verdict, center, s);
            }
        }
    }
    if (isClipped) {
        drawList->PopClipRect();
    }
}

// 3 and 5: the latest burst's first shot on the right, the first-shot streak on the left.
static void DrawShotRow(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g) {
    float s = g.s;
    float top = g.Y(kShotTop);
    if (!frame.hasPlayer) {
        return;
    }

    const HudShotSummary& shot = frame.shots.Summary();
    if (shot.hasShot) {
        int newest = frame.history.IsEmpty() ? shot.tick : frame.history.NewestTick();
        // Dimmed once it has left the graph, so an old verdict doesn't read as the current one.
        float alpha = newest - shot.tick >= kHudHistoryTicks ? 0.6f : 1.f;
        HudRgba color = VerdictColor(shot.verdict);
        char timing[48];
        HudFormatShotTiming(shot, frame.tickInterval, timing, sizeof(timing));
        if (shot.verdict == HudShotVerdict::Unknown && !shot.isTickRead) {
            snprintf(timing, sizeof(timing), "tick skipped, play slower");  // G15: the game never read it
        } else if (shot.verdict == HudShotVerdict::Unknown) {
            snprintf(timing, sizeof(timing), "ground state unknown");
        } else if (shot.verdict == HudShotVerdict::Borderline) {
            snprintf(timing, sizeof(timing), "may be inaccurate");
        } else if (timing[0] == '\0') {
            snprintf(timing, sizeof(timing), "\xE2\x80\x94");
        }
        float right = g.X(kRight);
        float timingWidth = DrawLabel(drawList, {HudBoldFont(), 15.f * s, 0.3f * s, true}, right, top + 15.f * s,
                                     Col(kInk, alpha), timing, Align::Right, s);
        float wordRight = right - timingWidth - 12.f * s;
        float wordWidth = DrawLabel(drawList, {HudBoldFont(), 15.f * s, 1.5f * s, true}, wordRight, top + 15.f * s,
                                   Col(color, alpha), VerdictWord(shot.verdict), Align::Right, s);
        DrawIcon(drawList, IconFor(shot.verdict), ImVec2(wordRight - wordWidth - 11.f * s, top + 10.f * s), 5.f * s,
                 Col(color, alpha), 2.f * s);

        float interval = frame.tickInterval > 0.f ? frame.tickInterval : 1.f / 64.f;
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
        // A tick the game never read: the speed is the reading after the shot.
        snprintf(details, sizeof(details), "%s%d u/s  \xC2\xB7  %s  \xC2\xB7  %s", shot.isTickRead ? "" : "~",
                 HudShownUnits(shot.speed), burst, ago);
        DrawLabel(drawList, {HudSemiBoldFont(), 12.5f * s, 0.3f * s, true}, right, top + 33.f * s,
                 Col(kInk, kMuted * alpha), details, Align::Right, s);
    } else if (frame.showsThreshold) {
        DrawLabel(drawList, {HudSemiBoldFont(), 13.f * s, 0.3f * s, true}, g.X(kRight), top + 15.f * s, Col(kInk, kMuted),
                 "no shot yet", Align::Right, s);
    }

    // First shots of this player's bursts (measurement spec G12): this round, then the demo so far, as far as it was
    // watched. "partial" when part of the round went unwatched (a seek), so bursts may be missing.
    const HudFirstShotCounts& counts = frame.firstShots;
    float left = g.X(kLeft);
    DrawLabel(drawList, {HudSemiBoldFont(), 10.f * s, 1.2f * s, true}, left, top + 9.f * s, Col(kInk, kFaint),
             "FIRST SHOTS", Align::Left, s);
    char count[16];
    char scope[24];
    char demo[24] = {};
    if (counts.hasRound) {
        snprintf(count, sizeof(count), "%d/%d", counts.roundAccurate, counts.roundTotal);
        snprintf(scope, sizeof(scope), "%s", counts.isWarmup ? "warmup" : counts.isPartialRound ? "partial" : "round");
        snprintf(demo, sizeof(demo), "\xC2\xB7  %d/%d demo", counts.demoAccurate, counts.demoTotal);
    } else {
        snprintf(count, sizeof(count), "%d/%d", counts.demoAccurate, counts.demoTotal);
        snprintf(scope, sizeof(scope), "demo");
    }
    float x = left;
    x += DrawLabel(drawList, {HudBoldFont(), 15.f * s, 0.3f * s, true}, x, top + 26.f * s, Col(kInk), count,
                   Align::Left, s);
    x += 5.f * s;
    x += DrawLabel(drawList, {HudSemiBoldFont(), 12.f * s, 0.2f * s, true}, x, top + 26.f * s, Col(kInk, kMuted), scope,
                   Align::Left, s);
    if (demo[0] != '\0') {
        DrawLabel(drawList, {HudSemiBoldFont(), 12.f * s, 0.2f * s, true}, x + 5.f * s, top + 26.f * s,
                 Col(kInk, kFaint), demo, Align::Left, s);
    }
    int recent = counts.recentCount;
    for (int i = 0; i < kHudBurstHistory; i++) {
        int index = i - (kHudBurstHistory - recent);
        ImU32 color = index < 0 ? Col(kInk, kGhost) : Col(VerdictColor(counts.recent[index]));
        float x = left + i * 7.f * s;
        drawList->AddRectFilled(ImVec2(x, top + 32.f * s), ImVec2(x + 5.f * s, top + 38.f * s), color);
    }
}

// Optional: the keys held right now, as CS2's key prompts, right-aligned.
static void DrawKeyboard(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g) {
    float s = g.s;
    struct Key {
        const char* label;  // NULL: a gap between groups
        uint64_t bit;
        float width;
        bool isMouse;
    };
    static const Key keys[] = {
        {"W", BUTTON_FORWARD, 22.f, false},   {"A", BUTTON_MOVE_LEFT, 22.f, false}, {"S", BUTTON_BACK, 22.f, false},
        {"D", BUTTON_MOVE_RIGHT, 22.f, false}, {nullptr, 0, 8.f, false},          {"WALK", BUTTON_SPEED, 44.f, false},
        {"DUCK", BUTTON_DUCK, 44.f, false},   {"JUMP", BUTTON_JUMP, 44.f, false},   {nullptr, 0, 8.f, false},
        {"L", BUTTON_ATTACK, 22.f, true},     {"R", BUTTON_ATTACK2, 22.f, true},
    };
    bool hasKeys = frame.hasPlayer && frame.hasInputData;
    float x = g.X(kRight);
    float y = g.Y(kKeysTop);
    float h = 21.f * s;
    for (int i = (int)(sizeof(keys) / sizeof(keys[0])) - 1; i >= 0; i--) {
        const Key& key = keys[i];
        x -= key.width * s;
        if (key.label == nullptr) {
            continue;
        }
        bool isHeld = hasKeys && (frame.buttons & key.bit) != 0;
        float w = (key.width - 3.f) * s;
        float alpha = hasKeys ? 1.f : 0.4f;
        if (isHeld) {
            drawList->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), Col(kInk));
        } else {
            drawList->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), Col(kBlack, 0.4f));
            drawList->AddRect(ImVec2(x + 0.5f * s, y + 0.5f * s), ImVec2(x + w - 0.5f * s, y + h - 0.5f * s),
                              Col(kInk, 0.35f * alpha), 0.f, 0, 1.f * s);
        }
        if (key.isMouse) {
            // A mouse outline with the left or right button filled.
            ImU32 ink = isHeld ? Col(kKeyText) : Col(kInk, kMuted * alpha);
            ImVec2 bodyMin = ImVec2(x + 5.f * s, y + 3.5f * s);
            ImVec2 bodyMax = ImVec2(x + 14.f * s, y + 17.5f * s);
            drawList->AddRect(bodyMin, bodyMax, ink, 4.5f * s, 0, 1.2f * s);
            float buttonX = key.bit == BUTTON_ATTACK ? x + 5.5f * s : x + 9.5f * s;
            drawList->AddRectFilled(ImVec2(buttonX, y + 4.f * s), ImVec2(buttonX + 4.f * s, y + 9.f * s), ink);
            continue;
        }
        TextStyle style = {HudBoldFont(), (key.label[1] != '\0' ? 10.5f : 13.f) * s, 0.8f * s, false};
        DrawLabel(drawList, style, x + w * 0.5f, y + 15.5f * s, isHeld ? Col(kKeyText) : Col(kInk, alpha), key.label,
                 Align::Center, s);
    }
}

static void RecordCost(double microseconds) {
    costTotalMicroseconds += microseconds;
    costMaxMicroseconds = microseconds > costMaxMicroseconds ? microseconds : costMaxMicroseconds;
    costFrames++;

    auto now = std::chrono::steady_clock::now();
    double elapsed = std::chrono::duration<double>(now - costWindowStart).count();
    if (elapsed >= kCostReportSeconds) {
        Log("HUD panel: %.1f us average, %.1f us max over %d frames", costTotalMicroseconds / costFrames,
            costMaxMicroseconds, costFrames);
        costTotalMicroseconds = 0.0;
        costMaxMicroseconds = 0.0;
        costFrames = 0;
        costWindowStart = now;
    }
}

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
    // Slow motion: the speed between the tick before and this one (HudTickClock); 1 at normal speed.
    drawnFrame.speed = HudDrawnSpeed(drawnFrame.previousSpeed, drawnFrame.speed, drawnFrame.tickFraction);
    const HudPanelFrame& frame = drawnFrame;
    bool withKeyboard = isKeyboardVisible;

    // 1080p is the reference size, times the factor the user set.
    float s = displaySize.y / 1080.f * style.scale;
    ImVec2 panelSize = ImVec2(kPanelWidth * s, (kPanelHeight + (withKeyboard ? kKeyboardHeight : 0.f)) * s);
    ImVec2 panelPosition =
        ImVec2(style.fractionX * displaySize.x - panelSize.x, style.fractionY * displaySize.y - panelSize.y * 0.5f);
    panelPosition.x = ClampToRange(panelPosition.x, 0.f, displaySize.x - panelSize.x);
    panelPosition.y = ClampToRange(panelPosition.y, 0.f, displaySize.y - panelSize.y);
    ImVec2 panelEnd = ImVec2(panelPosition.x + panelSize.x, panelPosition.y + panelSize.y);
    Geometry g = {panelPosition, s};

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    // The fade: csdm_overlay_background_opacity can darken it, never lighten it below kFadeAlpha behind the content.
    float fade = ClampToRange(style.backgroundOpacity * 0.9f, kFadeAlpha, 0.94f);
    float fadeEnd = panelPosition.x + panelSize.x * 0.1f;
    HorizontalGradient(drawList, panelPosition, ImVec2(fadeEnd, panelEnd.y), Col(kBlack, 0.f), Col(kBlack, fade));
    HorizontalGradient(drawList, ImVec2(fadeEnd, panelPosition.y), panelEnd, Col(kBlack, fade),
                       Col(kBlack, fade + kFadeRightExtra));
    // While hovered or dragged: an outline, so it's clear the panel can be moved.
    if (style.isHighlighted) {
        drawList->AddRect(panelPosition, panelEnd, Col(kInk, 0.35f), 0.f, 0, 1.f * s);
    }

    DrawReadout(drawList, frame, g);
    DrawBar(drawList, frame, g);
    DrawTimeline(drawList, frame, g);
    DrawShotRow(drawList, frame, g);
    if (withKeyboard) {
        DrawKeyboard(drawList, frame, g);
    }

    layout.position = panelPosition;
    layout.size = panelSize;

    RecordCost(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
    return layout;
}
