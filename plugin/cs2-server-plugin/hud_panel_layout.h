#pragma once

#include <cstdint>

#include "hud_input_bits.h"
#include "hud_settings.h"
#include "hud_ticks.h"

// Where the panel's parts go and which control a point is on, as plain data: no ImGui, so it is unit-tested without
// CS2. Coordinates are 1080p units from the panel's top left; the panel scales them to the screen.
//
// Tester changelog v1 (5 Nov 2026): the graph can be stretched to show more time (drag the panel's left edge), the
// keyboard is a W / A S D / WALK DUCK JUMP cluster with the mouse buttons beside it, the key lanes can be collapsed,
// and two buttons replay or skip 2 seconds. Tester changelog v2 (5 Nov 2026): the keyboard is a panel of its own, moved
// apart from the main one (HudKeysPanelLayoutFor, HudDockedKeysPanel). Kill review (6 Nov 2026): so are the buttons
// (HudButtonsPanelLayoutFor). Jeff's change requests (8 Nov 2026): replay and skip 5 and 10 s too, in rows above the
// 2 s ones.

// How far the replay buttons jump: the bottom row's, then the rows above it.
inline constexpr float kHudReplaySeconds[] = {2.f, 5.f, 10.f};
constexpr int kHudReplayRows = (int)(sizeof(kHudReplaySeconds) / sizeof(kHudReplaySeconds[0]));

struct HudRect {
    float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;

    bool IsEmpty() const { return x1 <= x0 || y1 <= y0; }
    bool Contains(float x, float y) const { return !IsEmpty() && x >= x0 && x <= x1 && y >= y0 && y <= y1; }
};

// What the mouse can press on the panels. Anywhere else moves the panel it's on.
enum class HudControl : uint8_t {
    None,
    ReplayBack,     // back 2 s, then play
    ReplayForward,  // forward 2 s, then play
    ReplayBack5,    // the same for 5 s
    ReplayForward5,
    ReplayBack10,  // and 10 s
    ReplayForward10,
    LanesToggle,      // show or hide the key lanes under the graph
    InfoToggle,       // fold the shot row away or show it (hud_shot_info)
    GraphResize,      // the left edge: drag to stretch the graph
    PreviousBadShot,  // ◁: the previous step, a bad shot (hud_shot_index.h) or a kill (hud_kills.h), played into
    NextBadShot,      // ▷: the next one
    ShotMarker,       // a shot on the graph: that shot, played into and paused after
    // Kill review (6 Nov 2026): the kill line's two views of the kill landed on, replayed from its lead-in.
    KillerView,
    VictimView,
    // The menu (≡) at the top right, and its rows; MenuArea is the rest of the open menu (takes the click, does
    // nothing).
    MenuToggle,
    MenuArea,
    MenuStepKills,
    MenuStepBadShots,
    MenuKillSheet,  // writes the kill sheet now (not a setting)
    // A toggle's row, MenuFirstToggle + (int)HudToggle: HudToggleControl. Last: the toggles' rows follow it.
    MenuFirstToggle,
};
constexpr int kHudControlCount = (int)HudControl::MenuFirstToggle + kHudToggleCount;

constexpr HudControl HudToggleControl(HudToggle toggle) {
    return (HudControl)((int)HudControl::MenuFirstToggle + (int)toggle);
}
// The toggle a menu row's control switches; false for any other control.
bool HudToggleOf(HudControl control, HudToggle* toggle);

// A replay button's row (kHudReplaySeconds) and direction; false for any other control.
bool HudReplayOf(HudControl control, int* row, bool* isBack);
constexpr HudControl HudReplayControl(int row, bool isBack) {
    return (HudControl)((int)HudControl::ReplayBack + 2 * row + (isBack ? 0 : 1));
}
// Seconds a replay button jumps: negative back. 0 for any other control.
float HudReplaySecondsOf(HudControl control);

