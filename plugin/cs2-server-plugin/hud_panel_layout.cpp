#include "hud_panel_layout.h"

#include <cmath>

#include "hud_panel_model.h"

// InputBitMask_t values, as in ui/buttons_panel.cpp.
constexpr uint64_t kButtonAttack = 0x1;
constexpr uint64_t kButtonJump = 0x2;
constexpr uint64_t kButtonDuck = 0x4;
constexpr uint64_t kButtonForward = 0x8;
constexpr uint64_t kButtonBack = 0x10;
constexpr uint64_t kButtonMoveLeft = 0x200;
constexpr uint64_t kButtonMoveRight = 0x400;
constexpr uint64_t kButtonAttack2 = 0x800;
constexpr uint64_t kButtonSpeed = 0x10000;

// The original panel: 360 wide, the lane labels left of the plot, 128 ticks at 64 ticks a second across 298 units.
// A longer window adds width at that same rate, so a second takes the same room at any length.
constexpr float kBaseWidth = 360.f;
constexpr float kLeftGutter = 56.f;
constexpr float kRightMargin = 6.f;
constexpr float kBasePlotWidth = kBaseWidth - kLeftGutter - kRightMargin;
constexpr float kUnitsPerSecond = kBasePlotWidth / (127.f / 64.f);
constexpr float kDefaultTickInterval = 1.f / 64.f;

constexpr float kGraphTop = 106.f;
constexpr float kGraphBottom = 166.f;
constexpr float kLanesTop = 170.f;
constexpr float kLanesBottom = 224.f;
constexpr float kAxisBelowPlot = 12.f;
constexpr float kShotBelowAxis = 6.f;
constexpr float kShotRowHeight = 42.f;
constexpr float kKeyboardBelowShot = 46.f;
constexpr float kBottomMargin = 5.f;

// The replay buttons: top left, over the graph's left edge, so a stretched graph takes them along to the corner.
constexpr float kReplayTop = 4.f;
constexpr float kReplayWidth = 40.f;
constexpr float kReplayHeight = 20.f;
constexpr float kReplayGap = 4.f;

// The keyboard cluster.
constexpr float kKeyHeight = 20.f;
constexpr float kKeyGap = 3.f;
constexpr float kLetterWidth = 28.f;
constexpr float kActionWidth = 42.f;
constexpr float kMouseWidth = 22.f;
constexpr float kMouseGap = 10.f;

static float SafeInterval(float tickInterval) {
    return tickInterval > 0.f && tickInterval < 1.f ? tickInterval : kDefaultTickInterval;
}

float HudClampGraphSeconds(float seconds) {
    if (!(seconds >= kHudGraphMinSeconds)) {  // NaN too
        return kHudGraphMinSeconds;
    }
    return seconds > kHudGraphMaxSeconds ? kHudGraphMaxSeconds : seconds;
}

int HudGraphWindowTicks(float seconds, float tickInterval) {
    long ticks = std::lround(HudClampGraphSeconds(seconds) / SafeInterval(tickInterval));
    if (ticks < 2) {
        return 2;
    }
    return ticks > kHudHistoryTicks ? kHudHistoryTicks : (int)ticks;
}

float HudGraphSecondsForWidth(float width, float tickInterval) {
    float plotWidth = width - kLeftGutter - kRightMargin;
    return HudClampGraphSeconds(plotWidth / kUnitsPerSecond + SafeInterval(tickInterval));
}

HudPanelGeometry HudPanelLayoutFor(const HudPanelOptions& options) {
    HudPanelGeometry g;
    float interval = SafeInterval(options.tickInterval);
    g.windowTicks = HudGraphWindowTicks(options.graphSeconds, interval);
    g.windowSeconds = g.windowTicks * interval;
    g.tickStep = interval * kUnitsPerSecond;
    float plotWidth = (g.windowTicks - 1) * g.tickStep;
    // Never narrower than the original panel: at other tick rates the 2 seconds come out a hair different.
    g.width = kLeftGutter + plotWidth + kRightMargin;
    g.width = g.width < kBaseWidth - 0.5f ? kBaseWidth : g.width;
    g.right = g.width - kRightMargin;
    g.plotLeft = g.right - plotWidth;
    g.barLeft = g.right - kBasePlotWidth;

    g.graphTop = kGraphTop;
    g.graphBottom = kGraphBottom;
    g.hasLanes = options.showsLanes;
    g.lanesTop = g.hasLanes ? kLanesTop : kGraphBottom;
    g.lanesBottom = g.hasLanes ? kLanesBottom : kGraphBottom;
    g.plotBottom = g.lanesBottom;
    g.axisBaseline = g.plotBottom + kAxisBelowPlot;
    g.shotTop = g.axisBaseline + kShotBelowAxis;
    g.hasKeyboard = options.showsKeyboard;
    g.keyboardTop = g.shotTop + kKeyboardBelowShot;
    g.height = g.hasKeyboard ? g.keyboardTop + HudKeyboardClusterHeight() + kBottomMargin : g.shotTop + kShotRowHeight;

    float replayLeft = g.plotLeft;
    g.replayBack = {replayLeft, kReplayTop, replayLeft + kReplayWidth, kReplayTop + kReplayHeight};
    float forwardLeft = replayLeft + kReplayWidth + kReplayGap;
    g.replayForward = {forwardLeft, kReplayTop, forwardLeft + kReplayWidth, kReplayTop + kReplayHeight};
    // Over the lane labels, in the gutter left of the graph's bottom.
    g.lanesToggle = {g.plotLeft - 40.f, g.graphBottom - 13.f, g.plotLeft - 4.f, g.graphBottom + 1.f};
    // The panel's left edge, along the graph and the lanes.
    g.resizeHandle = {0.f, g.graphTop, 14.f, g.plotBottom};
    return g;
}

