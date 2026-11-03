#include "hud_panel.h"

#include <chrono>
#include <cstdio>
#include <mutex>

#include "hud_weapon.h"
#include "log.h"
#include "maths.h"
#include "ui/overlay_palette.h"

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

// The panel is read at a glance during playback, so it stays nearly opaque whatever csdm_overlay_background_opacity
// says (CSDM's default 0.63 let bright walls wash out the text in the first in-game test).
constexpr float kMinBackgroundOpacity = 0.85f;

// Reported to the log every this often while the panel is drawn (target: under 0.3 ms per frame).
constexpr double kCostReportSeconds = 30.0;

static std::mutex frameMutex;
static HudPanelFrame publishedFrame;
// Only touched by the render thread.
static HudPanelFrame drawnFrame;

static double costTotalMicroseconds = 0.0;
static double costMaxMicroseconds = 0.0;
static int costFrames = 0;
static std::chrono::steady_clock::time_point costWindowStart = std::chrono::steady_clock::now();

void HudPublishPanelFrame(const HudPanelFrame& frame) {
    std::lock_guard<std::mutex> lock(frameMutex);
    publishedFrame = frame;
}

static ImU32 ToU32(HudRgba color, float alpha = 1.f) {
    return IM_COL32(color.r, color.g, color.b, (int)(color.a * alpha));
}

static ImVec2 TextSize(float fontSize, const char* text) {
    return ImGui::GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.f, text);
}

// With a 1 px dark shadow so text stays readable over bright map textures seen through the panel.
static void DrawLabel(ImDrawList* drawList, float fontSize, ImVec2 position, ImU32 color, const char* text) {
    float offset = fontSize / 18.f > 1.f ? fontSize / 18.f : 1.f;
    drawList->AddText(ImGui::GetFont(), fontSize, ImVec2(position.x + offset, position.y + offset),
                      IM_COL32(0, 0, 0, 200), text);
    drawList->AddText(ImGui::GetFont(), fontSize, position, color, text);
}

// Big speed on the left; weapon, threshold and scope tag on the right.
static void DrawReadout(ImDrawList* drawList, const HudPanelFrame& frame, ImVec2 position, ImVec2 size, float scale) {
    float baseFont = ImGui::GetFontSize() * scale;
    HudRgba speedColor = frame.showsThreshold ? HudZoneColor(HudBarFraction(frame.speed, frame.maxSpeed))
                                              : HudRgba{255, 255, 255, 255};

    char speedText[16];
    if (frame.hasPlayer) {
        snprintf(speedText, sizeof(speedText), "%d", (int)(frame.speed + 0.5f));
    } else {
        snprintf(speedText, sizeof(speedText), "-");
    }
    float bigFont = baseFont * 2.4f;
    ImVec2 speedSize = TextSize(bigFont, speedText);
    float speedTop = position.y + (size.y - speedSize.y) * 0.5f;
    DrawLabel(drawList, bigFont, ImVec2(position.x, speedTop), ToU32(speedColor), speedText);
    ImVec2 unitSize = TextSize(baseFont, " u/s");
    DrawLabel(drawList, baseFont, ImVec2(position.x + speedSize.x, speedTop + speedSize.y - unitSize.y - 2.f * scale),
             overlayMutedTextColor.ToU32(), " u/s");

    float right = position.x + size.x;
    const char* weapon = frame.hasPlayer ? frame.weaponName : "No player";
    ImVec2 weaponSize = TextSize(baseFont, weapon);
    float lineTop = position.y + 2.f * scale;
    DrawLabel(drawList, baseFont, ImVec2(right - weaponSize.x, lineTop), overlayTextColor.ToU32(), weapon);

    char thresholdText[32];
    if (frame.hasPlayer && frame.showsThreshold) {
        snprintf(thresholdText, sizeof(thresholdText), "accurate <= %d", (int)(frame.threshold + 0.5f));
    } else {
        thresholdText[0] = '\0';
    }
    float smallFont = baseFont * 0.85f;
    ImVec2 thresholdSize = TextSize(smallFont, thresholdText);
    float secondLineTop = lineTop + weaponSize.y + 3.f * scale;
    float thresholdLeft = right - thresholdSize.x;

    if (frame.hasPlayer && frame.isScoped) {
        const char* tag = "SCOPED";
        ImVec2 tagSize = TextSize(smallFont, tag);
        float tagPadding = 4.f * scale;
        ImVec2 tagEnd = ImVec2(thresholdLeft - 6.f * scale, secondLineTop + tagSize.y);
        ImVec2 tagStart = ImVec2(tagEnd.x - tagSize.x - tagPadding * 2.f, secondLineTop);
        drawList->AddRectFilled(tagStart, tagEnd, IM_COL32(255, 193, 7, 60), 3.f * scale);
        drawList->AddRect(tagStart, tagEnd, IM_COL32(255, 193, 7, 200), 3.f * scale, 0, 1.f * scale);
        DrawLabel(drawList, smallFont, ImVec2(tagStart.x + tagPadding, secondLineTop), IM_COL32(255, 213, 79, 255), tag);
    }
    DrawLabel(drawList, smallFont, ImVec2(thresholdLeft, secondLineTop), IM_COL32(215, 215, 215, 255), thresholdText);
}