// Which of the panel's rows are there. A part turned off leaves no gap: the rows under it move up and the panel gets
// shorter. Rows that come and go with the demo keep their room while their setting is on (TAGGED, the punch line), so
// the panel doesn't jump.
struct HudPanelOptions {
    float graphSeconds = kHudGraphMinSeconds;
    float tickInterval = kHudDefaultTickInterval;
    bool showsLanes = true;
    bool isMenuOpen = false;
    // The graph's zoom (the mouse wheel over it): 1 shows the whole window, 4 its newest quarter across the same width.
    // Clamped (HudClampGraphZoom).
    float zoom = 1.f;
    bool showsHeader = true;    // the top line: hud_weapon_line, or what a CS2 update left unreadable
    bool showsSpeed = true;     // the state word and the speed (hud_speed_readout)
    bool showsDistance = true;  // "62 under limit" (hud_limit_distance)
    bool showsTagged = true;    // TAGGED and "slowed to 45%" (hud_tagged)
    bool showsAxis = true;      // the time axis (hud_time_axis)
    // The shot row (hud_shot_info). Folded, none of its parts show, whatever their own switches say; the panel keeps
    // room under the graph for the INFO toggle.
    bool showsShotInfo = true;
    bool showsVerdict = true;     // the shot row's verdict line (hud_shot_verdict)
    bool showsShotLine = true;    // the line under it: the details (hud_shot_details) or the punch (hud_punch)
    bool showsPunchStrip = true;  // hud_punch_strip
    // Where the open menu may go, in panel units from the panel's top: the display's top and bottom. It opens under
    // the ≡ and moves up when it would leave the display.
    float menuTopLimit = -1e9f;
    float menuBottomLimit = 1e9f;
    // Where it stays while open, in the same units: a row that changes the panel's height doesn't move the rows under
    // the cursor (in game, 8 Nov 2026: State and speed grew the panel and the next click took the row below).
    bool hasMenuTop = false;
    float menuTop = 0.f;
};

// The menu's rows, top to bottom. The first holds two choices, MenuStepKills and MenuStepBadShots; only this player's
// kills is grey while the steps are bad shots; the kill sheet's row is an action. A rule sets the parts that can be
// turned off (from kHudMenuFirstPart) apart; they're in the order they sit on the panels, top to bottom.
inline constexpr HudControl kHudMenu[] = {
    HudControl::MenuStepKills,
    HudToggleControl(HudToggle::KillsOfPlayer),
    HudControl::MenuKillSheet,
    HudToggleControl(HudToggle::ReplayButtons),
    HudToggleControl(HudToggle::WeaponLine),
    HudToggleControl(HudToggle::SpeedReadout),
    HudToggleControl(HudToggle::LimitDistance),
    HudToggleControl(HudToggle::Tagged),
    HudToggleControl(HudToggle::HitMarks),
    HudToggleControl(HudToggle::KeyLanes),
    HudToggleControl(HudToggle::TimeAxis),
    HudToggleControl(HudToggle::ShotInfo),
    HudToggleControl(HudToggle::ShotVerdict),
    HudToggleControl(HudToggle::ShotDetails),
    HudToggleControl(HudToggle::Punch),
    HudToggleControl(HudToggle::PunchStrip),
    HudToggleControl(HudToggle::KeysPanel),
};
constexpr int kHudMenuRows = (int)(sizeof(kHudMenu) / sizeof(kHudMenu[0]));
constexpr int kHudMenuFirstPart = 3;

struct HudPanelGeometry {
    float width = 0.f;
    float height = 0.f;
    float right = 0.f;          // the edge every right-aligned line ends at
    float plotLeft = 0.f;       // where the graph, the lanes and the time axis start
    float barLeft = 0.f;        // the speed bar keeps its original length at the right
    int windowTicks = 0;        // ticks across the graph, newest at the right edge
    float windowSeconds = 0.f;  // windowTicks in seconds: 2 by default
    float tickStep = 0.f;       // between two ticks on the graph, unzoomed: the panel's width goes by it
    // Zoomed in, the graph shows its newest windowTicks / zoom ticks, each zoom times tickStep wide.
    float zoom = 1.f;
    float shownSteps = 0.f;  // tick steps across the graph at that zoom: (windowTicks - 1) / zoom
    int shownTicks = 0;      // ticks that can be on it, a part of one at the left edge included
    // The readout: the state word and TAGGED on one baseline, the distance and "slowed to" on the next, the speed
    // beside both. Without the speed and TAGGED, the distance alone takes the first.
    float headerBaseline = 0.f;
    float wordBaseline = 0.f;
    float distanceBaseline = 0.f;
    float numberBaseline = 0.f;
    float barTop = 0.f;
    float graphTop = 0.f;
    float graphBottom = 0.f;
    bool hasLanes = false;
    float lanesTop = 0.f;
    float lanesBottom = 0.f;
    float plotBottom = 0.f;  // the lanes' bottom, or the graph's when they're hidden
    bool hasAxis = false;
    float axisBaseline = 0.f;
    float shotTop = 0.f;
    // The shot row's lines: the verdict, then the details and the punch. The punch strip ends at the panel's bottom.
    float verdictBaseline = 0.f;
    float shotLineBaseline = 0.f;
    bool hasShotInfo = false;  // the shot row is unfolded
    HudRect lanesToggle;
    HudRect infoToggle;  // INFO, in the gutter left of the time axis
    HudRect resizeHandle;
    HudRect graphArea;        // the graph, the lanes and the time axis: the mouse wheel zooms there
    float headerRight = 0.f;  // while the controls are shown, the top line ends here, left of the menu's ≡
    HudRect menuToggle;
    // The open menu, its rows, and the first row's two choices (kills, bad shots). Empty while it's closed.
    HudRect menu;
    HudRect menuRows[kHudMenuRows];
    HudRect menuStepKills;
    HudRect menuStepBadShots;
};

