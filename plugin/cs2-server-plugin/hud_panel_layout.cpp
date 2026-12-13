#include "hud_panel_layout.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "hud_speed_history.h"
#include "hud_ticks.h"

constexpr float kBaseWidth = 360.f;
constexpr float kLeftGutter = 56.f;
constexpr float kRightMargin = 6.f;
constexpr float kBasePlotWidth = kBaseWidth - kLeftGutter - kRightMargin;
constexpr float kUnitsPerSecond = kBasePlotWidth / (kHudGraphMinSeconds - kHudDefaultTickInterval);

constexpr float kHeaderBaseline = 14.f;
constexpr float kHeaderHeight = 20.f;
constexpr float kWordBelowTop = 20.f;
constexpr float kDistanceBelowTop = 41.f;
constexpr float kNumberBelowTop = 42.f;
constexpr float kReadoutHeight = 62.f;
constexpr float kDistanceLineHeight = 41.f;
constexpr float kBarMarkAbove = 4.f;
constexpr float kBarToGraph = 24.f;
constexpr float kGraphHeight = 60.f;
constexpr float kLanesGap = 4.f;
constexpr float kLanesHeight = 54.f;
constexpr float kAxisBelowPlot = 12.f;
constexpr float kShotBelowAxis = 6.f;
constexpr float kShotBelowPlot = 6.f;
constexpr float kShotLineHeight = 17.f;
constexpr float kShotRowFoot = 8.f;
constexpr float kInfoToggleBelowPlot = 2.f;
constexpr float kInfoToggleHeight = 14.f;
constexpr float kInfoToggleFoot = 2.f;

constexpr float kButtonTop = 4.f;
constexpr float kButtonHeight = 20.f;
constexpr float kButtonsMargin = 6.f;
constexpr float kReplayWidth = 36.f;
constexpr float kReplayGap = 4.f;
constexpr float kStepGroupGap = 18.f;
constexpr float kStepButtonWidth = 22.f;
constexpr float kTickLabelWidth = 36.f;
constexpr float kStepLabelWidth = 96.f;
constexpr float kStepsRowGap = 4.f;
constexpr float kKillLinePanelWidth = kBaseWidth;
constexpr float kMenuToggleWidth = 22.f;
constexpr float kMenuToggleGap = 6.f;
constexpr float kMenuWidth = 196.f;
constexpr float kMenuTopGap = 2.f;
constexpr float kMenuPadding = 4.f;
constexpr float kMenuRowHeight = 19.f;
constexpr float kMenuStepKillsWidth = 44.f;
constexpr float kMenuStepBadShotsWidth = 70.f;
constexpr float kViewWidth = 42.f;
constexpr float kViewHeight = 16.f;
constexpr float kViewGap = 4.f;
constexpr float kCreditLeft = 6.f;
constexpr float kCreditWidth = 132.f;
constexpr float kCreditTop = 2.f;
constexpr float kCreditBottom = 20.f;

constexpr float kControlWidth = kBaseWidth;
constexpr float kControlMargin = 8.f;
constexpr float kControlLabelRow = 22.f;
constexpr float kControlLabelBaseline = 14.f;
constexpr float kControlRowGap = 4.f;
constexpr float kControlSectionGap = 8.f;
constexpr float kPlayPauseWidth = 34.f;
constexpr float kSliderHeight = 20.f;
constexpr float kSliderInset = 6.f;
constexpr float kViewRowHeight = 26.f;
constexpr float kXrayWidth = 110.f;

constexpr float kKeyHeight = 26.f;
constexpr float kKeyGap = 4.f;
constexpr float kLetterWidth = 30.f;
constexpr float kActionWidth = 46.f;
constexpr float kMouseWidth = 24.f;
constexpr float kMouseGap = 10.f;
constexpr float kKeyRadius = 4.f;
constexpr float kKeysPadding = 6.f;

static float Clamp(float value, float low, float high) {
    return value > high ? (high > low ? high : low) : (value < low ? low : value);
}

int HudGraphWindowTicks(float seconds, float tickInterval) {
    long ticks = std::lround(HudClampGraphSeconds(seconds) / HudTickIntervalOrDefault(tickInterval));
    if (ticks < 2) {
        return 2;
    }
    return ticks > kHudHistoryTicks ? kHudHistoryTicks : (int)ticks;
}