// The first fraction past the accurate zone and its slack: where the amber gradient starts.
constexpr float kHudPenaltyStartFraction = kHudAccuracyThresholdFraction + kHudThresholdSlackFraction + 0.001f;

// Green when accurate, the speed's zone color when moving (amber to red), red in the air.
static HudRgba ShotColor(HudShotVerdict verdict, float speed, float maxSpeed) {
    switch (verdict) {
        case HudShotVerdict::Accurate:
            return HudZoneColor(0.f);
        case HudShotVerdict::Moving: {
            // Never green, even if the weapon (and its max speed) changed since the shot.
            float fraction = HudBarFraction(speed, maxSpeed);
            return HudZoneColor(fraction > kHudPenaltyStartFraction ? fraction : kHudPenaltyStartFraction);
        }
        default:
            return HudZoneColor(1.f);
    }
}

// Fill = speed / max speed. Faint zones behind it, a tick at the accuracy threshold.
static void DrawBar(ImDrawList* drawList, const HudPanelFrame& frame, ImVec2 position, ImVec2 size, float scale) {
    ImVec2 end = ImVec2(position.x + size.x, position.y + size.y);
    float rounding = 3.f * scale;
    drawList->AddRectFilled(position, end, overlayIdleColor.ToU32(), rounding);

    if (frame.showsThreshold) {
        float accurateEnd = position.x + size.x * kHudAccuracyThresholdFraction;
        float penaltyEnd = position.x + size.x * kHudFullInaccuracyFraction;
        drawList->AddRectFilled(position, ImVec2(accurateEnd, end.y), ToU32(HudZoneColor(0.f), 0.18f), rounding,
                                ImDrawFlags_RoundCornersLeft);
        drawList->AddRectFilledMultiColor(ImVec2(accurateEnd, position.y), ImVec2(penaltyEnd, end.y),
                                          ToU32(HudZoneColor(kHudPenaltyStartFraction), 0.18f),
                                          ToU32(HudZoneColor(kHudFullInaccuracyFraction), 0.18f),
                                          ToU32(HudZoneColor(kHudFullInaccuracyFraction), 0.18f),
                                          ToU32(HudZoneColor(kHudPenaltyStartFraction), 0.18f));
        drawList->AddRectFilled(ImVec2(penaltyEnd, position.y), end, ToU32(HudZoneColor(1.f), 0.18f), rounding,
                                ImDrawFlags_RoundCornersRight);
    }

    // Without a threshold the bar still shows speed, against a knife's 250 u/s.
    float maxSpeed = frame.showsThreshold ? frame.maxSpeed : 250.f;
    float fraction = frame.hasPlayer ? HudBarFraction(frame.speed, maxSpeed) : 0.f;
    if (fraction > 0.f) {
        HudRgba color = frame.showsThreshold ? HudZoneColor(fraction) : kHudNeutralColor;
        drawList->AddRectFilled(position, ImVec2(position.x + size.x * fraction, end.y), ToU32(color, 0.9f), rounding);
    }

    if (frame.showsThreshold) {
        float tickX = position.x + size.x * kHudAccuracyThresholdFraction;
        drawList->AddLine(ImVec2(tickX, position.y - 3.f * scale), ImVec2(tickX, end.y + 3.f * scale),
                          IM_COL32(255, 255, 255, 230), 2.f * scale);
    }
    drawList->AddRect(position, end, overlayIdleBorderColor.ToU32(), rounding, 0, 1.f * scale);
}

