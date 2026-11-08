#include "hud_panel.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "hud_contract.h"
#include "hud_fonts.h"
#include "hud_input_bits.h"
#include "hud_settings.h"
#include "imgui_internal.h"
#include "log.h"
#include "maths.h"

// The "Panorama" panel: drawn like part of CS2's own HUD, with no box, a black fade behind the content and the speed
// set like the health number. Top to bottom it answers what a viewer asks while a demo plays:
//   1. Can they shoot accurately right now? (state word and the speed's color)
//   2. How far off are they? ("27 under limit", the bar)
//   3. Why? (speed and the movement keys on one time axis, the last shot's gap to accuracy shaded)
//   4. What happened on the last shot, and how to fix it? (its timing, large and in the verdict's colour, then speed,
//      burst and age)
//   5. Which keys are down? (the keys panel, apart from the rest: W; A S D; WALK DUCK JUMP; the mouse buttons)
// Green, amber and red mean the accuracy state and nothing else. Nothing moves on its own: every mark is the demo's
// value for the tick on screen. While the cursor is out, the panel adds its controls: show or hide the key lanes (KEYS,
// left of the graph), a grip on the left edge that stretches the graph to show up to 10 s, and the menu (≡). The first-
// shot count the panel used to end with left it in the tester's changelog v1 (5 Nov 2026); the logs still count first
// shots. The UX pass (5 Nov 2026) added ◁ 4/17 ▷ next to the replay buttons, to step through the followed player's bad
// shots in the whole demo (hud_shot_index.h); pointing at a shot on the graph shows its burst in the shot row, and a
// click plays into it. Kill review (6 Nov 2026): the replay buttons and the steps are a panel of their own, the buttons
// panel, which sits on top of this one until it's moved.

constexpr float kPi = 3.14159265f;

// Reported to the log every this often while the panel is drawn (target: under 0.3 ms per frame).
constexpr double kCostReportSeconds = 30.0;

// The panel's size and parts at 1080p come from hud_panel_layout.h, times the resolution scale and the user's scale.

static std::mutex frameMutex;
// On the heap, not static objects: with link-time code generation, MSVC 14.51 put a static HudPanelFrame (4.9 KB,
// constant-initialized, written only by whole-object copies) in read-only memory, and the first publish crashed the
// game (access violation in memcpy, 3 Nov 2026). The 3.9 KB frame before it was placed in .data.
static HudPanelFrame& publishedFrame = *new HudPanelFrame();
// Only touched by the render thread.
static HudPanelFrame& drawnFrame = *new HudPanelFrame();

static double costTotalMicroseconds = 0.0;
static double costMaxMicroseconds = 0.0;
static int costFrames = 0;
static std::chrono::steady_clock::time_point costWindowStart = std::chrono::steady_clock::now();

void HudPublishPanelFrame(const HudPanelFrame& frame) {
    std::lock_guard<std::mutex> lock(frameMutex);
    publishedFrame = frame;
}

// --- Colors -----------------------------------------------------------------------------------------------------

constexpr HudRgba kInk = kHudInk;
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

// The baseline that centers capital letters and digits on middle, for the labels inside key caps and buttons.
static float CapCenteredBaseline(const TextStyle& style, float middle) {
    ImFontBaked* baked = style.font->GetFontBaked(style.size);
    const ImFontGlyph* glyph = baked->FindGlyphNoFallback((ImWchar)'H');
    if (glyph == nullptr) {
        return middle + style.size * 0.25f;
    }
    // A glyph's corners are offsets from the line's top, and the baseline is the ascent below that top.
    return middle - (glyph->Y0 + glyph->Y1) * 0.5f + baked->Ascent;
}

// --- Shapes -----------------------------------------------------------------------------------------------------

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

static void DrawIcon(ImDrawList* drawList, HudIcon icon, ImVec2 c, float r, ImU32 color, float thickness) {
    switch (icon) {
        case HudIcon::None:
            break;
        case HudIcon::Check: {
            ImVec2 points[3] = {ImVec2(c.x - r, c.y), ImVec2(c.x - r * 0.3f, c.y + r * 0.7f),
                                ImVec2(c.x + r, c.y - r * 0.7f)};
            drawList->AddPolyline(points, 3, color, 0, thickness);
            break;
        }
        case HudIcon::Cross:
            drawList->AddLine(ImVec2(c.x - r * 0.7f, c.y - r * 0.7f), ImVec2(c.x + r * 0.7f, c.y + r * 0.7f), color,
                              thickness);
            drawList->AddLine(ImVec2(c.x + r * 0.7f, c.y - r * 0.7f), ImVec2(c.x - r * 0.7f, c.y + r * 0.7f), color,
                              thickness);
            break;
        case HudIcon::Up: {
            ImVec2 points[3] = {ImVec2(c.x - r * 0.8f, c.y + r * 0.2f), ImVec2(c.x, c.y - r * 0.7f),
                                ImVec2(c.x + r * 0.8f, c.y + r * 0.2f)};
            drawList->AddPolyline(points, 3, color, 0, thickness);
            drawList->AddLine(ImVec2(c.x, c.y - r * 0.6f), ImVec2(c.x, c.y + r * 0.8f), color, thickness);
            break;
        }
        case HudIcon::Dash:
            drawList->AddLine(ImVec2(c.x - r * 0.7f, c.y), ImVec2(c.x + r * 0.7f, c.y), color, thickness);
            break;
        case HudIcon::Equal:
            drawList->AddLine(ImVec2(c.x - r * 0.7f, c.y - r * 0.35f), ImVec2(c.x + r * 0.7f, c.y - r * 0.35f), color,
                              thickness);
            drawList->AddLine(ImVec2(c.x - r * 0.7f, c.y + r * 0.35f), ImVec2(c.x + r * 0.7f, c.y + r * 0.35f), color,
                              thickness);
            break;
    }
}

// A shot on the graph: dot when accurate, cross when moving or recovering, chevron in the air, "=" at the limit, so
// the shape alone tells them apart. White with a thin black outline, green when it did damage (Jeff's change list, 8
// Nov 2026: the white line through the panel at such shots is gone).
static void DrawShotMark(ImDrawList* drawList, HudShotVerdict verdict, bool didDamage, ImVec2 center, float s) {
    ImU32 color = Col(didDamage ? kHudGreen : kInk);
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

// A hit on the graph (hud_hits.h): a small impact burst, eight rays round a dot, outlined like the shot marks.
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
            drawList->AddLine(ImVec2(c.x + direction.x * inner, c.y + direction.y * inner),
                              ImVec2(c.x + direction.x * outer, c.y + direction.y * outer), ink, thickness);
        }
        drawList->AddCircleFilled(c, (pass == 0 ? 2.4f : 1.5f) * s, ink);
    }
}

// The bar's and the graph's full scale without a weapon limit: the knife's 250 u/s.
constexpr float kNoLimitScaleSpeed = 250.f;

// --- What the panel says ----------------------------------------------------------------------------------------

static HudLiveState LiveStateOf(const HudPanelFrame& frame) {
    return HudLiveStateFor(frame.hasPlayer, frame.showsThreshold, frame.isOnGround, frame.speed, frame.threshold);
}

static HudRgba LiveColor(const HudPanelFrame& frame) {
    return HudLiveColor(LiveStateOf(frame), HudBarFraction(frame.speed, frame.maxSpeed));
}

// --- Layout -----------------------------------------------------------------------------------------------------

struct Geometry {
    ImVec2 origin;       // the panel's top left
    float s;             // scale
    HudPanelGeometry p;  // the parts, in 1080p units from the top left (hud_panel_layout.h)
    float X(float x) const { return origin.x + x * s; }
    float Y(float y) const { return origin.y + y * s; }
};

// The buttons panel's, from its row's top left: the kill line is above it, at negative y.
struct ButtonsGeometry {
    ImVec2 origin;
    float s;
    HudButtonsPanelGeometry p;
    float X(float x) const { return origin.x + x * s; }
    float Y(float y) const { return origin.y + y * s; }
};

// The punch strip's height at the shot row's bottom edge, 1080p units: 3 was a hairline in a 720p window.
constexpr float kPunchStripHeight = 5.f;

// --- Parts ------------------------------------------------------------------------------------------------------