float HudGraphSecondsForWidth(float width, float tickInterval) {
    float plotWidth = width - kLeftGutter - kRightMargin;
    return HudClampGraphSeconds(plotWidth / kUnitsPerSecond + HudTickIntervalOrDefault(tickInterval));
}

float HudGraphMaxZoom(int windowTicks, float tickInterval) {
    float interval = HudTickIntervalOrDefault(tickInterval);
    float least = kHudGraphZoomLeastSeconds / interval;
    float zoom = (float)(windowTicks - 1) / least;
    return zoom > 1.f ? zoom : 1.f;
}

float HudClampGraphZoom(float zoom, int windowTicks, float tickInterval) {
    if (!(zoom >= 1.f)) {
        return 1.f;
    }
    float most = HudGraphMaxZoom(windowTicks, tickInterval);
    return zoom > most ? most : zoom;
}

float HudWheelGraphZoom(float zoom, float notches, int windowTicks, float tickInterval) {
    float from = HudClampGraphZoom(zoom, windowTicks, tickInterval);
    return HudClampGraphZoom(from * std::pow(kHudGraphZoomStep, notches), windowTicks, tickInterval);
}

constexpr float kZoomEaseSeconds = 0.06f;

float HudEaseGraphZoom(float shown, float target, float seconds) {
    if (!(shown >= 1.f) || !(target >= 1.f) || !(seconds > 0.f)) {
        return target >= 1.f ? target : 1.f;
    }
    float from = std::log(shown);
    float to = std::log(target);
    float eased = to + (from - to) * std::exp(-seconds / kZoomEaseSeconds);
    return std::fabs(eased - to) < 0.001f ? target : std::exp(eased);
}

int HudGraphGridTicks(float zoom, float tickInterval) {
    constexpr int kSteps[] = {1, 2, 5, 10, 20, 50, 100, 200, 500};
    float unitsPerTick = HudTickIntervalOrDefault(tickInterval) * kUnitsPerSecond * (zoom > 1.f ? zoom : 1.f);
    for (int step : kSteps) {
        if ((float)step * unitsPerTick >= kHudGraphGridLeastUnits) {
            return step;
        }
    }
    return 1000;
}

