#include "hud_panel_layout.h"

#include <algorithm>
#include <cmath>

#include "hud_speed_history.h"
#include "hud_ticks.h"

// The original panel: 360 wide, the lane labels left of the plot, 128 ticks at 64 ticks a second across 298 units.
// A longer window adds width at that same rate, so a second takes the same room at any length.
constexpr float kBaseWidth = 360.f;
constexpr float kLeftGutter = 56.f;
constexpr float kRightMargin = 6.f;
constexpr float kBasePlotWidth = kBaseWidth - kLeftGutter - kRightMargin;
constexpr float kUnitsPerSecond = kBasePlotWidth / (127.f / 64.f);

// Top to bottom, every part shown: the top line (baseline 14), the readout from 20 (the state word's baseline 40, the
// distance's 61, the speed's 62), the speed bar at 82, the graph 106 to 166, the lanes 170 to 224, the time axis'
// baseline at 236, the shot row from 242 (its lines' baselines 259 and 276), the bottom at 284.
constexpr float kHeaderBaseline = 14.f;
constexpr float kHeaderHeight = 20.f;
// The readout with the speed or TAGGED: two lines, the speed beside both. From its top.
constexpr float kWordBelowTop = 20.f;
constexpr float kDistanceBelowTop = 41.f;
constexpr float kNumberBelowTop = 42.f;
constexpr float kReadoutHeight = 62.f;
// The distance alone: one line.
constexpr float kDistanceLineHeight = 41.f;
// The bar's limit mark stands this far above it.
constexpr float kBarMarkAbove = 4.f;
// From the bar's top to the graph's: the limit's number sits under the bar.
constexpr float kBarToGraph = 24.f;
constexpr float kGraphHeight = 60.f;
constexpr float kLanesGap = 4.f;
constexpr float kLanesHeight = 54.f;
constexpr float kAxisBelowPlot = 12.f;
constexpr float kShotBelowAxis = 6.f;
// Without the axis, the shot row starts this far under the graph or the lanes.
constexpr float kShotBelowPlot = 6.f;
constexpr float kShotLineHeight = 17.f;
// Under the shot row's last line: the descenders, and the punch strip at the very bottom.
constexpr float kShotRowFoot = 8.f;
// INFO, the shot row's toggle (hud_shot_info): this far under the graph or the lanes, as tall as the KEYS toggle, and
// the panel's least room under it.
constexpr float kInfoToggleBelowPlot = 2.f;
constexpr float kInfoToggleHeight = 14.f;
constexpr float kInfoToggleFoot = 2.f;
// Readout text's cap heights, for where it starts: the speed's 60 and the 13 of "U/S" and the distance's 14.
constexpr float kSmallCapHeight = 10.f;
// Without the top line, the readout starts this near the panel's top, but nothing at the right above
// kMenuToggleClear: the ≡ is there while the cursor is out.
constexpr float kLeastReadoutTop = 4.f;

// The buttons panel's row: the replay buttons, then, after a wider gap, the steps with their counter between them:
// ◁ 4/17 ▷. Kills take a wider counter, "KILL 14/183". At the row's right, with the panel's margin round them.
constexpr float kButtonTop = 4.f;
constexpr float kButtonHeight = 20.f;
constexpr float kButtonsMargin = 6.f;
constexpr float kReplayWidth = 40.f;
constexpr float kReplayGap = 4.f;  // between back and forward, and between the replay rows
constexpr float kBadShotGroupGap = 10.f;
constexpr float kBadShotButtonWidth = 22.f;
constexpr float kBadShotCounterWidth = 36.f;
constexpr float kKillCounterWidth = 70.f;
// With the kill line the panel is as wide as the main one at its default: the line needs the room.
constexpr float kKillLinePanelWidth = 360.f;
// The menu's ≡ at the top right, as tall as the buttons; the top line ends this far left of it.
constexpr float kMenuToggleWidth = 22.f;
constexpr float kMenuToggleGap = 6.f;
// Text at the panel's right starts below this without the top line.
constexpr float kMenuToggleClear = kButtonTop + kButtonHeight + 3.f;
// The open menu: under the ≡, right-aligned with the panel's content, one row per setting.
constexpr float kMenuWidth = 196.f;
constexpr float kMenuTopGap = 2.f;
constexpr float kMenuPadding = 4.f;
constexpr float kMenuRowHeight = 19.f;
// The first row's two choices: the label on the left, then KILLS and BAD SHOTS.
constexpr float kMenuStepKillsWidth = 44.f;
constexpr float kMenuStepBadShotsWidth = 70.f;
// The kill line's two views, at its right.
constexpr float kViewWidth = 42.f;
constexpr float kViewHeight = 16.f;
constexpr float kViewGap = 4.f;