// 1 and 2: the speed, the state word, how far from the limit; the weapon above.
static void DrawReadout(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g, bool areControlsShown) {
    float s = g.s;
    HudLiveState state = LiveStateOf(frame);
    const HudStateLook& look = HudLookOf(state);
    HudRgba color = LiveColor(frame);

    // The weapon, then the rest: its limit, and what a CS2 update left unreadable or a speed estimated from position
    // changes ("hits off", "speed estimated"). The menu can turn the weapon and limit off (hud_weapon_line); what's
    // unreadable stays, and the layout keeps the line for it (HudPanelOptions::showsHeader).
    const char* weapon = "";
    char rest[160] = "";
    if (!frame.hasPlayer) {
        // "No player" is also free-cam; a CS2 update that renamed a required field is said apart (hud_fields.h). The
        // readout is empty then, so it has the room even without the top line.
        weapon = frame.arePlayersUnreadable ? "can't read players: CS2 update" : "No player";
    } else if (HudIsOn(HudToggle::WeaponLine)) {
        weapon = frame.weaponName;
        if (frame.showsThreshold && frame.isLimitUnknown) {
            snprintf(rest, sizeof(rest), "limit ?");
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
    // Left of the menu's ≡ while the controls are shown (HudFitHeader); the other buttons are a panel of their own.
    TextStyle headerStyle = {HudSemiBoldFont(), 13.f * s, 0.5f * s, true};
    float headerRight = areControlsShown ? g.p.headerRight : g.p.right;
    float room = g.X(headerRight) - g.X(0.f);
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

    // Without the speed (hud_speed_readout), the distance line ends at the panel's right.
    float wordRight = g.X(g.p.right);
    if (HudIsOn(HudToggle::SpeedReadout)) {
        char speed[16];
        snprintf(speed, sizeof(speed), "%d", HudShownUnits(frame.speed));
        float numberRight = g.X(g.p.right - 30.f);
        TextStyle number = {HudBoldFont(), 60.f * s, 0.f, true};
        float numberWidth =
            DrawLabel(drawList, number, numberRight, g.Y(g.p.numberBaseline), Col(color), speed, Align::Right, s);
        DrawLabel(drawList, {HudSemiBoldFont(), 13.f * s, 1.f * s, true}, g.X(g.p.right), g.Y(g.p.numberBaseline),
                  Col(kInk, kMuted), "U/S", Align::Right, s);

        // The word and the distance line keep their place while the number changes width: a counter-strafe takes it
        // from three digits to one in a quarter second, and they jumped 30 units sideways right while being read. Room
        // for three digits, the most a player's speed shows.
        float numberRoom = TextWidth(number.font, number.size, "888", number.tracking);
        wordRight = numberRight - (numberWidth > numberRoom ? numberWidth : numberRoom) - 14.f * s;
        ImU32 wordColor = state == HudLiveState::NoLimit ? Col(kInk, kMuted) : Col(color);
        float wordWidth = DrawLabel(drawList, {HudBoldFont(), 17.f * s, 2.f * s, true}, wordRight,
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
        DrawLabel(drawList, {HudSemiBoldFont(), 14.f * s, 0.5f * s, true}, wordRight, g.Y(g.p.distanceBaseline),
                  Col(kInk), distance, Align::Right, s);
    }

    // While a hit slows the player, on the left: TAGGED in the hit's pink, and by how much (tester, 7 Nov 2026: getting
    // shot didn't show; finding 53). Its own switch since 8 Nov 2026 (hud_tagged), apart from the graph's hit marks.
    char slowed[32];
    if (HudIsOn(HudToggle::Tagged) && HudFormatSlowed(frame.velocityModifier, slowed, sizeof(slowed))) {
        float left = g.X(0.f);
        DrawLabel(drawList, {HudBoldFont(), 17.f * s, 2.f * s, true}, left, g.Y(g.p.wordBaseline), Col(kHudHitColor),
                  "TAGGED", Align::Left, s);
        DrawLabel(drawList, {HudSemiBoldFont(), 14.f * s, 0.5f * s, true}, left, g.Y(g.p.distanceBaseline), Col(kInk),
                  slowed, Align::Left, s);
    }
}

// The speed bar's limit number under its mark: its style, where it's centered, and what it says. False when there's
// no limit to mark.
static const TextStyle kLimitLabel = {nullptr, 11.f, 0.5f, true};

static bool LimitLabelAt(const HudPanelFrame& frame, const Geometry& g, float* x, char* text, size_t size) {
    if (!frame.showsThreshold || !frame.hasPlayer) {
        return false;
    }
    float x0 = g.X(g.p.barLeft), x1 = g.X(g.p.right);
    *x = x0 + (x1 - x0) * HudBarFraction(frame.threshold, frame.maxSpeed);
    snprintf(text, size, "%d", HudShownUnits(frame.threshold));
    return true;
}

// Where the limit number runs from and to, so the hit labels above the graph keep clear of it.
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

// 2: speed as a fraction of the max speed, the limit marked.
static void DrawBar(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g) {
    float s = g.s;
    float x0 = g.X(g.p.barLeft), x1 = g.X(g.p.right), y = g.Y(g.p.barTop);
    drawList->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + 5.f * s), Col(kInk, kGhost));
    float maxSpeed = frame.showsThreshold ? frame.maxSpeed : kNoLimitScaleSpeed;
    float fraction = frame.hasPlayer ? HudBarFraction(frame.speed, maxSpeed) : 0.f;
    if (fraction > 0.f) {
        HudRgba color = frame.showsThreshold ? LiveColor(frame) : kHudNeutralColor;
        drawList->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + (x1 - x0) * fraction, y + 5.f * s), Col(color));
    }
    float limitX = 0.f;
    char limit[16];
    if (!LimitLabelAt(frame, g, &limitX, limit, sizeof(limit))) {
        return;
    }
    drawList->AddRectFilled(ImVec2(limitX - 1.f * s, y - 4.f * s), ImVec2(limitX + 1.f * s, y + 9.f * s), Col(kInk));
    TextStyle label = {HudSemiBoldFont(), kLimitLabel.size * s, kLimitLabel.tracking * s, kLimitLabel.hasShadow};
    DrawLabel(drawList, label, limitX, y + 19.f * s, Col(kInk, kMuted), limit, Align::Center, s);
}

// Where a tick and a speed go on the graph, the newest tick at the right edge. Slow motion glides the axis a fraction
// of a step each frame (HudTickClock). Shared by the drawing and the shots' click targets (CollectMarkers).
struct PlotScale {
    float x0 = 0.f, x1 = 0.f, top = 0.f, bottom = 0.f, step = 0.f, shift = 0.f, graphMax = 1.f;
    int newest = -1;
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
    plot.graphMax = (frame.showsThreshold && frame.maxSpeed > 0.f ? frame.maxSpeed : kNoLimitScaleSpeed) * 1.05f;
    plot.newest = frame.history.IsEmpty() ? -1 : frame.history.NewestTick();
    plot.shift = (1.f - ClampToRange(frame.tickFraction, 0.f, 1.f)) * plot.step;
    return plot;
}

// The shots on the graph, where a click takes them (HudMarkerAt), in panel units. None past "now" (slow motion slides
// the newest tick's in from there).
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

// A time axis label, back seconds before now: "−1 s", "−1.5 s"; under a second in ms, "−250 ms".
static void FormatAxisLabel(float back, char* out, size_t size) {
    if (back < 0.999f) {
        snprintf(out, size, "\xE2\x88\x92%ld ms", std::lround(back * 1000.f));
    } else {
        snprintf(out, size, "\xE2\x88\x92%g s", std::round(back * 1000.f) / 1000.f);
    }
}