HudPanelGeometry HudPanelGeometryFor(const HudPanelOptions& options) {
    HudPanelGeometry g;
    float interval = HudTickIntervalOrDefault(options.tickInterval);
    g.windowTicks = HudGraphWindowTicks(options.graphSeconds, interval);
    g.windowSeconds = g.windowTicks * interval;
    g.tickStep = interval * kUnitsPerSecond;
    g.zoom = HudClampGraphZoom(options.zoom, g.windowTicks, interval);
    g.shownSteps = (float)(g.windowTicks - 1) / g.zoom;
    int shown = (int)std::ceil(g.shownSteps - 0.001f) + 2;
    g.shownTicks = shown < g.windowTicks ? shown : g.windowTicks;
    float plotWidth = (g.windowTicks - 1) * g.tickStep;
    g.width = kLeftGutter + plotWidth + kRightMargin;
    g.width = g.width < kBaseWidth - 0.5f ? kBaseWidth : g.width;
    g.right = g.width - kRightMargin;
    g.plotLeft = g.right - plotWidth;
    g.barLeft = g.right - kBasePlotWidth;

    bool isTwoLines = options.showsSpeed || options.showsTagged;
    bool isDistanceLine = !isTwoLines && options.showsDistance;
    float readoutHeight = isTwoLines ? kReadoutHeight : (isDistanceLine ? kDistanceLineHeight : kBarMarkAbove);
    float readoutTop = kHeaderHeight;
    g.headerBaseline = kHeaderBaseline;
    g.wordBaseline = readoutTop + kWordBelowTop;
    g.distanceBaseline = readoutTop + (isTwoLines ? kDistanceBelowTop : kWordBelowTop);
    g.numberBaseline = readoutTop + kNumberBelowTop;
    g.barTop = readoutTop + readoutHeight;

    g.graphTop = g.barTop + kBarToGraph;
    g.graphBottom = g.graphTop + kGraphHeight;
    g.hasLanes = options.showsLanes;
    g.lanesTop = g.hasLanes ? g.graphBottom + kLanesGap : g.graphBottom;
    g.lanesBottom = g.hasLanes ? g.lanesTop + kLanesHeight : g.graphBottom;
    g.plotBottom = g.lanesBottom;
    g.hasTickNumbers = options.showsTickNumbers;
    g.tickNumbersBaseline = g.plotBottom + kAxisBelowPlot;
    g.shotTop = g.hasTickNumbers ? g.tickNumbersBaseline + kShotBelowAxis : g.plotBottom + kShotBelowPlot;
    g.hasShotInfo = options.showsShotInfo;
    bool showsVerdict = g.hasShotInfo && options.showsVerdict;
    bool showsDetailsLine = g.hasShotInfo && options.showsDetailsLine;
    float lines = (showsVerdict ? 1.f : 0.f) + (showsDetailsLine ? 1.f : 0.f);
    g.verdictBaseline = g.shotTop + kShotLineHeight;
    g.detailsBaseline = g.shotTop + (showsVerdict ? 2.f : 1.f) * kShotLineHeight;
    bool hasShotRow = lines > 0.f || (g.hasShotInfo && options.showsPunchStrip);
    g.height = g.shotTop + (hasShotRow ? lines * kShotLineHeight + kShotRowFoot : 0.f);
    g.infoToggle = {g.plotLeft - 40.f, g.plotBottom + kInfoToggleBelowPlot, g.plotLeft - 4.f,
                    g.plotBottom + kInfoToggleBelowPlot + kInfoToggleHeight};
    g.height = std::max(g.height, g.infoToggle.y1 + kInfoToggleFoot);

    g.menuToggle = {g.right - kMenuToggleWidth, kButtonTop, g.right, kButtonTop + kButtonHeight};
    g.controlPanelToggle = {g.menuToggle.x0 - kReplayGap - kMenuToggleWidth, kButtonTop, g.menuToggle.x0 - kReplayGap,
                            kButtonTop + kButtonHeight};
    g.headerRight = g.controlPanelToggle.x0 - kMenuToggleGap;
    g.credit = {kCreditLeft, kCreditTop, kCreditLeft + kCreditWidth, kCreditBottom};
    g.headerLeft = g.credit.x1 + kMenuToggleGap;

    if (options.isMenuOpen) {
        float rowsHeight = kHudMenuRows * kMenuRowHeight;
        float height = 2.f * kMenuPadding + rowsHeight;
        float top = options.hasMenuTop ? options.menuTop : g.menuToggle.y1 + kMenuTopGap;
        top = std::max(std::min(top, options.menuBottomLimit - height), options.menuTopLimit);
        g.menu = {g.right - kMenuWidth, top, g.right, top + height};
        for (int i = 0; i < kHudMenuRows; i++) {
            float rowTop = top + kMenuPadding + i * kMenuRowHeight;
            g.menuRows[i] = {g.menu.x0, rowTop, g.menu.x1, rowTop + kMenuRowHeight};
        }
        const HudRect& first = g.menuRows[0];
        float right = first.x1 - kMenuPadding;
        g.menuStepBadShots = {right - kMenuStepBadShotsWidth, first.y0, right, first.y1};
        g.menuStepKills = {g.menuStepBadShots.x0 - kMenuStepKillsWidth, first.y0, g.menuStepBadShots.x0, first.y1};
    }

    g.lanesToggle = {g.plotLeft - 40.f, g.graphBottom - 13.f, g.plotLeft - 4.f, g.graphBottom + 1.f};
    g.resizeHandle = {0.f, g.graphTop, 14.f, g.plotBottom};
    g.graphArea = {g.plotLeft, g.graphTop, g.right, (g.hasTickNumbers ? g.tickNumbersBaseline : g.plotBottom) + 3.f};
    return g;
}

static float PlaceStepper(float x, float top, float labelWidth, HudRect* previous, HudRect* label, HudRect* next) {
    float bottom = top + kButtonHeight;
    *previous = {x, top, x + kStepButtonWidth, bottom};
    *label = {previous->x1, top, previous->x1 + labelWidth, bottom};
    *next = {label->x1, top, label->x1 + kStepButtonWidth, bottom};
    return next->x1 + kStepGroupGap;
}

// The longest replay at the outside.
static float PlaceReplaySide(float x, float top, bool isBack, HudRect* rects) {
    for (int i = 0; i < kHudReplayRows; i++) {
        int row = isBack ? kHudReplayRows - 1 - i : i;
        rects[row] = {x, top, x + kReplayWidth, top + kButtonHeight};
        x += kReplayWidth + kReplayGap;
    }
    return x - kReplayGap + kStepGroupGap;
}

