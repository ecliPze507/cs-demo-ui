#pragma once

#include <cstddef>
#include <cstdint>

#include "hud_input_bits.h"
#include "hud_settings.h"
#include "hud_ticks.h"

inline constexpr float kHudReplaySeconds[] = {2.f, 5.f, 10.f};
constexpr int kHudReplayRows = (int)(sizeof(kHudReplaySeconds) / sizeof(kHudReplaySeconds[0]));

struct HudRect {
    float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;

    bool IsEmpty() const { return x1 <= x0 || y1 <= y0; }
    bool Contains(float x, float y) const { return !IsEmpty() && x >= x0 && x <= x1 && y >= y0 && y <= y1; }
};

enum class HudControl : uint8_t {
    None,
    ReplayBack,
    ReplayForward,
    ReplayBack5,
    ReplayForward5,
    ReplayBack10,
    ReplayForward10,
    LanesToggle,
    GraphResize,
    PreviousStep,
    NextStep,
    PreviousTick,
    NextTick,
    PreviousDuel,
    NextDuel,
    PreviousKill,
    NextKill,
    PreviousBadShot,
    NextBadShot,
    PreviousDeath,
    NextDeath,
    ShotMarker,
    KillerView,
    VictimView,
    PlayPause,
    SpeedPreset0,
    SpeedPreset1,
    SpeedPreset2,
    SpeedPreset3,
    SpeedPreset4,
    Xray,
    KillerPov,
    ControlPanelClose,
    Credit,
    MenuToggle,
    MenuArea,
    MenuStepDuels,
    MenuStepKills,
    MenuStepBadShots,
    MenuStepDeaths,
    MenuFirstToggle,
};
constexpr int kHudControlCount = (int)HudControl::MenuFirstToggle + kHudToggleCount;

constexpr HudControl HudToggleControl(HudToggle toggle) {
    return (HudControl)((int)HudControl::MenuFirstToggle + (int)toggle);
}
bool HudToggleOf(HudControl control, HudToggle* toggle);

// The menu's STEP THROUGH tabs, one per HudStepMode.
constexpr HudControl HudStepTabControl(HudStepMode mode) {
    return (HudControl)((int)HudControl::MenuStepDuels + (int)mode);
}
bool HudStepModeOf(HudControl control, HudStepMode* mode);

// The control panel's ◁ ▷ of one HudStepMode.
constexpr HudControl HudModeStepControl(HudStepMode mode, bool isPrevious) {
    return (HudControl)((int)HudControl::PreviousDuel + 2 * (int)mode + (isPrevious ? 0 : 1));
}
bool HudModeStepOf(HudControl control, HudStepMode* mode, bool* isPrevious);

bool HudReplayOf(HudControl control, int* row, bool* isBack);
constexpr HudControl HudReplayControl(int row, bool isBack) {
    return (HudControl)((int)HudControl::ReplayBack + 2 * row + (isBack ? 0 : 1));
}
float HudReplaySecondsOf(HudControl control);

inline constexpr float kHudSpeedPresets[] = {0.1f, 0.5f, 1.f, 2.f, 4.f};
constexpr int kHudSpeedPresetCount = (int)(sizeof(kHudSpeedPresets) / sizeof(kHudSpeedPresets[0]));
constexpr HudControl HudSpeedPresetControl(int index) { return (HudControl)((int)HudControl::SpeedPreset0 + index); }
bool HudSpeedPresetOf(HudControl control, int* index);
bool HudIsSameTimeScale(float timeScale, float preset);
void HudFormatTimeScale(float timeScale, char* out, size_t size);

struct HudPanelOptions {
    float graphSeconds = kHudGraphMinSeconds;
    float tickInterval = kHudDefaultTickInterval;
    bool showsLanes = true;
    bool isMenuOpen = false;
    float zoom = 1.f;
    bool showsSpeed = true;
    bool showsDistance = true;
    bool showsTagged = true;
    bool showsTickNumbers = true;
    bool showsShotInfo = true;
    float menuTopLimit = -1e9f;
    float menuBottomLimit = 1e9f;
    bool hasMenuTop = false;
    float menuTop = 0.f;
};