// 3: the last 2 to 10 seconds (hud_graph_seconds), newest at the right edge, or their newest part zoomed in: speed
// over the limit line, shots and hits on the curve, and the movement keys underneath on the same axis (unless hidden).
// The shot the cursor is on (hoveredTick) is ringed.
static void DrawTimeline(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g, int hoveredTick) {
    float s = g.s;
    const HudPanelGeometry& p = g.p;
    // The ticks drawn: all of them unzoomed; zoomed in, the newest, the oldest of them cut at the left edge.
    int shown = p.shownTicks;
    float x0 = g.X(p.plotLeft), x1 = g.X(p.right);
    float top = g.Y(p.graphTop), bottom = g.Y(p.graphBottom);
    float lanesTop = g.Y(p.lanesTop), lanesBottom = g.Y(p.lanesBottom);
    float plotBottom = g.Y(p.plotBottom);  // through the lanes, or the graph's bottom when they're hidden
    PlotScale plot = PlotScaleOf(frame, g);
    float step = plot.step;
    auto yFor = [&](float speed) { return plot.Y(speed); };
    float interval = HudTickIntervalOrDefault(frame.tickInterval);

    // Time back: a faint vertical through the graph and lanes at each whole second, labelled on the time axis; zoomed
    // in, closer (HudGraphGridSeconds). The oldest line's label sits at the left edge when the line falls just outside
    // (2 s: the 128th tick is 1.98 s back), as the 2-second panel always had it. The menu can turn the labels off
    // (hud_time_axis); the lines stay.
    TextStyle axis = {HudSemiBoldFont(), 10.f * s, 0.4f * s, true};
    float axisBaseline = g.Y(p.axisBaseline);
    float grid = HudGraphGridSeconds(p.zoom);
    int lastLine = (int)std::floor((p.shownSteps + 1.f) * interval / grid + 0.001f);
    for (int line = 1; line <= lastLine; line++) {
        float back = line * grid;
        float x = x1 - (back / interval) * step;
        char label[16];
        FormatAxisLabel(back, label, sizeof(label));
        if (x >= x0) {
            drawList->AddRectFilled(ImVec2(x, top), ImVec2(x + 1.f * s, plotBottom), Col(kInk, 0.10f));
            float halfWidth = TextWidth(axis.font, axis.size, label, axis.tracking) * 0.5f;
            bool isAtEdge = x - halfWidth < x0;
            if (p.hasAxis) {
                DrawLabel(drawList, axis, isAtEdge ? x0 : x, axisBaseline, Col(kInk, kFaint), label,
                          isAtEdge ? Align::Left : Align::Center, s);
            }
        } else if (line == lastLine && p.hasAxis) {
            DrawLabel(drawList, axis, x0, axisBaseline, Col(kInk, kFaint), label, Align::Left, s);
        }
    }
    if (p.hasAxis) {
        DrawLabel(drawList, axis, x1, axisBaseline, Col(kInk, kFaint), "now", Align::Right, s);
    }

    if (frame.showsThreshold && frame.hasPlayer) {
        float y = yFor(frame.threshold);
        for (float x = x0; x < x1; x += 6.f * s) {
            drawList->AddRectFilled(ImVec2(x, y), ImVec2(x + 3.f * s < x1 ? x + 3.f * s : x1, y + 1.f * s),
                                    Col(kInk, 0.38f));
        }
    }

    float laneHeight = (lanesBottom - lanesTop) / (float)kHudLaneKeys;
    bool hasKeys = frame.hasPlayer && frame.hasInputData;
    for (int i = 0; p.hasLanes && i < kHudLaneKeys; i++) {
        float y = lanesTop + i * laneHeight;
        drawList->AddRectFilled(ImVec2(x0, y + laneHeight * 0.5f - 0.5f * s),
                                ImVec2(x1, y + laneHeight * 0.5f + 0.5f * s), Col(kInk, kGhost));
        const HudKey& key = kHudKeys[i];
        bool isHeld = hasKeys && (frame.buttons & key.bit) != 0;
        TextStyle style = {HudBoldFont(), (key.label[1] != '\0' ? 9.f : 10.5f) * s, 0.6f * s, !isHeld};
        float labelRight = x0 - 7.f * s;
        float baseline = y + laneHeight - 1.4f * s;
        if (isHeld) {
            float width = TextWidth(style.font, style.size, key.label, style.tracking);
            drawList->AddRectFilled(ImVec2(labelRight - width - 3.f * s, y + 0.5f * s),
                                    ImVec2(labelRight + 4.f * s, y + laneHeight - 0.5f * s), Col(kInk));
        }
        DrawLabel(drawList, style, labelRight, baseline, isHeld ? Col(kKeyText) : Col(kInk, kFaint), key.label,
                  Align::Right, s);
    }

    if (!frame.hasPlayer || frame.history.IsEmpty()) {
        return;
    }
    int newest = plot.newest;
    // Slow motion: the axis ends between the tick before and the newest one (HudTickClock), so the graph glides a
    // fraction of a step each frame. What lies past "now" is clipped: the curve ends at the blended speed, and a key or
    // shot on the newest tick slides in.
    float shift = plot.shift;
    bool isClipped = ClampToRange(frame.tickFraction, 0.f, 1.f) < 1.f;
    // Zoomed in, the oldest tick drawn is past the left edge: cut there. The newest stays whole at the right.
    bool isZoomed = p.zoom > 1.f;
    if (isClipped || isZoomed) {
        drawList->PushClipRect(ImVec2(x0, top - 30.f * s), ImVec2(isClipped ? x1 : x1 + 10.f * s, plotBottom + 1.f * s),
                               true);
    }
    // No band for the shot's gap to accuracy any more, green, amber or pink: it clogged the graph (Jeff's change list,
    // 8 Nov 2026). The shot row says the gap in words when INFO is open.

    // Ticks the game drew no frame on (measurement spec G13): a faint mark under the graph. Their keys come from the
    // decoder; their speed was never read, so the curve passes straight over them.
    for (int age = 0; age < shown; age++) {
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
    if (p.hasLanes && hasKeys) {
        for (int i = 0; i < kHudLaneKeys; i++) {
            float y = lanesTop + i * laneHeight;
            int runStart = -1;
            bool wasHeld = false;
            int missing = 0;
            for (int age = shown - 1; age >= -1; age--) {
                const HudHistorySample* sample = age >= 0 ? frame.history.At(newest - age) : nullptr;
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
                    drawList->AddRectFilled(ImVec2(from, y + 1.5f * s),
                                            ImVec2(to < x1 ? to : x1, y + laneHeight - 1.5f * s), Col(kInk, 0.82f));
                    runStart = -1;
                }
            }
        }
    } else if (p.hasLanes) {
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
    for (int age = shown - 1; age >= 0; age--) {
        samples += drawnAt(newest - age) != nullptr ? 1 : 0;
    }
    if (samples > 1) {
        drawList->PrimReserve((samples - 1) * 6, (samples - 1) * 4);
        const HudHistorySample* previous = nullptr;
        float previousX = 0.f;
        for (int age = shown - 1; age >= 0; age--) {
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
    // The menu can turn the hit marks off (hud_hit_marks): the drop is drawn like the rest of the curve then.
    bool showsHits = HudIsOn(HudToggle::HitMarks);
    // Where a hit's impact mark goes: halfway into the drop. No pink line through the panel at it any more (Jeff's
    // change list, 8 Nov 2026: the mark is enough).
    auto hitX = [&](int age) {
        float x = x1 + shift - age * step;
        return drawnAt(newest - age - 1) != nullptr ? x - step * 0.5f : x;
    };
    ImVec2 points[kHudHistoryTicks];
    int pointCount = 0;
    ImU32 runColor = 0;
    for (int age = shown - 1; age >= 0; age--) {
        const HudHistorySample* sample = drawnAt(newest - age);
        if (sample == nullptr) {
            continue;
        }
        HudLiveState state =
            sample->hasZone ? HudGroundStateFor(sample->isOnGround, sample->accuracy) : HudLiveState::NoLimit;
        ImU32 color = Col(kInk);
        if (sample->isHit && showsHits) {
            // The drop into a hit's tick: the hit cut the speed, the player didn't stop (hud_hits.h).
            color = Col(kHudHitColor);
        } else if (state != HudLiveState::Accurate) {
            color = Col(HudLiveColor(state, sample->fraction));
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

    // Hits: an impact mark on the drop itself, halfway down the cut (at the point when standing still, nothing cut).
    for (int age = shown - 1; age >= 0 && showsHits; age--) {
        const HudHistorySample* sample = drawnAt(newest - age);
        if (sample == nullptr || !sample->isHit) {
            continue;
        }
        const HudHistorySample* before = drawnAt(newest - age - 1);
        float y = before != nullptr ? (yFor(before->speed) + yFor(sample->speed)) * 0.5f : yFor(sample->speed);
        DrawHitMark(drawList, ImVec2(hitX(age), y), s);
    }

    // Over each hit, above the graph: how long its aim punch moved the player's bullets, "+26 ms" (HudHitPunchMs;
    // finding 56). "+0 ms" for a hit that threw no punch (an arm or a leg), nothing while it isn't known. Newest first;
    // a label that would run into the one after it, or into the speed bar's limit number, is left out.
    if (showsHits) {
        TextStyle label = {HudBoldFont(), 10.f * s, 0.3f * s, true};
        float baseline = top - 4.f * s;
        float limitLeft = 0.f, limitRight = 0.f;
        bool hasLimit = LimitLabelSpan(frame, g, &limitLeft, &limitRight);
        float nextLeft = x1 + 100.f * s;
        for (int age = 0; age < shown; age++) {
            const HudHistorySample* sample = drawnAt(newest - age);
            if (sample == nullptr || !sample->isHit || sample->hitPunchMs < 0) {
                continue;
            }
            char text[16];
            snprintf(text, sizeof(text), "+%d ms", sample->hitPunchMs);
            float width = TextWidth(label.font, label.size, text, label.tracking);
            float left = ClampToRange(hitX(age) - width * 0.5f, x0, x1 - width);
            float right = left + width;
            bool isOverLimit = hasLimit && right > limitLeft - 3.f * s && left < limitRight + 3.f * s;
            if (right > nextLeft - 4.f * s || isOverLimit) {
                continue;
            }
            DrawLabel(drawList, label, left, baseline, Col(kHudHitColor), text, Align::Left, s);
            nextLeft = left;
        }
    }

    // Shots: a faint guide down through the lanes, then the mark.
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < frame.shots.MarkerCount(); i++) {
            const HudShotMarker& marker = frame.shots.Marker(i);
            int age = newest - marker.tick;
            if (age < 0 || age >= shown) {
                continue;
            }
            ImVec2 center = ImVec2(x1 + shift - age * step, yFor(marker.speed));
            if (pass == 0) {
                drawList->AddRectFilled(ImVec2(center.x - 0.5f * s, center.y), ImVec2(center.x + 0.5f * s, plotBottom),
                                        Col(kInk, 0.16f));
            } else {
                DrawShotMark(drawList, marker.verdict, marker.hitsEnemy == 1, center, s);
                // The shot under the cursor: a thin ring, so it's clear which one the shot row shows and a click
                // replays.
                if (marker.tick == hoveredTick) {
                    drawList->AddCircle(center, 7.5f * s, Col(kBlack, 0.85f), 20, 2.6f * s);
                    drawList->AddCircle(center, 7.5f * s, Col(kInk), 20, 1.3f * s);
                }
            }
        }
    }
    if (isClipped || isZoomed) {
        drawList->PopClipRect();
    }
}

// The punch strip along the shot row's bottom edge, under the graph's width: the hit punch's life from the hit (left)
// to when it read 0 (right), solid while it threw a bullet out of the shot's cone, faint after, and a light tick at the
// shot. Every punch fills the strip, whatever it lasts: the ms are in the text.
static void DrawPunchStrip(ImDrawList* drawList, const Geometry& g, const HudShotSummary& shot, float alpha) {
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
    drawList->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), Col(kInk, 0.12f * alpha));
    drawList->AddRectFilled(ImVec2(x0, y0), ImVec2(clean, y1), Col(kHudHitColor, alpha));
    drawList->AddRectFilled(ImVec2(clean, y0), ImVec2(x1, y1), Col(kHudHitColor, 0.3f * alpha));
    // The shot: a tick standing out of the strip, outlined so it reads over the pink.
    float x = at(shot.punchShotTicks);
    drawList->AddRectFilled(ImVec2(x - 2.f * s, y0 - 4.f * s), ImVec2(x + 2.f * s, y1), Col(kBlack, 0.85f * alpha));
    drawList->AddRectFilled(ImVec2(x - 1.f * s, y0 - 3.f * s), ImVec2(x + 1.f * s, y1), Col(kInk, alpha));
}

// 4: the shown burst's first shot, right-aligned: the latest burst's, or the one whose shot the cursor is on.
static void DrawShotRow(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g,
                        const HudShotSummary& shot) {
    float s = g.s;
    // Folded away (INFO, hud_shot_info), as it starts: the graph is enough for most (Jeff's change list, 8 Nov 2026).
    if (!frame.hasPlayer || !g.p.hasShotInfo) {
        return;
    }
    // The menu can turn each line off (hud_shot_verdict, hud_shot_details, hud_punch) and the strip (hud_punch_strip);
    // the lines left move up (HudPanelLayoutFor).
    bool showsVerdict = HudIsOn(HudToggle::ShotVerdict);
    float verdictBaseline = g.Y(g.p.verdictBaseline);
    float lineBaseline = g.Y(g.p.shotLineBaseline);

    // Shots that can't be read live: a shot the graph got back from the history file after a seek would stay here as
    // the latest while the ones after it go unseen (in game, 5 Nov 2026: "stopped 391 ms before · 13.3 s ago").
    if (shot.hasShot && !frame.areShotsOff) {
        int newest = frame.history.IsEmpty() ? shot.tick : frame.history.NewestTick();
        // Dimmed once it has left the graph, so an old verdict doesn't read as the current one.
        float alpha = newest - shot.tick >= g.p.windowTicks ? 0.6f : 1.f;
        const HudStateLook& look = HudLookOf(shot.verdict);
        HudRgba color = look.color;
        // "tagged ...": in the hit's colour, as its mark on the graph.
        bool isTagged = HudIsTaggedStop(shot);
        char timing[48];
        HudFormatShotTiming(shot, frame.tickInterval, timing, sizeof(timing));
        bool hasTiming = timing[0] != '\0';
        // The timing answers "why did I miss, was I stopped?", so it leads the row: large, in the verdict's colour
        // (UX pass, 5 Nov 2026). Before, the live word at the top was the panel's loudest verdict and the shot's sat
        // here in small white type, so the eye met "ACCURATE" right after a missed shot. When the timing says the
        // verdict itself ("stopped 31 ms before", "94 ms too early", "no stop within 0.5 s") the word goes; in the air
        // it stays, as "too early" alone reads like a counter-strafe; recovering too, as "landed 47 ms before" alone
        // doesn't say the shot was off.
        bool isWordShown =
            !hasTiming || shot.verdict == HudShotVerdict::InAir || shot.verdict == HudShotVerdict::Recovering;
        float right = g.X(g.p.right);
        if (showsVerdict) {
            float textLeft = right;
            if (hasTiming) {
                textLeft -= DrawLabel(drawList, {HudBoldFont(), 19.f * s, 0.3f * s, true}, right, verdictBaseline,
                                      Col(isTagged ? kHudHitColor : color, alpha), timing, Align::Right, s);
            } else {
                // Why there's no timing, in plain ink as before.
                textLeft -= DrawLabel(drawList, {HudBoldFont(), 15.f * s, 0.3f * s, true}, right, verdictBaseline,
                                      Col(kInk, alpha), HudShotNote(shot), Align::Right, s);
            }
            if (isWordShown) {
                float wordRight = textLeft - 10.f * s;
                textLeft = wordRight - DrawLabel(drawList, {HudBoldFont(), 15.f * s, 1.5f * s, true}, wordRight,
                                                 verdictBaseline, Col(color, alpha), look.word, Align::Right, s);
            }
            ImVec2 iconCenter = ImVec2(textLeft - 13.f * s, verdictBaseline - 6.f * s);
            DrawIcon(drawList, look.icon, ImVec2(iconCenter.x, iconCenter.y + 1.f * s), 5.5f * s,
                     Col(kBlack, 0.8f * alpha), 2.2f * s);
            DrawIcon(drawList, look.icon, iconCenter, 5.5f * s, Col(color, alpha), 2.2f * s);
        }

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
        // A tick the game never read: the speed is the reading after the shot.
        snprintf(details, sizeof(details), "%s%d u/s  \xC2\xB7  %s  \xC2\xB7  %s", shot.isTickRead ? "" : "~",
                 HudShownUnits(shot.speed), burst, ago);
        TextStyle detailsStyle = {HudSemiBoldFont(), 12.5f * s, 0.3f * s, true};
        float detailsRight = right;
        // Rule P (hud_game_shot.h): the hit punch moved the bullet out of the gun's spread cone. Last on the line, in
        // the hit's pink, as "tagged".
        bool showsDetails = HudIsOn(HudToggle::ShotDetails);
        if (shot.isPunched && HudIsOn(HudToggle::Punch)) {
            // After the details, a separator; alone on the line, none.
            char punched[64];
            int length = snprintf(punched, sizeof(punched), "%spunched %.1f\xC2\xB0",
                                  showsDetails ? "  \xC2\xB7  " : "", shot.punchDegrees);
            // How much longer the player had to wait for the punch to stop costing the shot. Tester, 6 Nov 2026: "how
            // much time until the aimpunch no longer punches". Not "too early": the counter-strafe's timing above says
            // that, and a moving shot read "141 ms too early" over "7 ms too early" (in game, 6 Nov 2026).
            if (shot.hasPunchTimes && length > 0 && length < (int)sizeof(punched)) {
                long early = std::lround(HudPunchCleanInMs(shot));
                snprintf(punched + length, sizeof(punched) - length, "  \xC2\xB7  clean in %ld ms",
                         early < 1 ? 1 : early);
            }
            // Bold and a size up from the rest of the line: at 720p the pink in semibold 12.5 was hard to read.
            TextStyle punchStyle = {HudBoldFont(), 13.5f * s, 0.3f * s, true};
            detailsRight -= DrawLabel(drawList, punchStyle, right, lineBaseline, Col(kHudHitColor, alpha), punched,
                                      Align::Right, s);
        }
        if (shot.isPunched && HudIsOn(HudToggle::PunchStrip)) {
            DrawPunchStrip(drawList, g, shot, alpha);
        }
        // Without the punch line, the details keep the right edge.
        if (showsDetails) {
            DrawLabel(drawList, detailsStyle, detailsRight, lineBaseline, Col(kInk, kMuted * alpha), details,
                      Align::Right, s);
        }
    } else if (showsVerdict && (frame.showsThreshold || frame.areShotsOff)) {
        // Shots that can't be read (hud_fields.h) aren't "not yet". Without the verdict line, the top line says
        // "shots off".
        DrawLabel(drawList, {HudSemiBoldFont(), 13.f * s, 0.3f * s, true}, g.X(g.p.right), verdictBaseline,
                  Col(kInk, kMuted), frame.areShotsOff ? "can't read shots: CS2 update" : "no shot yet", Align::Right,
                  s);
    }
}

// A mouse, 9 x 14 units around center: the outline, the split between the buttons, and the left or right button
// filled, rounded like the body's top corner.
static void DrawMouse(ImDrawList* drawList, ImVec2 center, bool isLeft, ImU32 ink, float s) {
    float r = 4.5f * s;
    float left = center.x - r, right = center.x + r;
    float top = center.y - 7.f * s, bottom = center.y + 7.f * s;
    float buttonBottom = top + 6.f * s;
    // Clockwise, as ImGui's anti-aliased fill expects.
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
    drawList->AddRect(ImVec2(left, top), ImVec2(right, bottom), ink, r, 0, 1.2f * s);
    drawList->AddLine(ImVec2(center.x, top), ImVec2(center.x, buttonBottom), ink, 1.f * s);
    drawList->AddLine(ImVec2(left, buttonBottom), ImVec2(right, buttonBottom), ink, 1.f * s);
}

// --- 5. The keys panel ------------------------------------------------------------------------------------------

// The keys held right now, in a panel of its own (tester changelog v2, 5 Nov 2026): it moves apart from the main panel
// and stays docked under it until it's first moved. The caps look like CS2's key prompts: dark, rounded, a light rim.
// A held key fills with the panel's green and its label goes dark, as in the tester's picture.
constexpr HudRgba kCapFace = {27, 29, 33, 255};
constexpr HudRgba kCapRim = {200, 204, 210, 255};
// Between the main panel's bottom and the docked keys panel, in 1080p units.
constexpr float kKeysDockGap = 2.f;

static HudRgba Lighter(HudRgba color, float amount) {
    auto mix = [&](uint8_t channel) { return (uint8_t)(channel + (255 - channel) * amount + 0.5f); };
    return {mix(color.r), mix(color.g), mix(color.b), color.a};
}

// One cap from a to b. alpha dims the rim and the shadow when the demo has no key data for the player.
static void DrawKeyCap(ImDrawList* drawList, ImVec2 a, ImVec2 b, float r, bool isHeld, float alpha, float s) {
    float inset = 0.6f * s;
    // A shadow just below, so a cap holds over a bright wall or the sky.
    drawList->AddRectFilled(ImVec2(a.x, a.y + 1.5f * s), ImVec2(b.x, b.y + 1.5f * s), Col(kBlack, 0.5f * alpha), r);
    if (isHeld) {
        HudRgba green = kHudGreen;
        drawList->AddRect(ImVec2(a.x - 1.5f * s, a.y - 1.5f * s), ImVec2(b.x + 1.5f * s, b.y + 1.5f * s),
                          Col(green, 0.3f), r + 1.5f * s, 0, 1.5f * s);
        drawList->AddRectFilled(a, b, Col(green), r);
        // The top half a shade lighter, like light on a key.
        drawList->AddRectFilled(ImVec2(a.x + inset, a.y + inset), ImVec2(b.x - inset, (a.y + b.y) * 0.5f),
                                Col(kInk, 0.16f), r - inset, ImDrawFlags_RoundCornersTop);
        drawList->AddRect(ImVec2(a.x + 0.5f * s, a.y + 0.5f * s), ImVec2(b.x - 0.5f * s, b.y - 0.5f * s),
                          Col(Lighter(green, 0.45f)), r, 0, 1.2f * s);
        return;
    }
    drawList->AddRectFilled(a, b, Col(kCapFace, 0.86f), r);
    drawList->AddRectFilled(ImVec2(a.x + inset, a.y + inset), ImVec2(b.x - inset, (a.y + b.y) * 0.5f), Col(kInk, 0.05f),
                            r - inset, ImDrawFlags_RoundCornersTop);
    drawList->AddRect(ImVec2(a.x + 0.5f * s, a.y + 0.5f * s), ImVec2(b.x - 0.5f * s, b.y - 0.5f * s),
                      Col(kCapRim, 0.55f * alpha), r, 0, 1.2f * s);
}

// W; A S D; WALK DUCK JUMP, the mouse buttons on the right, level with A S D. origin is the panel's top left.
static void DrawKeys(ImDrawList* drawList, const HudPanelFrame& frame, const HudKeysPanelGeometry& parts, ImVec2 origin,
                     float s) {
    bool hasKeys = frame.hasPlayer && frame.hasInputData;
    float alpha = hasKeys ? 1.f : 0.4f;
    // Letters and the action words, centred on the cap: the baseline's offset from the middle, worked out once.
    TextStyle letter = {HudBoldFont(), 14.f * s, 0.8f * s, false};
    TextStyle word = {HudBoldFont(), 11.f * s, 0.9f * s, false};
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

// --- Controls ---------------------------------------------------------------------------------------------------

// A circular arrow around center, open at the top with the head at one end: anticlockwise for back (replay), clockwise
// for forward.
static void DrawCircularArrow(ImDrawList* drawList, ImVec2 center, float r, bool isClockwise, ImU32 color, float s) {
    float gapStart = -kPi * 0.5f + 0.6f;            // just right of the top
    float gapEnd = -kPi * 0.5f - 0.6f + 2.f * kPi;  // just left of it, the long way round
    drawList->PathArcTo(center, r, gapStart, gapEnd, 20);
    drawList->PathStroke(color, 0, 1.5f * s);
    // Anticlockwise ends at gapStart heading left; clockwise ends at gapEnd heading right.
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
    drawList->AddRectFilled(a, b, isPressed ? Col(kInk) : isHovered ? Col(kInk, 0.16f) : Col(kBlack, 0.45f));
    if (!isPressed) {
        drawList->AddRect(ImVec2(a.x + 0.5f * s, a.y + 0.5f * s), ImVec2(b.x - 0.5f * s, b.y - 0.5f * s),
                          Col(kInk, isHovered ? 0.7f : 0.28f), 0.f, 0, 1.f * s);
    }
}

// ◁ 4/17 ▷: step to the previous or next bad shot (hud_shot_index.h). Dim until the history file is indexed and lined
// up with the demo, and a button with no shot that way; not drawn without a history file (the layout leaves them out).
static void DrawBadShotControls(ImDrawList* drawList, const HudPanelFrame& frame, const HudButtonsPanelStyle& style,
                                const ButtonsGeometry& g, HudControl hovered) {
    if (g.p.previousBadShot.IsEmpty()) {
        return;
    }
    float s = g.s;
    const HudButtonsPanelGeometry& p = g.p;
    bool isReady = frame.badShotState == HudBadShotState::Ready;
    for (int i = 0; i < 2; i++) {
        bool isPrevious = i == 0;
        HudControl control = isPrevious ? HudControl::PreviousBadShot : HudControl::NextBadShot;
        const HudRect& r = isPrevious ? p.previousBadShot : p.nextBadShot;
        bool isEnabled = isReady && (isPrevious ? frame.hasPreviousBadShot : frame.hasNextBadShot);
        ImVec2 a = ImVec2(g.X(r.x0), g.Y(r.y0)), b = ImVec2(g.X(r.x1), g.Y(r.y1));
        bool isHovered = isEnabled && hovered == control;
        bool isPressed = isHovered && style.activeControl == control;
        DrawControlBox(drawList, a, b, isHovered, isPressed, s);
        ImU32 ink = isPressed ? Col(kKeyText) : Col(kInk, !isEnabled ? kGhost * 2.f : isHovered ? 1.f : kMuted);
        // A triangle pointing the way it steps, outlined like the replay arrows.
        ImVec2 c = ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        float w = 3.6f * s, h = 4.6f * s;
        ImVec2 tip = ImVec2(isPrevious ? c.x - w : c.x + w, c.y);
        ImVec2 top = ImVec2(isPrevious ? c.x + w : c.x - w, c.y - h);
        ImVec2 bottom = ImVec2(isPrevious ? c.x + w : c.x - w, c.y + h);
        drawList->AddTriangle(tip, top, bottom, ink, 1.5f * s);
    }
    // The counter: which bad shot this is, of how many the followed player fired in the whole demo; or which kill, of
    // how many in the match, after a small KILL like the KEYS label.
    char counter[24];
    if (isReady) {
        snprintf(counter, sizeof(counter), "%d/%d", frame.badShotPosition, frame.badShotCount);
    } else {
        snprintf(counter, sizeof(counter), "\xE2\x80\x93/\xE2\x80\x93");
    }
    TextStyle text = {HudSemiBoldFont(), 12.5f * s, 0.3f * s, true};
    float middleY = g.Y((p.badShotCounter.y0 + p.badShotCounter.y1) * 0.5f);
    ImU32 ink = Col(kInk, isReady ? kMuted : kFaint);
    float centerX = g.X((p.badShotCounter.x0 + p.badShotCounter.x1) * 0.5f);
    if (frame.isKillSteps) {
        TextStyle label = {HudBoldFont(), 9.f * s, 0.6f * s, true};
        float labelWidth = TextWidth(label.font, label.size, "KILL", label.tracking);
        float counterWidth = TextWidth(text.font, text.size, counter, text.tracking);
        float left = centerX - (labelWidth + 4.f * s + counterWidth) * 0.5f;
        DrawLabel(drawList, label, left, CapCenteredBaseline(label, middleY), ink, "KILL", Align::Left, s);
        DrawLabel(drawList, text, left + labelWidth + 4.f * s, CapCenteredBaseline(text, middleY), ink, counter,
                  Align::Left, s);
        return;
    }
    DrawLabel(drawList, text, centerX, CapCenteredBaseline(text, middleY), ink, counter, Align::Center, s);
}

// ≡ at the top right: three bars, like the box it opens.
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
        drawList->AddRectFilled(ImVec2(middleX - 5.f * s, y - 0.75f * s), ImVec2(middleX + 5.f * s, y + 0.75f * s),
                                ink);
    }
}