static void PlaceKillLine(HudButtonsPanelGeometry* g, float width, float bottom, float right, bool hasSeenLine) {
    g->killLineHeight = kHudKillLineHeight;
    float lineTop = bottom - kHudKillLineHeight;
    g->killLine = {0.f, lineTop, width, bottom};
    float viewTop = lineTop + (kHudKillLineHeight - kViewHeight) * 0.5f;
    g->victimView = {right - kViewWidth, viewTop, right, viewTop + kViewHeight};
    g->killerView = {g->victimView.x0 - kViewGap - kViewWidth, viewTop, g->victimView.x0 - kViewGap,
                     viewTop + kViewHeight};
    if (hasSeenLine) {
        g->seenLineHeight = kHudSeenLineHeight;
        g->seenLine = {0.f, lineTop - kHudSeenLineHeight, width, lineTop};
    }
}

static void ShiftRight(HudRect* rect, float dx) {
    if (!rect->IsEmpty()) {
        rect->x0 += dx;
        rect->x1 += dx;
    }
}

HudButtonsPanelGeometry HudButtonsPanelGeometryFor(const HudButtonsPanelOptions& options) {
    HudButtonsPanelGeometry g;
    bool hasKillLine = options.hasKillLine && options.showsTickSteps;
    // The bottom row goes back on the left and forward on the right; the steps get their own row when it is full.
    bool isStepsAbove = options.showsSteps && options.showsReplayButtons;
    float x = kButtonsMargin;
    if (options.showsSteps && !isStepsAbove) {
        x = PlaceStepper(x, kButtonTop, kStepLabelWidth, &g.previousStep, &g.stepLabel, &g.nextStep);
    }
    if (options.showsReplayButtons) {
        x = PlaceReplaySide(x, kButtonTop, true, g.replayBack);
    }
    if (options.showsTickSteps) {
        x = PlaceStepper(x, kButtonTop, kTickLabelWidth, &g.previousTick, &g.tickLabel, &g.nextTick);
    }
    if (options.showsReplayButtons) {
        x = PlaceReplaySide(x, kButtonTop, false, g.replayForward);
    }
    if (x == kButtonsMargin) {
        return g;
    }
    float naturalWidth = x - kStepGroupGap + kButtonsMargin;
    g.width = hasKillLine && naturalWidth < kKillLinePanelWidth ? kKillLinePanelWidth : naturalWidth;
    g.rowHeight = 2.f * kButtonTop + kButtonHeight;
    float dx = g.width - naturalWidth;
    for (HudRect* rect : {&g.previousStep, &g.stepLabel, &g.nextStep, &g.previousTick, &g.tickLabel, &g.nextTick}) {
        ShiftRight(rect, dx);
    }
    for (int row = 0; row < kHudReplayRows; row++) {
        ShiftRight(&g.replayBack[row], dx);
        ShiftRight(&g.replayForward[row], dx);
    }
    if (isStepsAbove) {
        g.stepsRowHeight = kButtonHeight + kStepsRowGap;
        PlaceStepper(kButtonsMargin, kButtonTop - g.stepsRowHeight, kStepLabelWidth, &g.previousStep, &g.stepLabel,
                     &g.nextStep);
    }

    if (hasKillLine) {
        PlaceKillLine(&g, g.width, -g.stepsRowHeight, g.width - kButtonsMargin, options.hasSeenLine);
    }
    return g;
}

HudControl HudButtonsPanelControlAt(const HudButtonsPanelGeometry& geometry, float x, float y) {
    if (geometry.killerView.Contains(x, y)) {
        return HudControl::KillerView;
    }
    if (geometry.victimView.Contains(x, y)) {
        return HudControl::VictimView;
    }
    for (int row = 0; row < kHudReplayRows; row++) {
        if (geometry.replayBack[row].Contains(x, y)) {
            return HudReplayControl(row, true);
        }
        if (geometry.replayForward[row].Contains(x, y)) {
            return HudReplayControl(row, false);
        }
    }
    if (geometry.previousStep.Contains(x, y)) {
        return HudControl::PreviousStep;
    }
    if (geometry.nextStep.Contains(x, y)) {
        return HudControl::NextStep;
    }
    if (geometry.previousTick.Contains(x, y)) {
        return HudControl::PreviousTick;
    }
    if (geometry.nextTick.Contains(x, y)) {
        return HudControl::NextTick;
    }
    return HudControl::None;
}

