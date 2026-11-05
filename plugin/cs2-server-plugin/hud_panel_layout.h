#pragma once

#include <cstdint>

// Where the panel's parts go and which control a point is on, as plain data: no ImGui, so it is unit-tested without
// CS2. Coordinates are 1080p units from the panel's top left; the panel scales them to the screen.
//
// Tester changelog v1 (5 Nov 2026): the graph can be stretched to show more time (drag the panel's left edge), the
// keyboard is a W / A S D / WALK DUCK JUMP cluster with the mouse buttons beside it, the key lanes can be collapsed,
// and two buttons replay or skip 2 seconds. Tester changelog v2 (5 Nov 2026): the keyboard is a panel of its own, moved
// apart from the main one (HudKeysPanelLayoutFor, HudDockedKeysPanel).

// The graph's time window. The default is the panel's original 2 seconds; the drag stops at the longest.
constexpr float kHudGraphMinSeconds = 2.f;
constexpr float kHudGraphMaxSeconds = 10.f;
// How far the replay buttons jump.
constexpr float kHudReplaySeconds = 2.f;

struct HudRect {
    float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;

    bool IsEmpty() const { return x1 <= x0 || y1 <= y0; }
    bool Contains(float x, float y) const { return !IsEmpty() && x >= x0 && x <= x1 && y >= y0 && y <= y1; }
};

// What the mouse can press on the panel. Anywhere else moves the panel.
enum class HudControl : uint8_t {
    None,
    ReplayBack,       // back 2 s, then play
    ReplayForward,    // forward 2 s, then play
    LanesToggle,      // show or hide the key lanes under the graph
    GraphResize,      // the left edge: drag to stretch the graph
    PreviousBadShot,  // ◁: the previous bad shot (hud_shot_index.h), played into and paused after
    NextBadShot,      // ▷: the next one
    ShotMarker,       // a shot on the graph: that shot, played into and paused after
};

struct HudPanelOptions {
    float graphSeconds = kHudGraphMinSeconds;
    float tickInterval = 1.f / 64.f;
    bool showsLanes = true;
};

struct HudPanelGeometry {
    float width = 0.f;
    float height = 0.f;
    float right = 0.f;          // the edge every right-aligned line ends at
    float plotLeft = 0.f;       // where the graph, the lanes and the time axis start
    float barLeft = 0.f;        // the speed bar keeps its original length at the right
    int windowTicks = 0;        // ticks across the graph, newest at the right edge
    float windowSeconds = 0.f;  // windowTicks in seconds: 2 by default
    float tickStep = 0.f;       // between two ticks on the graph
    float graphTop = 0.f;
    float graphBottom = 0.f;
    bool hasLanes = false;
    float lanesTop = 0.f;
    float lanesBottom = 0.f;
    float plotBottom = 0.f;  // the lanes' bottom, or the graph's when they're hidden
    float axisBaseline = 0.f;
    float shotTop = 0.f;
    HudRect replayBack;
    HudRect replayForward;
    HudRect previousBadShot;
    HudRect badShotCounter;  // "4/17" between the two, not a button
    HudRect nextBadShot;
    HudRect lanesToggle;
    HudRect resizeHandle;
    float headerLeft = 0.f;  // while the controls are shown, the top line starts here, right of them
};

// The panel's top line in the room it has (HudPanelGeometry::headerLeft to right while the controls are shown). Given
// its width at full size with the weapon name and without it (restWidth: what follows the name; 0 when there's
// nothing to leave out), whether to keep the name and how much to shrink it (1: full size). A little shrinking first;
// then the name goes, as CS2's own HUD shows the weapon; then more shrinking. In game, 5 Nov 2026: beside ◁ 4/17 ▷,
// "AWP · limit ? · scope off · hits off" ran under ▷.
struct HudHeaderFit {
    bool hasWeapon = true;
    float scale = 1.f;
};
constexpr float kHudHeaderShrink = 0.85f;  // before the weapon name goes
constexpr float kHudHeaderLeast = 0.7f;    // never smaller
HudHeaderFit HudFitHeader(float fullWidth, float restWidth, float room);

// The panel's layout for these settings.
HudPanelGeometry HudPanelLayoutFor(const HudPanelOptions& options);

// The graph's window, clamped to kHudGraphMinSeconds..kHudGraphMaxSeconds. Not a number counts as the minimum.
float HudClampGraphSeconds(float seconds);
// Ticks across a graph of this many seconds: at least 2, at most what the history keeps (kHudHistoryTicks).
int HudGraphWindowTicks(float seconds, float tickInterval);
// Dragging the left edge: the graph seconds that make the panel this wide (1080p units), clamped.
float HudGraphSecondsForWidth(float width, float tickInterval);

// Which control is at this point (panel units). Controls only, None elsewhere, even inside the panel.
HudControl HudControlAt(const HudPanelGeometry& geometry, float x, float y);
// "replay_back" and so on, for the logs.
const char* HudControlName(HudControl control);

// The replay buttons: the tick to seek to, seconds from this one (negative: back), kept within the demo (0 to the last
// tick, when known: totalTicks > 0).
int HudReplayTargetTick(int tick, float seconds, float tickInterval, int totalTicks);

// A shot drawn on the graph, where a click replays it: its centre in panel units and its demo tick.
struct HudMarkerHit {
    float x = 0.f;
    float y = 0.f;
    int tick = -1;
};
// How far from a shot's centre a click still takes it, in panel units: the marks are 9 units across.
constexpr float kHudMarkerHitRadius = 7.f;
// The shot nearest to the point within kHudMarkerHitRadius, -1 none. The newest wins a tie (drawn on top).
int HudMarkerAt(const HudMarkerHit* markers, int count, float x, float y);
// A press on a shot is a click when the button comes up near where it went down (panel units). Not "still on the
// shot": while the demo plays, the graph scrolls about 2.3 units a tick, so a shot leaves the cursor in ~50 ms, before
// a normal click comes up (review of 5 Nov 2026).
constexpr float kHudMarkerClickSlop = 8.f;
bool HudIsMarkerClick(float pressX, float pressY, float releaseX, float releaseY);

// The keys panel (hud_keyboard): the keys held right now, in a panel of its own that moves apart from the main one.
// One key, from the keys panel's top left, in 1080p units.
struct HudKeyCap {
    const char* label;
    uint64_t bit;  // InputBitMask_t
    bool isMouse;
    float x, y, width, height;
};
constexpr int kHudKeyCaps = 9;

struct HudKeysPanelGeometry {
    float width = 0.f;
    float height = 0.f;
    float keyRadius = 0.f;  // the caps' rounded corners
    // Three rows like the keys under the hand: W; A S D; WALK DUCK JUMP. The two mouse buttons on the right, level
    // with the middle row.
    HudKeyCap keys[kHudKeyCaps] = {};
};

HudKeysPanelGeometry HudKeysPanelLayoutFor();

// Where the keys panel sits until it's first moved, in display pixels: right under the main panel, right edges lined
// up, or right above it when there's no room below; always on the display.
HudRect HudDockedKeysPanel(const HudRect& mainPanel, float width, float height, float gap, float displayWidth,
                           float displayHeight);