inline constexpr HudControl kHudMenu[] = {
    HudControl::MenuStepDuels,
    HudToggleControl(HudToggle::ReplayButtons),
    HudToggleControl(HudToggle::WeaponLine),
    HudToggleControl(HudToggle::SpeedReadout),
    HudToggleControl(HudToggle::LimitDistance),
    HudToggleControl(HudToggle::Tagged),
    HudToggleControl(HudToggle::HitMarks),
    HudToggleControl(HudToggle::KeyLanes),
    HudToggleControl(HudToggle::TickNumbers),
    HudToggleControl(HudToggle::AllTicks),
    HudToggleControl(HudToggle::KeysPanel),
    HudToggleControl(HudToggle::Latency),
};
constexpr int kHudMenuRows = (int)(sizeof(kHudMenu) / sizeof(kHudMenu[0]));
constexpr int kHudMenuFirstPart = 1;
static_assert(kHudMenu[0] == HudControl::MenuStepDuels);

struct HudPanelGeometry {
    float width = 0.f;
    float height = 0.f;
    float right = 0.f;
    float plotLeft = 0.f;
    float barLeft = 0.f;
    int windowTicks = 0;
    float windowSeconds = 0.f;
    float tickStep = 0.f;
    float zoom = 1.f;
    float shownSteps = 0.f;
    int shownTicks = 0;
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
    float plotBottom = 0.f;
    bool hasTickNumbers = false;
    float tickNumbersBaseline = 0.f;
    float shotTop = 0.f;
    float verdictBaseline = 0.f;
    float detailsBaseline = 0.f;
    bool hasShotInfo = false;
    HudRect lanesToggle;
    HudRect infoToggle;
    HudRect resizeHandle;
    HudRect graphArea;
    float headerLeft = 0.f;
    float headerRight = 0.f;
    HudRect credit;
    HudRect controlPanelToggle;
    HudRect menuToggle;
    HudRect menu;
    HudRect menuRows[kHudMenuRows];
    HudRect menuStepTabs[kHudStepModeCount];
};

struct HudButtonsPanelOptions {
    bool showsReplayButtons = true;
    bool showsTickSteps = true;
    bool showsSteps = false;
    bool hasKillLine = false;
    bool hasSeenLine = false;
};

constexpr float kHudKillLineHeight = 22.f;
constexpr float kHudSeenLineHeight = 18.f;

struct HudButtonsPanelGeometry {
    float width = 0.f;
    float rowHeight = 0.f;
    float stepsRowHeight = 0.f;
    float killLineHeight = 0.f;
    float seenLineHeight = 0.f;
    HudRect replayBack[kHudReplayRows];
    HudRect replayForward[kHudReplayRows];
    HudRect previousStep;
    HudRect stepLabel;
    HudRect nextStep;
    HudRect previousTick;
    HudRect tickLabel;
    HudRect nextTick;
    HudRect killLine;
    HudRect killerView;
    HudRect victimView;
    HudRect seenLine;

    float AboveHeight() const { return stepsRowHeight + killLineHeight + seenLineHeight; }
};

HudButtonsPanelGeometry HudButtonsPanelGeometryFor(const HudButtonsPanelOptions& options);

struct HudControlPanelOptions {
    bool hasKillLine = false;
    bool hasSeenLine = false;
};

struct HudControlPanelGeometry {
    float width = 0.f;
    float height = 0.f;
    // Its replay and tick buttons, and the kill line above.
    HudButtonsPanelGeometry strip;
    HudRect grip;
    HudRect close;
    HudRect playPause;
    float speedDivider = 0.f;
    float speedLabelBaseline = 0.f;
    HudRect speedPresets[kHudSpeedPresetCount];
    float reviewDivider = 0.f;
    HudRect killerPov;
    HudRect xray;
    // By HudStepMode.
    HudRect previousSteps[kHudStepModeCount];
    HudRect stepLabels[kHudStepModeCount];
    HudRect nextSteps[kHudStepModeCount];

    float AboveHeight() const { return strip.killLineHeight + strip.seenLineHeight; }
};

HudControlPanelGeometry HudControlPanelGeometryFor(const HudControlPanelOptions& options);
HudControl HudControlPanelControlAt(const HudControlPanelGeometry& geometry, float x, float y);
// Where the control panel sits until it is moved: at the bottom middle, clear of CS2's demo toolbar.
constexpr float kHudControlPanelHomeMiddle = 0.5f;
constexpr float kHudControlPanelHomeBottom = 0.82f;
HudRect HudControlPanelHome(float width, float height, float displayWidth, float displayHeight);
HudControl HudButtonsPanelControlAt(const HudButtonsPanelGeometry& geometry, float x, float y);
HudRect HudDockedButtonsRow(const HudRect& mainPanel, float width, float rowHeight, float lineHeight, float gap,
                            float displayWidth, float displayHeight);