HudRect HudDockedButtonsRow(const HudRect& mainPanel, float width, float rowHeight, float lineHeight, float gap,
                            float displayWidth, float displayHeight) {
    float x0 = Clamp(mainPanel.x1 - width, 0.f, displayWidth - width);
    float y0 = Clamp(mainPanel.y0 - gap - rowHeight, lineHeight, displayHeight - rowHeight);
    return {x0, y0, x0 + width, y0 + rowHeight};
}

bool HudIsNearDock(float rowRight, float rowTop, float dockedRight, float dockedTop, float scale) {
    float reach = kHudDockSnap * scale;
    return std::fabs(rowRight - dockedRight) <= reach && std::fabs(rowTop - dockedTop) <= reach;
}

HudControlPanelGeometry HudControlPanelGeometryFor(const HudControlPanelOptions& options) {
    HudControlPanelGeometry g;
    g.width = kControlWidth;
    float right = g.width - kControlMargin;
    g.playbackLabelBaseline = kControlLabelBaseline;
    float closeTop = (kControlLabelRow - kButtonHeight) * 0.5f;
    g.close = {right - kMenuToggleWidth, closeTop, right, closeTop + kButtonHeight};

    float top = kControlLabelRow;
    float bottom = top + kButtonHeight;
    float sideWidth = kHudReplayRows * kReplayWidth + (kHudReplayRows - 1) * kReplayGap;
    PlaceReplaySide(kControlMargin, top, true, g.strip.replayBack);
    PlaceReplaySide(right - sideWidth, top, false, g.strip.replayForward);
    float middle = (g.strip.replayBack[0].x1 + g.strip.replayForward[0].x0) * 0.5f;
    g.playPause = {middle - kPlayPauseWidth * 0.5f, top, middle + kPlayPauseWidth * 0.5f, bottom};
    g.strip.previousTick = {g.playPause.x0 - kReplayGap - kStepButtonWidth, top, g.playPause.x0 - kReplayGap, bottom};
    g.strip.nextTick = {g.playPause.x1 + kReplayGap, top, g.playPause.x1 + kReplayGap + kStepButtonWidth, bottom};
    float y = bottom;

    if (options.showsSteps) {
        float stepsTop = y + kControlRowGap;
        float stepsLeft = (g.width - (2.f * kStepButtonWidth + kStepLabelWidth)) * 0.5f;
        PlaceStepper(stepsLeft, stepsTop, kStepLabelWidth, &g.strip.previousStep, &g.strip.stepLabel,
                     &g.strip.nextStep);
        y = stepsTop + kButtonHeight;
    }

    g.speedDivider = y + kControlSectionGap;
    g.speedLabelBaseline = g.speedDivider + kControlLabelBaseline;
    top = g.speedDivider + kControlLabelRow;
    g.speedSlider = {kControlMargin, top, right, top + kSliderHeight};
    top = g.speedSlider.y1 + kControlRowGap;
    float presetWidth = (right - kControlMargin - (kHudSpeedPresetCount - 1) * kReplayGap) / kHudSpeedPresetCount;
    for (int i = 0; i < kHudSpeedPresetCount; i++) {
        float left = kControlMargin + i * (presetWidth + kReplayGap);
        g.speedPresets[i] = {left, top, left + presetWidth, top + kButtonHeight};
    }

    g.viewDivider = top + kButtonHeight + kControlSectionGap;
    g.viewLabelBaseline = g.viewDivider + kControlLabelBaseline;
    top = g.viewDivider + kControlLabelRow;
    g.xray = {kControlMargin, top, kControlMargin + kXrayWidth, top + kViewRowHeight};
    g.killerPov = {g.xray.x1 + kControlSectionGap, top, right, top + kViewRowHeight};
    g.height = g.killerPov.y1 + kControlMargin;

    if (options.hasKillLine) {
        PlaceKillLine(&g.strip, g.width, 0.f, right, options.hasSeenLine);
    }
    return g;
}