// The last 128 ticks, newest on the right, with the threshold as a horizontal line.
static void DrawGraph(ImDrawList* drawList, const HudPanelFrame& frame, ImVec2 position, ImVec2 size, float scale) {
    ImVec2 end = ImVec2(position.x + size.x, position.y + size.y);
    drawList->AddRectFilled(position, end, IM_COL32(0, 0, 0, 70), 3.f * scale);

    float graphMax = (frame.showsThreshold && frame.maxSpeed > 0.f ? frame.maxSpeed : 250.f) * 1.2f;
    auto yFor = [&](float speed) {
        float clamped = ClampToRange(speed / graphMax, 0.f, 1.f);
        return end.y - clamped * size.y;
    };

    if (frame.showsThreshold) {
        float thresholdY = yFor(frame.threshold);
        for (float x = position.x; x < end.x; x += 8.f * scale) {
            float dashEnd = x + 4.f * scale < end.x ? x + 4.f * scale : end.x;
            drawList->AddLine(ImVec2(x, thresholdY), ImVec2(dashEnd, thresholdY), IM_COL32(255, 255, 255, 140),
                              1.f * scale);
        }
    }

    if (frame.history.IsEmpty()) {
        return;
    }

    int newest = frame.history.NewestTick();
    float step = size.x / (float)(kHudHistoryTicks - 1);
    const HudHistorySample* previous = nullptr;
    float previousX = 0.f;
    for (int age = kHudHistoryTicks - 1; age >= 0; age--) {
        const HudHistorySample* sample = frame.history.At(newest - age);
        float x = end.x - age * step;
        if (sample != nullptr && previous != nullptr) {
            HudRgba color = sample->hasZone ? HudZoneColor(sample->fraction) : kHudNeutralColor;
            drawList->AddLine(ImVec2(previousX, yFor(previous->speed)), ImVec2(x, yFor(sample->speed)), ToU32(color),
                              2.f * scale);
        }
        if (sample != nullptr) {
            previous = sample;
            previousX = x;
        }
    }

    // Shots on the curve: a dot when accurate, a cross when not, so the shape tells them apart without the color.
    float radius = 4.f * scale;
    for (int i = 0; i < frame.shots.MarkerCount(); i++) {
        const HudShotMarker& marker = frame.shots.Marker(i);
        int age = newest - marker.tick;
        if (age < 0 || age >= kHudHistoryTicks) {
            continue;
        }

        ImVec2 center = ImVec2(end.x - age * step, yFor(marker.speed));
        ImU32 color = ToU32(ShotColor(marker.verdict, marker.speed, frame.maxSpeed));
        if (marker.verdict == HudShotVerdict::Accurate) {
            drawList->AddCircleFilled(center, radius + 1.5f * scale, IM_COL32(0, 0, 0, 220));
            drawList->AddCircleFilled(center, radius, color);
            continue;
        }
        ImVec2 topLeft = ImVec2(center.x - radius, center.y - radius);
        ImVec2 bottomRight = ImVec2(center.x + radius, center.y + radius);
        ImVec2 bottomLeft = ImVec2(center.x - radius, center.y + radius);
        ImVec2 topRight = ImVec2(center.x + radius, center.y - radius);
        for (int pass = 0; pass < 2; pass++) {
            ImU32 lineColor = pass == 0 ? IM_COL32(0, 0, 0, 220) : color;
            float thickness = (pass == 0 ? 4.5f : 2.5f) * scale;
            drawList->AddLine(topLeft, bottomRight, lineColor, thickness);
            drawList->AddLine(bottomLeft, topRight, lineColor, thickness);
        }
    }
}