// The open menu, over the panel under its ≡: what the steps go through, then the parts that can be turned off, a
// check before each one that's on. Rows light up under the cursor, like the controls.
static void DrawMenu(ImDrawList* drawList, const HudPanelFrame& frame, const Geometry& g, HudControl hovered) {
    const HudPanelGeometry& p = g.p;
    if (p.menu.IsEmpty()) {
        return;
    }
    float s = g.s;
    auto corner = [&](float x, float y) { return ImVec2(g.X(x), g.Y(y)); };
    ImVec2 a = corner(p.menu.x0, p.menu.y0), b = corner(p.menu.x1, p.menu.y1);
    drawList->AddRectFilled(a, b, Col(kBlack, 0.92f));
    drawList->AddRect(ImVec2(a.x + 0.5f * s, a.y + 0.5f * s), ImVec2(b.x - 0.5f * s, b.y - 0.5f * s), Col(kInk, 0.28f),
                      0.f, 0, 1.f * s);

    bool isKills = HudGetStepMode() == HudStepMode::Kills;
    TextStyle text = {HudSemiBoldFont(), 12.f * s, 0.3f * s, true};
    TextStyle caps = {HudBoldFont(), 9.5f * s, 0.8f * s, true};
    for (int i = 0; i < kHudMenuRows; i++) {
        const HudRect& row = p.menuRows[i];
        float middleY = g.Y((row.y0 + row.y1) * 0.5f);
        float left = g.X(row.x0) + 8.f * s;
        if (i == 0) {
            // STEP THROUGH, then the two choices: the one in use in full ink and underlined, the other muted.
            DrawLabel(drawList, caps, left, CapCenteredBaseline(caps, middleY), Col(kInk, kMuted), "STEP THROUGH",
                      Align::Left, s);
            for (int choice = 0; choice < 2; choice++) {
                bool isKillsChoice = choice == 0;
                const HudRect& r = isKillsChoice ? p.menuStepKills : p.menuStepBadShots;
                HudControl control = isKillsChoice ? HudControl::MenuStepKills : HudControl::MenuStepBadShots;
                bool isChosen = isKillsChoice == isKills;
                bool isHovered = hovered == control;
                if (isHovered) {
                    drawList->AddRectFilled(corner(r.x0, r.y0), corner(r.x1, r.y1), Col(kInk, 0.16f));
                }
                const char* word = isKillsChoice ? "KILLS" : "BAD SHOTS";
                float centerX = g.X((r.x0 + r.x1) * 0.5f);
                ImU32 ink = Col(kInk, isChosen || isHovered ? 1.f : kFaint);
                DrawLabel(drawList, caps, centerX, CapCenteredBaseline(caps, middleY), ink, word, Align::Center, s);
                if (isChosen) {
                    float width = TextWidth(caps.font, caps.size, word, caps.tracking);
                    float y = g.Y(r.y1) - 3.f * s;
                    drawList->AddRectFilled(ImVec2(centerX - width * 0.5f, y),
                                            ImVec2(centerX + width * 0.5f, y + 1.5f * s), ink);
                }
            }
            continue;
        }
        HudControl control = kHudMenu[i];
        HudToggle toggle = HudToggle::KeysPanel;
        bool isOn = HudToggleOf(control, &toggle) && HudIsOn(toggle);
        // Only this player's kills means something only while the steps are kills, and the shot row's parts only while
        // the row is out (INFO).
        bool isUsable = control != HudToggleControl(HudToggle::KillsOfPlayer) || isKills;
        bool isShotRowPart = toggle == HudToggle::ShotVerdict || toggle == HudToggle::ShotDetails ||
                             toggle == HudToggle::Punch || toggle == HudToggle::PunchStrip;
        if (isShotRowPart && !HudIsOn(HudToggle::ShotInfo)) {
            isUsable = false;
        }
        // The kill sheet's row is an action: no check, how the last press went at the right.
        bool isAction = control == HudControl::MenuKillSheet;
        const char* label = isAction ? "Write kill sheet" : kHudToggles[(int)toggle].label;
        const char* status = nullptr;
        if (isAction) {
            isUsable = frame.killSheet != HudKillSheetState::Unavailable;
            status = frame.killSheet == HudKillSheetState::Writing            ? "WRITING"
                     : frame.killSheet == HudKillSheetState::Written          ? "WRITTEN"
                     : frame.killSheet == HudKillSheetState::WrittenToAppData ? "IN APPDATA"
                     : frame.killSheet == HudKillSheetState::AlreadyThere     ? "ALREADY THERE"
                     : frame.killSheet == HudKillSheetState::Failed           ? "FAILED"
                                                                              : nullptr;
        }
        // A toggle that's grey still switches; the sheet's row does nothing until it can write.
        bool isHovered = hovered == control && (isUsable || !isAction);
        if (isHovered) {
            drawList->AddRectFilled(corner(row.x0 + 2.f, row.y0), corner(row.x1 - 2.f, row.y1), Col(kInk, 0.16f));
        }
        // A thin rule between what the steps do and the parts.
        if (i == kHudMenuFirstPart) {
            drawList->AddRectFilled(ImVec2(left, g.Y(row.y0)), ImVec2(g.X(row.x1) - 8.f * s, g.Y(row.y0) + 1.f * s),
                                    Col(kInk, kGhost));
        }
        float alpha = !isUsable ? kFaint : isHovered ? 1.f : (isOn || isAction ? 1.f : kMuted);
        // In ink: green on this panel is for shots.
        if (isOn) {
            ImVec2 center = ImVec2(left + 4.f * s, middleY);
            DrawIcon(drawList, HudIcon::Check, ImVec2(center.x, center.y + 1.f * s), 4.f * s, Col(kBlack, 0.8f),
                     2.f * s);
            DrawIcon(drawList, HudIcon::Check, center, 4.f * s, Col(kInk, alpha), 2.f * s);
        }
        DrawLabel(drawList, text, left + 14.f * s, CapCenteredBaseline(text, middleY), Col(kInk, alpha), label,
                  Align::Left, s);
        if (status != nullptr) {
            DrawLabel(drawList, caps, g.X(row.x1) - 8.f * s, CapCenteredBaseline(caps, middleY), Col(kInk, kMuted),
                      status, Align::Right, s);
        }
    }
}