HudControl HudControlPanelControlAt(const HudControlPanelGeometry& geometry, float x, float y) {
    HudControl control = HudButtonsPanelControlAt(geometry.strip, x, y);
    if (control != HudControl::None) {
        return control;
    }
    if (geometry.close.Contains(x, y)) {
        return HudControl::ControlPanelClose;
    }
    if (geometry.playPause.Contains(x, y)) {
        return HudControl::PlayPause;
    }
    if (geometry.speedSlider.Contains(x, y)) {
        return HudControl::SpeedSlider;
    }
    for (int i = 0; i < kHudSpeedPresetCount; i++) {
        if (geometry.speedPresets[i].Contains(x, y)) {
            return HudSpeedPresetControl(i);
        }
    }
    if (geometry.xray.Contains(x, y)) {
        return HudControl::Xray;
    }
    if (geometry.killerPov.Contains(x, y)) {
        return HudControl::KillerPov;
    }
    return HudControl::None;
}

float HudSpeedSliderFractionAt(const HudControlPanelGeometry& geometry, float x) {
    float left = geometry.speedSlider.x0 + kSliderInset;
    float right = geometry.speedSlider.x1 - kSliderInset;
    return Clamp((x - left) / (right - left), 0.f, 1.f);
}

HudRect HudControlPanelHome(float width, float height, float displayWidth, float displayHeight) {
    float x0 = Clamp(kHudControlPanelHomeMiddle * displayWidth - width * 0.5f, 0.f, displayWidth - width);
    float y0 = Clamp(kHudControlPanelHomeBottom * displayHeight - height, 0.f, displayHeight - height);
    return {x0, y0, x0 + width, y0 + height};
}

bool HudSpeedPresetOf(HudControl control, int* index) {
    int i = (int)control - (int)HudControl::SpeedPreset0;
    if (i < 0 || i >= kHudSpeedPresetCount) {
        return false;
    }
    *index = i;
    return true;
}

static const float kSpeedSpan = std::log(kHudSpeedPresets[kHudSpeedPresetCount - 1] / kHudSpeedPresets[0]);

float HudSpeedSliderFractionFor(float speed) {
    if (!(speed > kHudSpeedPresets[0])) {
        return 0.f;
    }
    return Clamp(std::log(speed / kHudSpeedPresets[0]) / kSpeedSpan, 0.f, 1.f);
}

float HudSpeedSliderPresetAt(float fraction) {
    float nearest = kHudSpeedPresets[0];
    float nearestDistance = 2.f;
    for (float preset : kHudSpeedPresets) {
        float distance = std::fabs(fraction - HudSpeedSliderFractionFor(preset));
        if (distance < nearestDistance) {
            nearest = preset;
            nearestDistance = distance;
        }
    }
    return nearest;
}

bool HudIsSameTimeScale(float timeScale, float preset) { return std::fabs(timeScale - preset) <= preset * 0.01f; }

void HudFormatTimeScale(float speed, char* out, size_t size) {
    snprintf(out, size, "%gx", std::round(speed * 100.f) / 100.f);
}

HudControl HudControlAt(const HudPanelGeometry& geometry, float x, float y) {
    if (geometry.menu.Contains(x, y)) {
        if (geometry.menuStepKills.Contains(x, y)) {
            return HudControl::MenuStepKills;
        }
        if (geometry.menuStepBadShots.Contains(x, y)) {
            return HudControl::MenuStepBadShots;
        }
        for (int i = 1; i < kHudMenuRows; i++) {
            if (geometry.menuRows[i].Contains(x, y)) {
                return kHudMenu[i];
            }
        }
        return HudControl::MenuArea;
    }
    if (geometry.menuToggle.Contains(x, y)) {
        return HudControl::MenuToggle;
    }
    if (geometry.controlPanelToggle.Contains(x, y)) {
        return HudControl::ControlPanelToggle;
    }
    if (geometry.credit.Contains(x, y)) {
        return HudControl::Credit;
    }
    if (geometry.lanesToggle.Contains(x, y)) {
        return HudControl::LanesToggle;
    }
    if (geometry.infoToggle.Contains(x, y)) {
        return HudControl::InfoToggle;
    }
    if (geometry.resizeHandle.Contains(x, y)) {
        return HudControl::GraphResize;
    }
    return HudControl::None;
}

bool HudToggleOf(HudControl control, HudToggle* toggle) {
    int index = (int)control - (int)HudControl::MenuFirstToggle;
    if (index < 0 || index >= kHudToggleCount) {
        return false;
    }
    *toggle = (HudToggle)index;
    return true;
}