// The first shot of the latest burst: verdict, speed, burst size, and timing ("stopped 47 ms before").
static void DrawShotRow(ImDrawList* drawList, const HudPanelFrame& frame, ImVec2 position, ImVec2 size, float scale) {
    float fontSize = ImGui::GetFontSize() * scale * 0.85f;
    float textTop = position.y + (size.y - TextSize(fontSize, "Ag").y) * 0.5f;
    const HudShotSummary& shot = frame.shots.Summary();
    if (!frame.hasPlayer || !shot.hasShot) {
        if (frame.hasPlayer) {
            DrawLabel(drawList, fontSize, ImVec2(position.x, textTop), overlayMutedTextColor.ToU32(), "no shot yet");
        }
        return;
    }

    // Dimmed once its marker has left the graph.
    bool isOld = frame.history.IsEmpty() || frame.history.NewestTick() - shot.tick >= kHudHistoryTicks;
    float alpha = isOld ? 0.55f : 1.f;

    const char* label = shot.verdict == HudShotVerdict::Accurate ? "ACCURATE"
                        : shot.verdict == HudShotVerdict::Moving ? "MOVING"
                                                                  : "IN AIR";
    HudRgba color = ShotColor(shot.verdict, shot.speed, frame.maxSpeed);
    ImVec2 labelSize = TextSize(fontSize, label);
    float tagPadding = 4.f * scale;
    ImVec2 tagStart = ImVec2(position.x, textTop);
    ImVec2 tagEnd = ImVec2(position.x + labelSize.x + tagPadding * 2.f, textTop + labelSize.y);
    drawList->AddRectFilled(tagStart, tagEnd, ToU32(color, 0.25f * alpha), 3.f * scale);
    drawList->AddRect(tagStart, tagEnd, ToU32(color, 0.8f * alpha), 3.f * scale, 0, 1.f * scale);
    DrawLabel(drawList, fontSize, ImVec2(tagStart.x + tagPadding, textTop), ToU32(color, alpha), label);

    char speedText[48];
    if (shot.burstShots > 1) {
        snprintf(speedText, sizeof(speedText), "%d u/s, 1st of %d", (int)(shot.speed + 0.5f), shot.burstShots);
    } else {
        snprintf(speedText, sizeof(speedText), "%d u/s", (int)(shot.speed + 0.5f));
    }
    DrawLabel(drawList, fontSize, ImVec2(tagEnd.x + 6.f * scale, textTop), ToU32(HudRgba{235, 235, 235, 255}, alpha),
              speedText);

    char timing[48];
    HudFormatShotTiming(shot, frame.tickInterval, timing, sizeof(timing));
    if (timing[0] != '\0') {
        ImVec2 timingSize = TextSize(fontSize, timing);
        DrawLabel(drawList, fontSize, ImVec2(position.x + size.x - timingSize.x, textTop),
                  ToU32(HudRgba{190, 190, 190, 255}, alpha), timing);
    }
}

static void DrawKey(ImDrawList* drawList, ImVec2 position, ImVec2 size, const char* label, bool isPressed,
                    bool isKnown, float scale) {
    ImVec2 end = ImVec2(position.x + size.x, position.y + size.y);
    float rounding = 4.f * scale;
    ImU32 fill = isPressed ? overlayActiveColor.ToU32() : overlayIdleColor.ToU32();
    ImU32 border = isPressed ? overlayActiveBorderColor.ToU32() : overlayIdleBorderColor.ToU32();
    if (!isKnown) {
        fill = IM_COL32(30, 30, 30, 140);
        border = IM_COL32(70, 70, 70, 160);
    }
    drawList->AddRectFilled(position, end, fill, rounding);
    drawList->AddRect(position, end, border, rounding, 0, 1.5f * scale);

    float fontSize = ImGui::GetFontSize() * scale * 0.85f;
    ImVec2 textSize = TextSize(fontSize, label);
    ImU32 textColor = isKnown ? overlayTextColor.ToU32() : IM_COL32(120, 120, 120, 200);
    DrawLabel(drawList, fontSize,
             ImVec2(position.x + (size.x - textSize.x) * 0.5f, position.y + (size.y - textSize.y) * 0.5f), textColor,
             label);
}