// The buttons panel (6 Nov 2026, "make the upper buttons detachable, too to make it less crowded"): replay 2 s and the
// steps ◁ 4/17 ▷ left the main panel's top line for a panel of their own, which moves apart from the main one like the
// keys panel. Until it's first moved it sits on top of the main panel, right edges lined up. While a kill is landed on,
// the kill line sits above the buttons. Shown only while the cursor is out, like every control.
struct HudButtonsPanelOptions {
    bool showsReplayButtons = true;  // hud_replay_buttons
    bool showsSteps = true;          // ◁ ▷: there's a history file and a player
    bool isKillSteps = false;        // the steps are kills: a wider counter, "KILL 14/183"
    bool hasKillLine = false;        // a kill is landed on
};

// The kill line's height, above the buttons, in 1080p units.
constexpr float kHudKillLineHeight = 22.f;

// In 1080p units from the buttons row's top left. The buttons sit at the row's right, so the panel, placed by its right
// edge, keeps them where they are when it widens for the kill line; and the 5 and 10 s buttons and the kill line are
// at negative y, so the row stays put when they come and go: ▷ is clicked again and again.
struct HudButtonsPanelGeometry {
    float width = 0.f;  // 0: nothing to show, and the panel isn't drawn
    float rowHeight = 0.f;
    float replayRowsHeight = 0.f;  // the 5 and 10 s rows above the row; 0 without the replay buttons
    float killLineHeight = 0.f;    // 0 without the kill line, above those
    // By kHudReplaySeconds: the 2 s pair in the row, the others up above it, back on the left.
    HudRect replayBack[kHudReplayRows];
    HudRect replayForward[kHudReplayRows];
    HudRect previousBadShot;
    HudRect badShotCounter;  // "4/17" between the two, not a button
    HudRect nextBadShot;
    // The kill line and its two views at the right; empty without it.
    HudRect killLine;
    HudRect killerView;
    HudRect victimView;

    // Everything above the row: the replay rows, then the kill line.
    float AboveHeight() const { return replayRowsHeight + killLineHeight; }
};

HudButtonsPanelGeometry HudButtonsPanelLayoutFor(const HudButtonsPanelOptions& options);
// Which control is at this point (units from the row's top left; the kill line at negative y), None elsewhere.
HudControl HudButtonsPanelControlAt(const HudButtonsPanelGeometry& geometry, float x, float y);
// Where the buttons row sits until the panel is first moved, in display pixels: right on top of the main panel, right
// edges lined up, with room above for the kill line; always on the display.
HudRect HudDockedButtonsRow(const HudRect& mainPanel, float width, float rowHeight, float lineHeight, float gap,
                            float displayWidth, float displayHeight);
// Dropped with its row's top right corner this close to where it docks (1080p units), the panel docks again.
constexpr float kHudDockSnap = 12.f;
bool HudIsNearDock(float rowRight, float rowTop, float dockedRight, float dockedTop, float scale);

// The panel's top line in the room it has (0 to HudPanelGeometry::headerRight while the controls are shown). Given
// its width at full size with the weapon name and without it (restWidth: what follows the name; 0 when there's
// nothing to leave out), whether to keep the name and how much to shrink it (1: full size). A little shrinking first;
// then the name goes, as CS2's own HUD shows the weapon; then more shrinking, never below least (the kill line's is
// 0.6). In game, 5 Nov 2026: beside ◁ 4/17 ▷, "AWP · limit ? · scope off · hits off" ran under ▷.
struct HudHeaderFit {
    bool hasWeapon = true;
    float scale = 1.f;
};
constexpr float kHudHeaderShrink = 0.85f;  // before the weapon name goes
constexpr float kHudHeaderLeast = 0.7f;    // the top line's least
HudHeaderFit HudFitHeader(float fullWidth, float restWidth, float room, float least = kHudHeaderLeast);