bool HudReplayOf(HudControl control, int* row, bool* isBack) {
    int index = (int)control - (int)HudControl::ReplayBack;
    if (index < 0 || index >= 2 * kHudReplayRows) {
        return false;
    }
    *row = index / 2;
    *isBack = index % 2 == 0;
    return true;
}

float HudReplaySecondsOf(HudControl control) {
    int row = 0;
    bool isBack = false;
    if (!HudReplayOf(control, &row, &isBack)) {
        return 0.f;
    }
    return isBack ? -kHudReplaySeconds[row] : kHudReplaySeconds[row];
}

const char* HudControlName(HudControl control) {
    HudToggle toggle = HudToggle::KeysPanel;
    if (HudToggleOf(control, &toggle)) {
        return kHudToggles[(int)toggle].controlName;
    }
    switch (control) {
        case HudControl::ReplayBack:
            return "replay_back";
        case HudControl::ReplayForward:
            return "replay_forward";
        case HudControl::ReplayBack5:
            return "replay_back_5";
        case HudControl::ReplayForward5:
            return "replay_forward_5";
        case HudControl::ReplayBack10:
            return "replay_back_10";
        case HudControl::ReplayForward10:
            return "replay_forward_10";
        case HudControl::LanesToggle:
            return "lanes_toggle";
        case HudControl::InfoToggle:
            return "info_toggle";
        case HudControl::GraphResize:
            return "graph_resize";
        case HudControl::PreviousStep:
            return "previous_step";
        case HudControl::NextStep:
            return "next_step";
        case HudControl::PreviousTick:
            return "previous_tick";
        case HudControl::NextTick:
            return "next_tick";
        case HudControl::ShotMarker:
            return "shot_marker";
        case HudControl::KillerView:
            return "killer_view";
        case HudControl::VictimView:
            return "victim_view";
        case HudControl::PlayPause:
            return "play_pause";
        case HudControl::SpeedSlider:
            return "speed_slider";
        case HudControl::SpeedPreset0:
            return "speed_0.1";
        case HudControl::SpeedPreset1:
            return "speed_0.5";
        case HudControl::SpeedPreset2:
            return "speed_1";
        case HudControl::SpeedPreset3:
            return "speed_2";
        case HudControl::SpeedPreset4:
            return "speed_4";
        case HudControl::Xray:
            return "xray";
        case HudControl::KillerPov:
            return "killer_pov";
        case HudControl::ControlPanelToggle:
            return "control_panel_toggle";
        case HudControl::ControlPanelClose:
            return "control_panel_close";
        case HudControl::Credit:
            return "credit";
        case HudControl::MenuToggle:
            return "menu";
        case HudControl::MenuArea:
            return "menu_area";
        case HudControl::MenuStepKills:
            return "menu_step_kills";
        case HudControl::MenuStepBadShots:
            return "menu_step_bad_shots";
        case HudControl::MenuKillSheet:
            return "menu_kill_sheet";
        default:
            return "none";
    }
}

int HudMarkerAt(const HudMarkerHit* markers, int count, float x, float y) {
    int best = -1;
    float bestDistance = kHudMarkerHitRadius * kHudMarkerHitRadius;
    for (int i = 0; i < count; i++) {
        float dx = markers[i].x - x;
        float dy = markers[i].y - y;
        float distance = dx * dx + dy * dy;
        if (distance <= bestDistance) {
            best = i;
            bestDistance = distance;
        }
    }
    return best;
}

int HudReplayTargetTick(int tick, float seconds, float tickInterval, int totalTicks) {
    long target = (long)tick + std::lround(seconds / HudTickIntervalOrDefault(tickInterval));
    if (totalTicks > 0 && target > totalTicks) {
        target = totalTicks;
    }
    return target < 0 ? 0 : (int)target;
}