constexpr float kHudDockSnap = 12.f;
bool HudIsNearDock(float rowRight, float rowTop, float dockedRight, float dockedTop, float scale);

struct HudHeaderFit {
    bool hasWeapon = true;
    float scale = 1.f;
};
constexpr float kHudHeaderShrink = 0.85f;
constexpr float kHudHeaderLeast = 0.7f;
HudHeaderFit HudFitHeader(float fullWidth, float restWidth, float room, float least = kHudHeaderLeast);

HudPanelGeometry HudPanelGeometryFor(const HudPanelOptions& options);

int HudGraphWindowTicks(float seconds, float tickInterval);
float HudGraphSecondsForWidth(float width, float tickInterval);

constexpr float kHudGraphZoomStep = 1.25f;
constexpr float kHudGraphZoomLeastSeconds = 0.25f;
float HudGraphMaxZoom(int windowTicks, float tickInterval);
float HudClampGraphZoom(float zoom, int windowTicks, float tickInterval);
float HudWheelGraphZoom(float zoom, float notches, int windowTicks, float tickInterval);
float HudEaseGraphZoom(float shown, float target, float seconds);
constexpr float kHudGraphGridLeastUnits = 56.f;
int HudGraphGridTicks(float zoom, float tickInterval);

HudControl HudControlAt(const HudPanelGeometry& geometry, float x, float y);
const char* HudControlName(HudControl control);

int HudReplayTargetTick(int tick, float seconds, float tickInterval, int totalTicks);

struct HudMarkerHit {
    float x = 0.f;
    float y = 0.f;
    int tick = -1;
};
constexpr float kHudMarkerHitRadius = 7.f;
int HudMarkerAt(const HudMarkerHit* markers, int count, float x, float y);
constexpr float kHudMarkerClickSlop = 8.f;
bool HudIsMarkerClick(float pressX, float pressY, float releaseX, float releaseY);

struct HudKey {
    const char* label;
    uint64_t bit;
    bool isMouse;
};
inline constexpr HudKey kHudKeys[] = {
    {"W", kHudInForward, false},   {"A", kHudInMoveLeft, false}, {"S", kHudInBack, false},
    {"D", kHudInMoveRight, false}, {"WALK", kHudInWalk, false},  {"DUCK", kHudInDuck, false},
    {"JUMP", kHudInJump, false},   {"L", kHudInAttack, true},    {"R", kHudInAttack2, true},
};
constexpr int kHudKeyCaps = (int)(sizeof(kHudKeys) / sizeof(kHudKeys[0]));
constexpr int kHudLaneKeys = 6;

struct HudKeyCap {
    HudKey key;
    float x, y, width, height;
};

struct HudKeysPanelGeometry {
    float width = 0.f;
    float height = 0.f;
    float keyRadius = 0.f;
    HudKeyCap keys[kHudKeyCaps] = {};
};

HudKeysPanelGeometry HudKeysPanelGeometryFor();

HudRect HudPlacedRect(float fractionX, float fractionY, float width, float height, float displayWidth,
                      float displayHeight, float minTop = 0.f);
void HudPlaceOf(const HudRect& rect, float displayWidth, float displayHeight, float* fractionX, float* fractionY);

HudRect HudDockedKeysPanel(const HudRect& mainPanel, float width, float height, float gap, float displayWidth,
                           float displayHeight);

// Controls come out when the cursor gets this near a panel, and go when it is this far again.
constexpr float kHudControlsReach = 40.f;
constexpr float kHudControlsLeave = 60.f;
float HudDistanceToRect(const HudRect& rect, float x, float y);
bool HudIsCursorNear(bool wasNear, float distance, float scale);

// A camera switch leaves a gap without a player: the panel stays over one this short.
constexpr float kHudNoPlayerHoldSeconds = 0.5f;
bool HudIsPanelShown(bool hasPlayer, bool arePlayersUnreadable, bool showsControls, float secondsWithoutPlayer);