// The kill line above the buttons while a kill is landed on: round and clock, the killer, an arrow, the victim, the
// weapon and what sets the kill apart; at the right, whose eyes to watch it through.
static void DrawKillLine(ImDrawList* drawList, const HudPanelFrame& frame, const HudButtonsPanelStyle& style,
                         const ButtonsGeometry& g, HudControl hovered) {
    const HudButtonsPanelGeometry& p = g.p;
    if (p.killLine.IsEmpty()) {
        return;
    }
    float s = g.s;
    float middleY = g.Y((p.killLine.y0 + p.killLine.y1) * 0.5f);
    for (int i = 0; i < 2; i++) {
        bool isVictim = i == 1;
        HudControl control = isVictim ? HudControl::VictimView : HudControl::KillerView;
        const HudRect& r = isVictim ? p.victimView : p.killerView;
        ImVec2 a = ImVec2(g.X(r.x0), g.Y(r.y0)), b = ImVec2(g.X(r.x1), g.Y(r.y1));
        bool isCurrent = isVictim == frame.isVictimView;
        bool isHovered = hovered == control;
        DrawControlBox(drawList, a, b, isHovered, isCurrent || (isHovered && style.activeControl == control), s);
        TextStyle caps = {HudBoldFont(), 9.f * s, 0.7f * s, false};
        ImU32 ink = isCurrent ? Col(kKeyText) : Col(kInk, isHovered ? 1.f : kMuted);
        DrawLabel(drawList, caps, (a.x + b.x) * 0.5f, CapCenteredBaseline(caps, (a.y + b.y) * 0.5f), ink,
                  isVictim ? "VICTIM" : "KILLER", Align::Center, s);
    }

    // Shrunk to fit left of the views, as the top line (HudFitHeader without a part to drop).
    TextStyle text = {HudSemiBoldFont(), 12.5f * s, 0.3f * s, true};
    TextStyle names = {HudBoldFont(), 13.f * s, 0.3f * s, true};
    // Single spaces round the dots (the top line has two): the line is long for the room.
    const char* separator = " \xC2\xB7 ";
    float arrow = 18.f * s;
    float leftWidth = TextWidth(text.font, text.size, frame.killLineLeft, text.tracking);
    float sepWidth = TextWidth(text.font, text.size, separator, text.tracking);
    float killerWidth = TextWidth(names.font, names.size, frame.killKiller, names.tracking);
    float victimWidth = TextWidth(names.font, names.size, frame.killVictim, names.tracking);
    float rightWidth = TextWidth(text.font, text.size, frame.killLineRight, text.tracking);
    float full =
        leftWidth + sepWidth + killerWidth + arrow + victimWidth + (rightWidth > 0.f ? sepWidth + rightWidth : 0.f);
    float x = g.X(p.killLine.x0 + 6.f);
    float room = g.X(p.killerView.x0 - 8.f) - x;
    float fit = HudFitHeader(full, 0.f, room, 0.6f).scale;
    text.size *= fit;
    text.tracking *= fit;
    names.size *= fit;
    names.tracking *= fit;
    arrow *= fit;
    ImU32 muted = Col(kInk, kMuted);
    x += DrawLabel(drawList, text, x, CapCenteredBaseline(text, middleY), muted, frame.killLineLeft, Align::Left, s);
    x += DrawLabel(drawList, text, x, CapCenteredBaseline(text, middleY), muted, separator, Align::Left, s);
    x +=
        DrawLabel(drawList, names, x, CapCenteredBaseline(names, middleY), Col(kInk), frame.killKiller, Align::Left, s);
    // The arrow from killer to victim, a filled triangle like the step buttons' outline.
    float cx = x + arrow * 0.5f;
    float h = 3.5f * s * fit;
    drawList->AddTriangleFilled(ImVec2(cx + h * 0.85f, middleY), ImVec2(cx - h * 0.85f, middleY - h),
                                ImVec2(cx - h * 0.85f, middleY + h), Col(kInk, kMuted));
    x += arrow;
    x +=
        DrawLabel(drawList, names, x, CapCenteredBaseline(names, middleY), Col(kInk), frame.killVictim, Align::Left, s);
    if (rightWidth > 0.f) {
        x += DrawLabel(drawList, text, x, CapCenteredBaseline(text, middleY), muted, separator, Align::Left, s);
        DrawLabel(drawList, text, x, CapCenteredBaseline(text, middleY), muted, frame.killLineRight, Align::Left, s);
    }
}