// The keys panel: caps about the size of CS2's key prompts, letters square-ish and the action keys half as wide again,
// like the keys under the hand. The padding leaves room for the caps' shadow and the hover outline.
constexpr float kKeyHeight = 26.f;
constexpr float kKeyGap = 4.f;
constexpr float kLetterWidth = 30.f;
constexpr float kActionWidth = 46.f;
constexpr float kMouseWidth = 24.f;
constexpr float kMouseGap = 10.f;
constexpr float kKeyRadius = 4.f;
constexpr float kKeysPadding = 6.f;

static float Clamp(float value, float low, float high) {
    // A panel bigger than the display keeps its top left on it.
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
    if (!(zoom >= 1.f)) {  // NaN too
        return 1.f;
    }
    float most = HudGraphMaxZoom(windowTicks, tickInterval);
    return zoom > most ? most : zoom;
}

float HudWheelGraphZoom(float zoom, float notches, int windowTicks, float tickInterval) {
    float from = HudClampGraphZoom(zoom, windowTicks, tickInterval);
    return HudClampGraphZoom(from * std::pow(kHudGraphZoomStep, notches), windowTicks, tickInterval);
}

// The ease's time constant: 90% of the way in 0.14 s.
constexpr float kZoomEaseSeconds = 0.06f;

float HudEaseGraphZoom(float shown, float target, float seconds) {
    if (!(shown >= 1.f) || !(target >= 1.f) || !(seconds > 0.f)) {
        return target >= 1.f ? target : 1.f;
    }
    float from = std::log(shown);
    float to = std::log(target);
    float eased = to + (from - to) * std::exp(-seconds / kZoomEaseSeconds);
    // Within a thousandth: there, so it stops moving.
    return std::fabs(eased - to) < 0.001f ? target : std::exp(eased);
}

float HudGraphGridSeconds(float zoom) {
    constexpr float kSteps[] = {0.025f, 0.05f, 0.1f, 0.25f, 0.5f};
    float unitsPerSecond = kUnitsPerSecond * (zoom > 1.f ? zoom : 1.f);
    for (float step : kSteps) {
        if (step * unitsPerSecond >= kHudGraphGridLeastUnits) {
            return step;
        }
    }
    return 1.f;
}