HudKeysPanelGeometry HudKeysPanelGeometryFor() {
    HudKeysPanelGeometry g;
    float bottomWidth = 3.f * kActionWidth + 2.f * kKeyGap;
    float middleWidth = 3.f * kLetterWidth + 2.f * kKeyGap;
    float blockLeft = kKeysPadding;
    float middleLeft = blockLeft + (bottomWidth - middleWidth) * 0.5f;
    float mouseLeft = blockLeft + bottomWidth + kMouseGap;
    float top = kKeysPadding;
    float rowStep = kKeyHeight + kKeyGap;

    const float spots[kHudKeyCaps][3] = {
        {middleLeft + kLetterWidth + kKeyGap, top, kLetterWidth},
        {middleLeft, top + rowStep, kLetterWidth},
        {middleLeft + kLetterWidth + kKeyGap, top + rowStep, kLetterWidth},
        {middleLeft + 2.f * (kLetterWidth + kKeyGap), top + rowStep, kLetterWidth},
        {blockLeft, top + 2.f * rowStep, kActionWidth},
        {blockLeft + kActionWidth + kKeyGap, top + 2.f * rowStep, kActionWidth},
        {blockLeft + 2.f * (kActionWidth + kKeyGap), top + 2.f * rowStep, kActionWidth},
        {mouseLeft, top + rowStep, kMouseWidth},
        {mouseLeft + kMouseWidth + kKeyGap, top + rowStep, kMouseWidth},
    };
    for (int i = 0; i < kHudKeyCaps; i++) {
        g.keys[i] = {kHudKeys[i], spots[i][0], spots[i][1], spots[i][2], kKeyHeight};
    }

    g.width = mouseLeft + 2.f * kMouseWidth + kKeyGap + kKeysPadding;
    g.height = top + 3.f * kKeyHeight + 2.f * kKeyGap + kKeysPadding;
    g.keyRadius = kKeyRadius;
    return g;
}

HudRect HudDockedKeysPanel(const HudRect& mainPanel, float width, float height, float gap, float displayWidth,
                           float displayHeight) {
    float x0 = mainPanel.x1 - width;
    float y0 = mainPanel.y1 + gap;
    if (y0 + height > displayHeight && mainPanel.y0 - gap - height >= 0.f) {
        y0 = mainPanel.y0 - gap - height;
    }
    x0 = Clamp(x0, 0.f, displayWidth - width);
    y0 = Clamp(y0, 0.f, displayHeight - height);
    return {x0, y0, x0 + width, y0 + height};
}

float HudDistanceToRect(const HudRect& rect, float x, float y) {
    if (rect.IsEmpty()) {
        return 1e9f;
    }
    float dx = std::max({rect.x0 - x, 0.f, x - rect.x1});
    float dy = std::max({rect.y0 - y, 0.f, y - rect.y1});
    return std::sqrt(dx * dx + dy * dy);
}

bool HudIsCursorNear(bool wasNear, float distance, float scale) {
    return distance <= (wasNear ? kHudControlsLeave : kHudControlsReach) * scale;
}

bool HudIsPanelShown(bool hasPlayer, bool arePlayersUnreadable, bool showsControls, float secondsWithoutPlayer) {
    return hasPlayer || arePlayersUnreadable || showsControls || secondsWithoutPlayer < kHudNoPlayerHoldSeconds;
}

HudRect HudPlacedRect(float fractionX, float fractionY, float width, float height, float displayWidth,
                      float displayHeight, float minTop) {
    float x0 = Clamp(fractionX * displayWidth - width, 0.f, displayWidth - width);
    float y0 = Clamp(fractionY * displayHeight - height * 0.5f, minTop, displayHeight - height);
    return {x0, y0, x0 + width, y0 + height};
}

void HudPlaceOf(const HudRect& rect, float displayWidth, float displayHeight, float* fractionX, float* fractionY) {
    *fractionX = rect.x1 / displayWidth;
    *fractionY = (rect.y0 + rect.y1) * 0.5f / displayHeight;
}

HudHeaderFit HudFitHeader(float fullWidth, float restWidth, float room, float least) {
    HudHeaderFit fit;
    if (fullWidth <= room || room <= 0.f) {
        return fit;
    }
    if (fullWidth * kHudHeaderShrink <= room) {
        fit.scale = room / fullWidth;
        return fit;
    }
    float width = fullWidth;
    if (restWidth > 0.f) {
        fit.hasWeapon = false;
        width = restWidth;
    }
    fit.scale = width <= room ? 1.f : std::max(least, room / width);
    return fit;
}

bool HudIsMarkerClick(float pressX, float pressY, float releaseX, float releaseY) {
    float dx = releaseX - pressX;
    float dy = releaseY - pressY;
    return dx * dx + dy * dy <= kHudMarkerClickSlop * kHudMarkerClickSlop;
}