// 3x3: walk, forward, jump / left, back, right / duck, fire, right-click.
static void DrawKeys(ImDrawList* drawList, const HudPanelFrame& frame, ImVec2 position, ImVec2 size, float scale) {
    struct Key {
        const char* label;
        uint64_t bit;
    };
    static const Key keys[9] = {
        {"WALK", BUTTON_SPEED}, {"W", BUTTON_FORWARD},   {"JUMP", BUTTON_JUMP},
        {"A", BUTTON_MOVE_LEFT}, {"S", BUTTON_BACK},     {"D", BUTTON_MOVE_RIGHT},
        {"DUCK", BUTTON_DUCK},   {"FIRE", BUTTON_ATTACK}, {"RMB", BUTTON_ATTACK2},
    };

    float spacing = 5.f * scale;
    ImVec2 keySize = ImVec2((size.x - spacing * 2.f) / 3.f, (size.y - spacing * 2.f) / 3.f);
    bool isKnown = frame.hasPlayer && frame.hasInputData;
    for (int i = 0; i < 9; i++) {
        int column = i % 3;
        int row = i / 3;
        ImVec2 keyPosition =
            ImVec2(position.x + column * (keySize.x + spacing), position.y + row * (keySize.y + spacing));
        DrawKey(drawList, keyPosition, keySize, keys[i].label, isKnown && (frame.buttons & keys[i].bit) != 0, isKnown,
                scale);
    }

    if (!isKnown && frame.hasPlayer) {
        const char* text = "no input data";
        float fontSize = ImGui::GetFontSize() * scale * 0.9f;
        ImVec2 textSize = TextSize(fontSize, text);
        ImVec2 textPosition =
            ImVec2(position.x + (size.x - textSize.x) * 0.5f, position.y + (size.y - textSize.y) * 0.5f);
        float padding = 6.f * scale;
        drawList->AddRectFilled(ImVec2(textPosition.x - padding, textPosition.y - padding * 0.5f),
                                ImVec2(textPosition.x + textSize.x + padding, textPosition.y + textSize.y + padding * 0.5f),
                                IM_COL32(20, 20, 20, 220), 4.f * scale);
        DrawLabel(drawList, fontSize, textPosition, overlayMutedTextColor.ToU32(), text);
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
    const HudPanelFrame& frame = drawnFrame;

    // 1080p is the reference size, times the factor the user set.
    float scale = displaySize.y / 1080.f * style.scale;
    float padding = 12.f * scale;
    float spacing = 8.f * scale;
    float contentWidth = 320.f * scale;
    float readoutHeight = 52.f * scale;
    float barHeight = 16.f * scale;
    float graphHeight = 64.f * scale;
    float shotRowHeight = 20.f * scale;
    float keysHeight = 96.f * scale;
    float contentHeight = readoutHeight + barHeight + graphHeight + shotRowHeight + keysHeight + spacing * 4.f;
    ImVec2 panelSize = ImVec2(contentWidth + padding * 2.f, contentHeight + padding * 2.f + 6.f * scale);

    ImVec2 panelPosition =
        ImVec2(style.fractionX * displaySize.x - panelSize.x, style.fractionY * displaySize.y - panelSize.y * 0.5f);
    panelPosition.x = ClampToRange(panelPosition.x, 0.f, displaySize.x - panelSize.x);
    panelPosition.y = ClampToRange(panelPosition.y, 0.f, displaySize.y - panelSize.y);
    ImVec2 panelEnd = ImVec2(panelPosition.x + panelSize.x, panelPosition.y + panelSize.y);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilled(
        panelPosition, panelEnd,
        ImGui::ColorConvertFloat4ToU32(ToBackgroundColor(overlayPanelBackgroundColor,
                                                         style.backgroundOpacity > kMinBackgroundOpacity
                                                             ? style.backgroundOpacity
                                                             : kMinBackgroundOpacity)),
        8.f * scale);
    drawList->AddRect(panelPosition, panelEnd,
                      style.isHighlighted ? overlayHighlightedBorderColor.ToU32() : overlayBorderColor.ToU32(),
                      8.f * scale, 0, 2.f * scale);

    float left = panelPosition.x + padding;
    float top = panelPosition.y + padding;
    DrawReadout(drawList, frame, ImVec2(left, top), ImVec2(contentWidth, readoutHeight), scale);
    top += readoutHeight + spacing;
    // The threshold tick sticks out of the bar by a few pixels.
    top += 3.f * scale;
    DrawBar(drawList, frame, ImVec2(left, top), ImVec2(contentWidth, barHeight), scale);
    top += barHeight + spacing + 3.f * scale;
    DrawGraph(drawList, frame, ImVec2(left, top), ImVec2(contentWidth, graphHeight), scale);
    top += graphHeight + spacing;
    DrawShotRow(drawList, frame, ImVec2(left, top), ImVec2(contentWidth, shotRowHeight), scale);
    top += shotRowHeight + spacing;
    DrawKeys(drawList, frame, ImVec2(left, top), ImVec2(contentWidth, keysHeight), scale);

    layout.position = panelPosition;
    layout.size = panelSize;

    RecordCost(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
    return layout;
}
