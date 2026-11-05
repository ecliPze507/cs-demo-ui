#include "hud_panel_layout.h"

#include <algorithm>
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

// The replay buttons: top left, over the graph's left edge, so a stretched graph takes them along to the corner.
constexpr float kReplayTop = 4.f;
constexpr float kReplayWidth = 40.f;
constexpr float kReplayHeight = 20.f;
constexpr float kReplayGap = 4.f;
// Then, after a wider gap, the bad-shot buttons with their counter between them: ◁ 4/17 ▷.
constexpr float kBadShotGroupGap = 10.f;
constexpr float kBadShotButtonWidth = 22.f;
constexpr float kBadShotCounterWidth = 36.f;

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
    g.height = g.shotTop + kShotRowHeight;

    float replayLeft = g.plotLeft;
    g.replayBack = {replayLeft, kReplayTop, replayLeft + kReplayWidth, kReplayTop + kReplayHeight};
    float forwardLeft = replayLeft + kReplayWidth + kReplayGap;
    g.replayForward = {forwardLeft, kReplayTop, forwardLeft + kReplayWidth, kReplayTop + kReplayHeight};
    float previousLeft = forwardLeft + kReplayWidth + kBadShotGroupGap;
    g.previousBadShot = {previousLeft, kReplayTop, previousLeft + kBadShotButtonWidth, kReplayTop + kReplayHeight};
    float counterLeft = g.previousBadShot.x1;
    g.badShotCounter = {counterLeft, kReplayTop, counterLeft + kBadShotCounterWidth, kReplayTop + kReplayHeight};
    float nextLeft = g.badShotCounter.x1;
    g.nextBadShot = {nextLeft, kReplayTop, nextLeft + kBadShotButtonWidth, kReplayTop + kReplayHeight};
    g.headerLeft = g.nextBadShot.x1 + kBadShotGroupGap;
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
    if (geometry.previousBadShot.Contains(x, y)) {
        return HudControl::PreviousBadShot;
    }
    if (geometry.nextBadShot.Contains(x, y)) {
        return HudControl::NextBadShot;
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
        case HudControl::PreviousBadShot:
            return "previous_bad_shot";
        case HudControl::NextBadShot:
            return "next_bad_shot";
        case HudControl::ShotMarker:
            return "shot_marker";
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
    long target = (long)tick + std::lround(seconds / SafeInterval(tickInterval));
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

    HudKeyCap* keys = g.keys;
    int i = 0;
    keys[i++] = {"W", kButtonForward, false, middleLeft + kLetterWidth + kKeyGap, top, kLetterWidth, kKeyHeight};
    keys[i++] = {"A", kButtonMoveLeft, false, middleLeft, top + rowStep, kLetterWidth, kKeyHeight};
    keys[i++] = {"S", kButtonBack, false, middleLeft + kLetterWidth + kKeyGap, top + rowStep, kLetterWidth, kKeyHeight};
    keys[i++] = {"D",           kButtonMoveRight, false,     middleLeft + 2.f * (kLetterWidth + kKeyGap),
                 top + rowStep, kLetterWidth,     kKeyHeight};
    keys[i++] = {"WALK", kButtonSpeed, false, blockLeft, top + 2.f * rowStep, kActionWidth, kKeyHeight};
    keys[i++] = {"DUCK",       kButtonDuck, false, blockLeft + kActionWidth + kKeyGap, top + 2.f * rowStep,
                 kActionWidth, kKeyHeight};
    keys[i++] = {"JUMP",       kButtonJump, false, blockLeft + 2.f * (kActionWidth + kKeyGap), top + 2.f * rowStep,
                 kActionWidth, kKeyHeight};
    keys[i++] = {"L", kButtonAttack, true, mouseLeft, top + rowStep, kMouseWidth, kKeyHeight};
    keys[i++] = {"R", kButtonAttack2, true, mouseLeft + kMouseWidth + kKeyGap, top + rowStep, kMouseWidth, kKeyHeight};

    g.width = mouseLeft + 2.f * kMouseWidth + kKeyGap + kKeysPadding;
    g.height = top + 3.f * kKeyHeight + 2.f * kKeyGap + kKeysPadding;
    g.keyRadius = kKeyRadius;
    return g;
}

static float Clamp(float value, float low, float high) {
    // A panel bigger than the display keeps its top left on it.
    return value > high ? (high > low ? high : low) : (value < low ? low : value);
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

HudHeaderFit HudFitHeader(float fullWidth, float restWidth, float room) {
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
    fit.scale = width <= room ? 1.f : std::max(kHudHeaderLeast, room / width);
    return fit;
}

bool HudIsMarkerClick(float pressX, float pressY, float releaseX, float releaseY) {
    float dx = releaseX - pressX;
    float dy = releaseY - pressY;
    return dx * dx + dy * dy <= kHudMarkerClickSlop * kHudMarkerClickSlop;
}