HudControl HudControlAt(const HudPanelGeometry& geometry, float x, float y) {
    if (geometry.replayBack.Contains(x, y)) {
        return HudControl::ReplayBack;
    }
    if (geometry.replayForward.Contains(x, y)) {
        return HudControl::ReplayForward;
    }
    if (geometry.lanesToggle.Contains(x, y)) {
        return HudControl::LanesToggle;
    }
    if (geometry.resizeHandle.Contains(x, y)) {
        return HudControl::GraphResize;
    }
    return HudControl::None;
}

const char* HudControlName(HudControl control) {
    switch (control) {
        case HudControl::ReplayBack:
            return "replay_back";
        case HudControl::ReplayForward:
            return "replay_forward";
        case HudControl::LanesToggle:
            return "lanes_toggle";
        case HudControl::GraphResize:
            return "graph_resize";
        default:
            return "none";
    }
}

int HudReplayTargetTick(int tick, float seconds, float tickInterval, int totalTicks) {
    long target = (long)tick + std::lround(seconds / SafeInterval(tickInterval));
    if (totalTicks > 0 && target > totalTicks) {
        target = totalTicks;
    }
    return target < 0 ? 0 : (int)target;
}

float HudKeyboardCluster(HudKeyCap keys[kHudKeyCaps]) {
    // From the right: the mouse buttons, a gap, then the three rows, the bottom one widest.
    float mouseLeft = -(2.f * kMouseWidth + kKeyGap);
    float blockRight = mouseLeft - kMouseGap;
    float bottomWidth = 3.f * kActionWidth + 2.f * kKeyGap;
    float blockLeft = blockRight - bottomWidth;
    float middleWidth = 3.f * kLetterWidth + 2.f * kKeyGap;
    float middleLeft = blockLeft + (bottomWidth - middleWidth) * 0.5f;
    float rowStep = kKeyHeight + kKeyGap;

    int i = 0;
    keys[i++] = {"W", kButtonForward, false, middleLeft + kLetterWidth + kKeyGap, 0.f, kLetterWidth, kKeyHeight};
    keys[i++] = {"A", kButtonMoveLeft, false, middleLeft, rowStep, kLetterWidth, kKeyHeight};
    keys[i++] = {"S", kButtonBack, false, middleLeft + kLetterWidth + kKeyGap, rowStep, kLetterWidth, kKeyHeight};
    keys[i++] = {"D", kButtonMoveRight, false, middleLeft + 2.f * (kLetterWidth + kKeyGap), rowStep, kLetterWidth,
                 kKeyHeight};
    keys[i++] = {"WALK", kButtonSpeed, false, blockLeft, 2.f * rowStep, kActionWidth, kKeyHeight};
    keys[i++] = {"DUCK", kButtonDuck, false, blockLeft + kActionWidth + kKeyGap, 2.f * rowStep, kActionWidth,
                 kKeyHeight};
    keys[i++] = {"JUMP", kButtonJump, false, blockLeft + 2.f * (kActionWidth + kKeyGap), 2.f * rowStep, kActionWidth,
                 kKeyHeight};
    keys[i++] = {"L", kButtonAttack, true, mouseLeft, rowStep, kMouseWidth, kKeyHeight};
    keys[i++] = {"R", kButtonAttack2, true, mouseLeft + kMouseWidth + kKeyGap, rowStep, kMouseWidth, kKeyHeight};
    return -blockLeft;
}

float HudKeyboardClusterHeight() { return 3.f * kKeyHeight + 2.f * kKeyGap; }