// Replay and skip, a pair a row: 2 s beside the steps, 5 and 10 s stacked above (Jeff's change list, 8 Nov 2026). The
// arrow on the side the button jumps to, "2 s" written like the time axis, both centered. The menu can turn them off
// (hud_replay_buttons): the layout leaves them out then.
static void DrawReplayButtons(ImDrawList* drawList, const HudButtonsPanelStyle& style, const ButtonsGeometry& g,
                              HudControl hovered) {
    float s = g.s;
    const HudButtonsPanelGeometry& p = g.p;
    auto corner = [&](float x, float y) { return ImVec2(g.X(x), g.Y(y)); };
    TextStyle text = {HudSemiBoldFont(), 12.5f * s, 0.3f * s, false};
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

// Only while the cursor is out (HudPanelStyle::isMouseUsable): the KEYS toggle, the left edge's grip and the menu's ≡.
// Drawn last, over the rest; the open menu after the other panels (DrawHudPanelMenu).
static void DrawControls(ImDrawList* drawList, const HudPanelStyle& style, const Geometry& g, HudControl hovered) {
    float s = g.s;
    const HudPanelGeometry& p = g.p;
    auto corner = [&](float x, float y) { return ImVec2(g.X(x), g.Y(y)); };

    // KEYS and INFO, each with a chevron: down while the lanes or the shot row show, right once they're folded away.
    for (int i = 0; i < 2; i++) {
        bool isKeys = i == 0;
        const HudRect& r = isKeys ? p.lanesToggle : p.infoToggle;
        HudControl control = isKeys ? HudControl::LanesToggle : HudControl::InfoToggle;
        bool isOpen = isKeys ? p.hasLanes : p.hasShotInfo;
        ImVec2 a = corner(r.x0, r.y0), b = corner(r.x1, r.y1);
        bool isHovered = hovered == control;
        if (isHovered) {
            drawList->AddRectFilled(a, b, Col(kInk, 0.16f));
        }
        ImU32 ink = Col(kInk, isHovered ? 1.f : kMuted);
        float chevronX = b.x - 5.f * s;
        float middleY = (a.y + b.y) * 0.5f;
        if (isOpen) {
            ImVec2 points[3] = {ImVec2(chevronX - 3.f * s, middleY - 1.5f * s), ImVec2(chevronX, middleY + 1.5f * s),
                                ImVec2(chevronX + 3.f * s, middleY - 1.5f * s)};
            drawList->AddPolyline(points, 3, ink, 0, 1.5f * s);
        } else {
            ImVec2 points[3] = {ImVec2(chevronX - 1.5f * s, middleY - 3.f * s), ImVec2(chevronX + 1.5f * s, middleY),
                                ImVec2(chevronX - 1.5f * s, middleY + 3.f * s)};
            drawList->AddPolyline(points, 3, ink, 0, 1.5f * s);
        }
        TextStyle label = {HudBoldFont(), 9.f * s, 0.6f * s, true};
        DrawLabel(drawList, label, chevronX - 6.f * s, CapCenteredBaseline(label, middleY), ink,
                  isKeys ? "KEYS" : "INFO", Align::Right, s);
    }

    // The grip: one short bar on the left edge (two would read as a pause sign). Hovered or dragged, the edge lights
    // up along the graph and the panel says how many seconds the graph shows.
    {
        const HudRect& r = p.resizeHandle;
        bool isActive = style.activeControl == HudControl::GraphResize;
        bool isHovered = hovered == HudControl::GraphResize || isActive;
        float top = g.Y(r.y0), bottom = g.Y(r.y1);
        float middleX = g.X((r.x0 + r.x1) * 0.5f);
        float middleY = (top + bottom) * 0.5f;
        if (isHovered) {
            float edge = g.X(r.x0);
            drawList->AddRectFilled(ImVec2(edge, top), ImVec2(edge + 1.f * s, bottom),
                                    Col(kInk, isActive ? 0.9f : 0.5f));
        }
        drawList->AddRectFilled(ImVec2(middleX - 1.25f * s, middleY - 12.f * s),
                                ImVec2(middleX + 1.25f * s, middleY + 12.f * s), Col(kInk, isHovered ? 1.f : kMuted),
                                1.25f * s);
        if (isHovered) {
            char label[24];
            snprintf(label, sizeof(label), "%.1f s shown", p.windowSeconds);
            TextStyle chip = {HudBoldFont(), 11.f * s, 0.4f * s, false};
            float width = TextWidth(chip.font, chip.size, label, chip.tracking);
            float x = g.X(p.plotLeft);
            float chipMiddle = g.Y(p.graphTop - 9.f);
            // On a dark chip: in a 2-second panel it can sit over the speed bar's limit number.
            drawList->AddRectFilled(ImVec2(x - 4.f * s, chipMiddle - 6.5f * s),
                                    ImVec2(x + width + 4.f * s, chipMiddle + 6.5f * s), Col(kBlack, 0.85f), 2.f * s);
            DrawLabel(drawList, chip, x, CapCenteredBaseline(chip, chipMiddle), Col(kInk), label, Align::Left, s);
        }
    }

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

// 1080p is the reference size, times the factor the user set.
static float ScaleFor(float userScale, ImVec2 displaySize) { return displaySize.y / 1080.f * userScale; }

// The fade: csdm_overlay_background_opacity can darken it, never lighten it below kFadeAlpha behind the content. It
// comes in over the first 36 units, the original panel's tenth, however far the graph is stretched.
static void DrawFade(ImDrawList* drawList, float backgroundOpacity, ImVec2 a, ImVec2 b, float s) {
    float fade = ClampToRange(backgroundOpacity * 0.9f, kFadeAlpha, 0.94f);
    float fadeEnd = a.x + 36.f * s;
    HorizontalGradient(drawList, a, ImVec2(fadeEnd, b.y), Col(kBlack, 0.f), Col(kBlack, fade));
    HorizontalGradient(drawList, ImVec2(fadeEnd, a.y), b, Col(kBlack, fade), Col(kBlack, fade + kFadeRightExtra));
}

// While hovered or dragged: an outline, so it's clear the panel can be moved.
static void DrawHighlight(ImDrawList* drawList, bool isHighlighted, ImVec2 a, ImVec2 b, float s) {
    if (isHighlighted) {
        drawList->AddRect(a, b, Col(kInk, 0.35f), 0.f, 0, 1.f * s);
    }
}

static HudRect RectOf(const HudPanelLayout& panel) {
    return {panel.position.x, panel.position.y, panel.position.x + panel.size.x, panel.position.y + panel.size.y};
}

// The graph's zoom drawn, on its way to the wheel's (HudEaseGraphZoom). Render thread.
static float shownZoom = 1.f;
// The open menu's top on the display, kept while it stays open (HudPanelOptions::menuTop). Render thread.
static bool wasMenuOpen = false;
static float menuScreenTop = 0.f;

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

    float s = ScaleFor(style.scale, displaySize);
    HudPanelOptions options;
    options.graphSeconds = HudGraphSeconds();
    options.tickInterval = frame.tickInterval;
    options.showsLanes = HudIsOn(HudToggle::KeyLanes);
    options.isMenuOpen = style.isMouseUsable && style.isMenuOpen;
    shownZoom = HudEaseGraphZoom(shownZoom, style.graphZoom, ImGui::GetIO().DeltaTime);
    options.zoom = shownZoom;
    // What a CS2 update left unreadable keeps the top line, the weapon turned off or not. It doesn't change while the
    // game runs, so the panel doesn't jump.
    options.showsHeader = HudIsOn(HudToggle::WeaponLine) || (frame.hasPlayer && frame.fieldsOff[0] != '\0');
    options.showsSpeed = HudIsOn(HudToggle::SpeedReadout);
    options.showsDistance = HudIsOn(HudToggle::LimitDistance);
    options.showsTagged = HudIsOn(HudToggle::Tagged);
    options.showsAxis = HudIsOn(HudToggle::TimeAxis);
    options.showsShotInfo = HudIsOn(HudToggle::ShotInfo);
    options.showsVerdict = HudIsOn(HudToggle::ShotVerdict);
    options.showsShotLine = HudIsOn(HudToggle::ShotDetails) || HudIsOn(HudToggle::Punch);
    options.showsPunchStrip = HudIsOn(HudToggle::PunchStrip);
    HudPanelGeometry parts = HudPanelLayoutFor(options);
    // A graph stretched wider than the screen (a smaller window, a bigger scale) shows what fits.
    if (parts.width * s > displaySize.x) {
        options.graphSeconds = HudGraphSecondsForWidth(displaySize.x / s, frame.tickInterval);
        parts = HudPanelLayoutFor(options);
    }
    ImVec2 panelSize = ImVec2(parts.width * s, parts.height * s);
    HudRect placed =
        HudPlacedRect(style.fractionX, style.fractionY, panelSize.x, panelSize.y, displaySize.x, displaySize.y);
    ImVec2 panelPosition = ImVec2(placed.x0, placed.y0);
    // The open menu is taller than a short panel: it stays on the display, now that the panel's place is known. Once
    // open, it stays where it opened, while its rows change the panel's height round it.
    if (options.isMenuOpen) {
        options.menuTopLimit = -panelPosition.y / s;
        options.menuBottomLimit = (displaySize.y - panelPosition.y) / s;
        options.hasMenuTop = wasMenuOpen;
        options.menuTop = (menuScreenTop - panelPosition.y) / s;
        parts = HudPanelLayoutFor(options);
        menuScreenTop = panelPosition.y + parts.menu.y0 * s;
    }
    wasMenuOpen = options.isMenuOpen;
    ImVec2 panelEnd = ImVec2(panelPosition.x + panelSize.x, panelPosition.y + panelSize.y);
    Geometry g = {panelPosition, s, parts};

    HudControl hovered = HudControl::None;
    if (style.isMouseUsable && style.hasCursor) {
        hovered = HudControlAt(parts, (style.cursorX - panelPosition.x) / s, (style.cursorY - panelPosition.y) / s);
    }

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    DrawFade(drawList, style.backgroundOpacity, panelPosition, panelEnd, s);
    DrawHighlight(drawList, style.isHighlighted, panelPosition, panelEnd, s);

    // The shots on the graph, for a click on one (hud_overlay.cpp). The one under the cursor, or pressed: the shot
    // row and the band show its burst instead of the latest, so two shots can be compared by pointing at them.
    layout.markerCount = CollectMarkers(frame, g, layout.markers);
    int hoveredTick = -1;
    if (style.activeControl == HudControl::ShotMarker) {
        hoveredTick = style.activeMarkerTick;
    } else if (style.isMouseUsable && style.hasCursor && hovered == HudControl::None &&
               style.activeControl == HudControl::None) {
        int i = HudMarkerAt(layout.markers, layout.markerCount, (style.cursorX - panelPosition.x) / s,
                            (style.cursorY - panelPosition.y) / s);
        hoveredTick = i >= 0 ? layout.markers[i].tick : -1;
    }
    const HudShotSummary* hoveredBurst = hoveredTick >= 0 ? frame.shots.BurstAt(hoveredTick) : nullptr;
    // Paused where a jump landed: the row stays on the shot jumped to, its first mark ringed, even when the player
    // fired again before the pause.
    if (hoveredBurst == nullptr) {
        hoveredBurst = HudLandedBurst(frame.shots, frame.landedShotTick);
        hoveredTick = hoveredBurst != nullptr ? hoveredBurst->tick : -1;
    }
    const HudShotSummary& shownBurst = hoveredBurst != nullptr ? *hoveredBurst : frame.shots.Summary();

    DrawReadout(drawList, frame, g, style.isMouseUsable);
    DrawBar(drawList, frame, g);
    DrawTimeline(drawList, frame, g, hoveredTick);
    DrawShotRow(drawList, frame, g, shownBurst);
    if (style.isMouseUsable) {
        DrawControls(drawList, style, g, hovered);
    }

    layout.position = panelPosition;
    layout.size = panelSize;
    layout.scale = s;
    layout.tickInterval = frame.tickInterval;
    layout.geometry = parts;

    RecordCost(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
    return layout;
}

void DrawHudPanelMenu(const HudPanelStyle& style, const HudPanelLayout& panel) {
    if (!style.isMouseUsable || panel.size.x <= 0.f || panel.geometry.menu.IsEmpty()) {
        return;
    }
    Geometry g = {panel.position, panel.scale, panel.geometry};
    float s = panel.scale;
    HudControl hovered =
        HudControlAt(panel.geometry, (style.cursorX - panel.position.x) / s, (style.cursorY - panel.position.y) / s);
    DrawMenu(ImGui::GetForegroundDrawList(), drawnFrame, g, hovered);
}

// Between the buttons panel's row and the main panel's top, docked, in 1080p units.
constexpr float kButtonsDockGap = 2.f;

HudButtonsPanelLayout DrawHudButtonsPanel(const HudButtonsPanelStyle& style, const HudPanelLayout& mainPanel,
                                          ImVec2 displaySize) {
    HudButtonsPanelLayout layout = {};
    if (!style.isMouseUsable || displaySize.x <= 0.f || displaySize.y <= 0.f) {
        return layout;
    }

    auto start = std::chrono::steady_clock::now();
    // The frame DrawHudPanel copied for this display frame.
    const HudPanelFrame& frame = drawnFrame;
    float s = ScaleFor(style.scale, displaySize);
    HudButtonsPanelOptions options;
    options.showsReplayButtons = HudIsOn(HudToggle::ReplayButtons);
    options.showsSteps = frame.badShotState != HudBadShotState::NoFile && frame.hasPlayer;
    options.isKillSteps = frame.isKillSteps;
    options.hasKillLine = frame.hasKillLine;
    HudButtonsPanelGeometry parts = HudButtonsPanelLayoutFor(options);
    if (parts.width <= 0.f) {
        return layout;
    }

    float width = parts.width * s;
    float rowHeight = parts.rowHeight * s;
    float aboveHeight = parts.AboveHeight() * s;
    // Docked: on top of the main panel, right edges lined up. Placed: its row's right middle point at the fractions.
    // The row is what's placed; the replay rows stacked above it and the kill line grow the panel upward. At the
    // screen's top, room for them is kept, for the kill line while the steps are kills, so the row doesn't step down
    // when it comes.
    float lineRoom = (parts.replayRowsHeight + (frame.isKillSteps ? kHudKillLineHeight : 0.f)) * s;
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
    ButtonsGeometry g = {row, s, parts};

    HudControl hovered = HudControl::None;
    if (style.hasCursor) {
        hovered = HudButtonsPanelControlAt(parts, (style.cursorX - row.x) / s, (style.cursorY - row.y) / s);
    }

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    // The main panel's fade, so docked it reads as the panel's top.
    DrawFade(drawList, style.backgroundOpacity, position, end, s);
    DrawHighlight(drawList, style.isHighlighted, position, end, s);
    DrawReplayButtons(drawList, style, g, hovered);
    DrawBadShotControls(drawList, frame, style, g, hovered);
    DrawKillLine(drawList, frame, style, g, hovered);

    layout.position = position;
    layout.size = ImVec2(width, rowHeight + aboveHeight);
    layout.scale = s;
    layout.rowTop = aboveHeight;
    layout.geometry = parts;
    layout.dockedRight = docked.x1;
    layout.dockedTop = docked.y0;
    // Counted with the main panel's frame in the cost line.
    costTotalMicroseconds +=
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    return layout;
}

HudKeysPanelLayout DrawHudKeysPanel(const HudKeysPanelStyle& style, const HudPanelLayout& mainPanel,
                                    ImVec2 displaySize) {
    HudKeysPanelLayout layout = {};
    if (!HudIsOn(HudToggle::KeysPanel) || displaySize.x <= 0.f || displaySize.y <= 0.f) {
        return layout;
    }

    auto start = std::chrono::steady_clock::now();
    // The frame DrawHudPanel copied for this display frame: both panels show the same tick.
    const HudPanelFrame& frame = drawnFrame;
    float s = ScaleFor(style.scale, displaySize);
    HudKeysPanelGeometry parts = HudKeysPanelLayoutFor();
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
    // No backdrop of its own: the caps carry their face and shadow.
    DrawHighlight(drawList, style.isHighlighted, position, ImVec2(position.x + size.x, position.y + size.y), s);
    DrawKeys(drawList, frame, parts, position, s);

    layout.position = position;
    layout.size = size;
    // Counted with the main panel's frame in the cost line.
    costTotalMicroseconds +=
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    return layout;
}