HudPanelGeometry HudPanelLayoutFor(const HudPanelOptions& options) {
    HudPanelGeometry g;
    float interval = HudTickIntervalOrDefault(options.tickInterval);
    g.windowTicks = HudGraphWindowTicks(options.graphSeconds, interval);
    g.windowSeconds = g.windowTicks * interval;
    g.tickStep = interval * kUnitsPerSecond;
    g.zoom = HudClampGraphZoom(options.zoom, g.windowTicks, interval);
    g.shownSteps = (float)(g.windowTicks - 1) / g.zoom;
    // The oldest whole step, the part of one before it, and the newest tick's slide in slow motion.
    int shown = (int)std::ceil(g.shownSteps - 0.001f) + 2;
    g.shownTicks = shown < g.windowTicks ? shown : g.windowTicks;
    float plotWidth = (g.windowTicks - 1) * g.tickStep;
    // Never narrower than the original panel: at other tick rates the 2 seconds come out a hair different.
    g.width = kLeftGutter + plotWidth + kRightMargin;
    g.width = g.width < kBaseWidth - 0.5f ? kBaseWidth : g.width;
    g.right = g.width - kRightMargin;
    g.plotLeft = g.right - plotWidth;
    g.barLeft = g.right - kBasePlotWidth;

    // The readout: two lines with the speed or TAGGED, else the distance alone, else nothing; the bar under it. What
    // starts highest at the panel's right: "U/S" beside the speed, the distance, or the bar (its limit mark stands up
    // a third of the way along, far from the ≡).
    bool isTwoLines = options.showsSpeed || options.showsTagged;
    bool isDistanceLine = !isTwoLines && options.showsDistance;
    float readoutHeight = isTwoLines ? kReadoutHeight : (isDistanceLine ? kDistanceLineHeight : kBarMarkAbove);
    float rightStart = 0.f;
    if (options.showsSpeed) {
        rightStart = kNumberBelowTop - kSmallCapHeight;
    } else if (isTwoLines) {
        rightStart = options.showsDistance ? kDistanceBelowTop - kSmallCapHeight : readoutHeight;
    } else if (isDistanceLine) {
        rightStart = kWordBelowTop - kSmallCapHeight;
    } else {
        rightStart = readoutHeight;
    }
    // Under the top line; without it, as high as the ≡ leaves room for, never lower than under the top line.
    float readoutTop = kHeaderHeight;
    if (!options.showsHeader) {
        readoutTop = std::min(kHeaderHeight, std::max(kLeastReadoutTop, kMenuToggleClear - rightStart));
    }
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
    g.hasAxis = options.showsAxis;
    g.axisBaseline = g.plotBottom + kAxisBelowPlot;
    g.shotTop = g.hasAxis ? g.axisBaseline + kShotBelowAxis : g.plotBottom + kShotBelowPlot;
    // The shot row's lines, the verdict first; with neither, the strip alone, or no row. Folded (hud_shot_info), none.
    g.hasShotInfo = options.showsShotInfo;
    bool showsVerdict = g.hasShotInfo && options.showsVerdict;
    bool showsShotLine = g.hasShotInfo && options.showsShotLine;
    float lines = (showsVerdict ? 1.f : 0.f) + (showsShotLine ? 1.f : 0.f);
    g.verdictBaseline = g.shotTop + kShotLineHeight;
    g.shotLineBaseline = g.shotTop + (showsVerdict ? 2.f : 1.f) * kShotLineHeight;
    bool hasShotRow = lines > 0.f || (g.hasShotInfo && options.showsPunchStrip);
    g.height = g.shotTop + (hasShotRow ? lines * kShotLineHeight + kShotRowFoot : 0.f);
    // INFO, in the gutter just under the graph or the lanes, left of the time axis: the panel keeps room for it.
    g.infoToggle = {g.plotLeft - 40.f, g.plotBottom + kInfoToggleBelowPlot, g.plotLeft - 4.f,
                    g.plotBottom + kInfoToggleBelowPlot + kInfoToggleHeight};
    g.height = std::max(g.height, g.infoToggle.y1 + kInfoToggleFoot);

    g.menuToggle = {g.right - kMenuToggleWidth, kButtonTop, g.right, kButtonTop + kButtonHeight};
    g.headerRight = g.menuToggle.x0 - kMenuToggleGap;

    if (options.isMenuOpen) {
        float height = 2.f * kMenuPadding + kHudMenuRows * kMenuRowHeight;
        float top = options.hasMenuTop ? options.menuTop : g.menuToggle.y1 + kMenuTopGap;
        // Up when it would leave the display; its top stays on it.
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

    // Over the lane labels, in the gutter left of the graph's bottom.
    g.lanesToggle = {g.plotLeft - 40.f, g.graphBottom - 13.f, g.plotLeft - 4.f, g.graphBottom + 1.f};
    // The panel's left edge, along the graph and the lanes.
    g.resizeHandle = {0.f, g.graphTop, 14.f, g.plotBottom};
    g.graphArea = {g.plotLeft, g.graphTop, g.right, (g.hasAxis ? g.axisBaseline : g.plotBottom) + 3.f};
    return g;
}

HudButtonsPanelGeometry HudButtonsPanelLayoutFor(const HudButtonsPanelOptions& options) {
    HudButtonsPanelGeometry g;
    bool hasKillLine = options.hasKillLine && options.showsSteps;
    float content = 0.f;
    if (options.showsReplayButtons) {
        content += 2.f * kReplayWidth + kReplayGap;
    }
    float counterWidth = options.isKillSteps ? kKillCounterWidth : kBadShotCounterWidth;
    if (options.showsSteps) {
        content += (content > 0.f ? kBadShotGroupGap : 0.f) + 2.f * kBadShotButtonWidth + counterWidth;
    }
    if (content <= 0.f) {
        return g;
    }
    g.width = content + 2.f * kButtonsMargin;
    if (hasKillLine && g.width < kKillLinePanelWidth) {
        g.width = kKillLinePanelWidth;
    }
    g.rowHeight = 2.f * kButtonTop + kButtonHeight;

    // From the right: ▷, the counter, ◁, then the replay buttons.
    float bottom = kButtonTop + kButtonHeight;
    float x = g.width - kButtonsMargin;
    if (options.showsSteps) {
        g.nextBadShot = {x - kBadShotButtonWidth, kButtonTop, x, bottom};
        g.badShotCounter = {g.nextBadShot.x0 - counterWidth, kButtonTop, g.nextBadShot.x0, bottom};
        g.previousBadShot = {g.badShotCounter.x0 - kBadShotButtonWidth, kButtonTop, g.badShotCounter.x0, bottom};
        x = g.previousBadShot.x0 - kBadShotGroupGap;
    }
    // The 2 s pair in the row, the 5 and 10 s pairs stacked above it in the same columns: back left, forward right.
    if (options.showsReplayButtons) {
        for (int row = 0; row < kHudReplayRows; row++) {
            float top = kButtonTop - row * (kButtonHeight + kReplayGap);
            g.replayForward[row] = {x - kReplayWidth, top, x, top + kButtonHeight};
            g.replayBack[row] = {x - 2.f * kReplayWidth - kReplayGap, top, x - kReplayWidth - kReplayGap,
                                 top + kButtonHeight};
        }
        g.replayRowsHeight = (kHudReplayRows - 1) * (kButtonHeight + kReplayGap);
    }

    if (hasKillLine) {
        g.killLineHeight = kHudKillLineHeight;
        float lineTop = -g.replayRowsHeight - kHudKillLineHeight;
        g.killLine = {0.f, lineTop, g.width, -g.replayRowsHeight};
        float viewTop = lineTop + (kHudKillLineHeight - kViewHeight) * 0.5f;
        float right = g.width - kButtonsMargin;
        g.victimView = {right - kViewWidth, viewTop, right, viewTop + kViewHeight};
        g.killerView = {g.victimView.x0 - kViewGap - kViewWidth, viewTop, g.victimView.x0 - kViewGap,
                        viewTop + kViewHeight};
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
    if (geometry.previousBadShot.Contains(x, y)) {
        return HudControl::PreviousBadShot;
    }
    if (geometry.nextBadShot.Contains(x, y)) {
        return HudControl::NextBadShot;
    }
    return HudControl::None;
}

HudRect HudDockedButtonsRow(const HudRect& mainPanel, float width, float rowHeight, float lineHeight, float gap,
                            float displayWidth, float displayHeight) {
    float x0 = Clamp(mainPanel.x1 - width, 0.f, displayWidth - width);
    // At the screen's top it overlaps the main panel rather than leave the screen.
    float y0 = Clamp(mainPanel.y0 - gap - rowHeight, lineHeight, displayHeight - rowHeight);
    return {x0, y0, x0 + width, y0 + rowHeight};
}

bool HudIsNearDock(float rowRight, float rowTop, float dockedRight, float dockedTop, float scale) {
    float reach = kHudDockSnap * scale;
    return std::fabs(rowRight - dockedRight) <= reach && std::fabs(rowTop - dockedTop) <= reach;
}

HudControl HudControlAt(const HudPanelGeometry& geometry, float x, float y) {
    // The open menu is drawn over the rest.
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
        case HudControl::PreviousBadShot:
            return "previous_bad_shot";
        case HudControl::NextBadShot:
            return "next_bad_shot";
        case HudControl::ShotMarker:
            return "shot_marker";
        case HudControl::KillerView:
            return "killer_view";
        case HudControl::VictimView:
            return "victim_view";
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
        // Later ones are newer and drawn on top: they win a tie.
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

HudKeysPanelGeometry HudKeysPanelLayoutFor() {
    HudKeysPanelGeometry g;
    // From the left: the three rows, the bottom one widest, the middle one centred over it; a gap; the mouse buttons.
    float bottomWidth = 3.f * kActionWidth + 2.f * kKeyGap;
    float middleWidth = 3.f * kLetterWidth + 2.f * kKeyGap;
    float blockLeft = kKeysPadding;
    float middleLeft = blockLeft + (bottomWidth - middleWidth) * 0.5f;
    float mouseLeft = blockLeft + bottomWidth + kMouseGap;
    float top = kKeysPadding;
    float rowStep = kKeyHeight + kKeyGap;

    // By kHudKeys: x, y, width.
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
