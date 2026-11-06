#include "hud_panel_layout.h"

#include <algorithm>
#include <cmath>

#include "hud_panel_model.h"
#include "hud_ticks.h"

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

constexpr float kGraphTop = 106.f;
constexpr float kGraphBottom = 166.f;
constexpr float kLanesTop = 170.f;
constexpr float kLanesBottom = 224.f;
constexpr float kAxisBelowPlot = 12.f;
constexpr float kShotBelowAxis = 6.f;
constexpr float kShotRowHeight = 42.f;

// The buttons panel's row: the replay buttons, then, after a wider gap, the steps with their counter between them:
// ◁ 4/17 ▷. Kills take a wider counter, "KILL 14/183". At the row's right, with the panel's margin round them.
constexpr float kButtonTop = 4.f;
constexpr float kButtonHeight = 20.f;
constexpr float kButtonsMargin = 6.f;
constexpr float kReplayWidth = 40.f;
constexpr float kReplayGap = 4.f;
constexpr float kBadShotGroupGap = 10.f;
constexpr float kBadShotButtonWidth = 22.f;
constexpr float kBadShotCounterWidth = 36.f;
constexpr float kKillCounterWidth = 70.f;
// With the kill line the panel is as wide as the main one at its default: the line needs the room.
constexpr float kKillLinePanelWidth = 360.f;
// The menu's ≡ at the top right, as tall as the buttons; the top line ends this far left of it.
constexpr float kMenuToggleWidth = 22.f;
constexpr float kMenuToggleGap = 6.f;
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

const HudMenuRow kHudMenu[kHudMenuRows] = {
    {HudControl::MenuStepKills, "STEP THROUGH"},
    {HudControl::MenuKillsOfPlayer, "Only this player's kills", true, HudToggle::KillsOfPlayer},
    {HudControl::MenuKillSheet, "Write kill sheet"},
    {HudControl::MenuReplayButtons, "Replay 2 s buttons", true, HudToggle::ReplayButtons},
    {HudControl::MenuKeyLanes, "Key lanes", true, HudToggle::KeyLanes},
    {HudControl::MenuKeysPanel, "Keys panel", true, HudToggle::KeysPanel},
    {HudControl::MenuHitMarks, "Hit marks", true, HudToggle::HitMarks},
    {HudControl::MenuPunch, "Punch line and strip", true, HudToggle::Punch},
    {HudControl::MenuShotDetails, "Shot details line", true, HudToggle::ShotDetails},
};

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

float HudClampGraphSeconds(float seconds) {
    if (!(seconds >= kHudGraphMinSeconds)) {  // NaN too
        return kHudGraphMinSeconds;
    }
    return seconds > kHudGraphMaxSeconds ? kHudGraphMaxSeconds : seconds;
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

HudPanelGeometry HudPanelLayoutFor(const HudPanelOptions& options) {
    HudPanelGeometry g;
    float interval = HudTickIntervalOrDefault(options.tickInterval);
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

    g.menuToggle = {g.right - kMenuToggleWidth, kButtonTop, g.right, kButtonTop + kButtonHeight};
    g.headerRight = g.menuToggle.x0 - kMenuToggleGap;

    if (options.isMenuOpen) {
        float top = g.menuToggle.y1 + kMenuTopGap;
        g.menu = {g.right - kMenuWidth, top, g.right, top + 2.f * kMenuPadding + kHudMenuRows * kMenuRowHeight};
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
    if (options.showsReplayButtons) {
        g.replayForward = {x - kReplayWidth, kButtonTop, x, bottom};
        g.replayBack = {g.replayForward.x0 - kReplayGap - kReplayWidth, kButtonTop, g.replayForward.x0 - kReplayGap,
                        bottom};
    }

    if (hasKillLine) {
        g.killLineHeight = kHudKillLineHeight;
        g.killLine = {0.f, -kHudKillLineHeight, g.width, 0.f};
        float viewTop = -kHudKillLineHeight + (kHudKillLineHeight - kViewHeight) * 0.5f;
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
                return kHudMenu[i].control;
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
        case HudControl::MenuKillsOfPlayer:
            return "menu_kills_of_player";
        case HudControl::MenuKillSheet:
            return "menu_kill_sheet";
        case HudControl::MenuReplayButtons:
            return "menu_replay_buttons";
        case HudControl::MenuKeyLanes:
            return "menu_key_lanes";
        case HudControl::MenuKeysPanel:
            return "menu_keys_panel";
        case HudControl::MenuHitMarks:
            return "menu_hit_marks";
        case HudControl::MenuPunch:
            return "menu_punch";
        case HudControl::MenuShotDetails:
            return "menu_shot_details";
        default:
            return "none";
    }
}

int HudMenuRowOf(HudControl control) {
    if (control == HudControl::MenuStepBadShots) {
        return 0;
    }
    for (int i = 0; i < kHudMenuRows; i++) {
        if (kHudMenu[i].control == control) {
            return i;
        }
    }
    return -1;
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