HudPanelGeometry HudPanelLayoutFor(const HudPanelOptions& options);

// Ticks across a graph of this many seconds: at least 2, at most what the history keeps (kHudHistoryTicks).
int HudGraphWindowTicks(float seconds, float tickInterval);
// Dragging the left edge: the graph seconds that make the panel this wide (1080p units), clamped.
float HudGraphSecondsForWidth(float width, float tickInterval);

// Zooming the graph (7 Nov 2026, for a video: "if we 'zoom in' we see a smaller timespan"): the mouse wheel over it
// multiplies the zoom by kHudGraphZoomStep a notch, from 1 (the whole window) to showing kHudGraphZoomLeastSeconds.
// The newest tick stays at the right edge. Not a setting: a new game starts unzoomed.
constexpr float kHudGraphZoomStep = 1.25f;
constexpr float kHudGraphZoomLeastSeconds = 0.25f;
float HudGraphMaxZoom(int windowTicks, float tickInterval);
// Within 1 and HudGraphMaxZoom; not a number is 1.
float HudClampGraphZoom(float zoom, int windowTicks, float tickInterval);
// The zoom after notches of the wheel (up, away from the player: positive, in), clamped.
float HudWheelGraphZoom(float zoom, float notches, int windowTicks, float tickInterval);
// The zoom drawn eases to the wheel's over about a tenth of a second (seconds: since the last frame), so on video it
// reads as a zoom, not a cut. By its logarithm: each notch takes as long.
float HudEaseGraphZoom(float shown, float target, float seconds);
// The time between the time axis' lines at this zoom: a second unzoomed, then the finest of 0.5, 0.25, 0.1, 0.05 and
// 0.025 s that keeps them kHudGraphGridLeastUnits apart.
constexpr float kHudGraphGridLeastUnits = 110.f;
float HudGraphGridSeconds(float zoom);

// Which control is at this point (panel units from the panel's top left). Controls only, None elsewhere, even inside
// the panel. The open menu covers what's under it.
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

// The keys the panels show: the keys panel's caps in this order, and the key lanes under the graph the first
// kHudLaneKeys.
struct HudKey {
    const char* label;
    uint64_t bit;  // InputBitMask_t
    bool isMouse;
};
inline constexpr HudKey kHudKeys[] = {
    {"W", kHudInForward, false},   {"A", kHudInMoveLeft, false}, {"S", kHudInBack, false},
    {"D", kHudInMoveRight, false}, {"WALK", kHudInSpeed, false}, {"DUCK", kHudInDuck, false},
    {"JUMP", kHudInJump, false},   {"L", kHudInAttack, true},    {"R", kHudInAttack2, true},
};
constexpr int kHudKeyCaps = (int)(sizeof(kHudKeys) / sizeof(kHudKeys[0]));
constexpr int kHudLaneKeys = 6;

// The keys panel (hud_keyboard): the keys held right now, in a panel of its own that moves apart from the main one.
// One key, from the keys panel's top left, in 1080p units.
struct HudKeyCap {
    HudKey key;
    float x, y, width, height;
};

struct HudKeysPanelGeometry {
    float width = 0.f;
    float height = 0.f;
    float keyRadius = 0.f;  // the caps' rounded corners
    // Three rows like the keys under the hand: W; A S D; WALK DUCK JUMP. The two mouse buttons on the right, level
    // with the middle row.
    HudKeyCap keys[kHudKeyCaps] = {};
};

HudKeysPanelGeometry HudKeysPanelLayoutFor();

// A moved panel's place (csdm_buttons_overlay_pos, hud_keys_pos, hud_buttons_pos) is the middle of its right edge,
// as fractions of the display size. The rect, in display pixels, of a panel this big placed there: always on the
// display, its top at least minTop.
HudRect HudPlacedRect(float fractionX, float fractionY, float width, float height, float displayWidth,
                      float displayHeight, float minTop = 0.f);
// The place of a panel drawn at this rect.
void HudPlaceOf(const HudRect& rect, float displayWidth, float displayHeight, float* fractionX, float* fractionY);

// Where the keys panel sits until it's first moved, in display pixels: right under the main panel, right edges lined
// up, or right above it when there's no room below; always on the display.
HudRect HudDockedKeysPanel(const HudRect& mainPanel, float width, float height, float gap, float displayWidth,
                           float displayHeight);
