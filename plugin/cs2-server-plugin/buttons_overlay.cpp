#include "buttons_overlay.h"

#include <atomic>
#include <cstddef>

#include "log.h"
#include "maths.h"
#include "plugin.h"
#include "ui/playback_controls.h"

#ifdef _WIN32

#include "imgui.h"
#include "overlay.h"
#include "ui/buttons_panel.h"
#ifdef HUD_MINIMAL
#include <cmath>
#include <cstdio>
#include <mutex>

#include "hud_keyboard.h"
#include "hud_panel.h"
#include "hud_state.h"
#include "playback_overlay.h"
#include "playback_overlay_state.h"
#endif

static std::atomic<bool> isOverlayVisible{false};
static std::atomic<uint64_t> pressedButtons{0};
static std::atomic<float> spectatedPlayerSpeed{0.f};

// The panel's right middle point as fractions of the display size.
static std::atomic<float> panelFractionX{buttonsOverlayDefaultFractionX};
static std::atomic<float> panelFractionY{buttonsOverlayDefaultFractionY};
static std::atomic<bool> isDraggingPanel{false};

// Published by the render thread every frame for the mouse handlers, which run on the game's main thread and need
// the panel's rect for hit testing and dragging.
static std::atomic<float> panelLeft{0.f};
static std::atomic<float> panelTop{0.f};
static std::atomic<float> panelWidth{0.f};
static std::atomic<float> panelHeight{0.f};
static std::atomic<float> displayWidth{0.f};
static std::atomic<float> displayHeight{0.f};

// Only touched by the mouse handlers.
static float dragGrabOffsetX = 0.f;
static float dragGrabOffsetY = 0.f;

static bool IsInsidePanel(float x, float y) {
    float left = panelLeft;
    float top = panelTop;

    return panelWidth > 0.f && x >= left && x <= left + panelWidth && y >= top && y <= top + panelHeight;
}

static bool IsCursorOnPanel() {
    float x, y;

    return OverlayGetCursorPositionInWindow(&x, &y) && IsInsidePanel(x, y);
}

// Moves the panel's top left corner to (x, y) in display pixels.
static void MovePanelTo(float x, float y) {
    float width = displayWidth;
    float height = displayHeight;
    if (width <= 0.f || height <= 0.f) {
        return;
    }

    x = ClampToRange(x, 0.f, width - panelWidth);
    y = ClampToRange(y, 0.f, height - panelHeight);
    panelFractionX = (x + panelWidth) / width;
    panelFractionY = (y + panelHeight * 0.5f) / height;
}

#ifdef HUD_MINIMAL
// cs-demo-ui: the keys panel (hud_keyboard.h), dragged on its own. Until it's first moved it is docked under the main
// panel and follows it; then it keeps its own place, as fractions like the main panel's (its right middle point).
static std::atomic<float> keysFractionX{0.98f};
static std::atomic<float> keysFractionY{0.7f};
static std::atomic<bool> isKeysPanelPlaced{false};
static std::atomic<bool> isDraggingKeys{false};
// Published by the render thread, like the main panel's rect.
static std::atomic<float> keysLeft{0.f};
static std::atomic<float> keysTop{0.f};
static std::atomic<float> keysWidth{0.f};
static std::atomic<float> keysHeight{0.f};
// Only touched by the mouse handlers.
static float keysGrabOffsetX = 0.f;
static float keysGrabOffsetY = 0.f;
static bool hasKeysDragMoved = false;

static bool IsInsideKeysPanel(float x, float y) {
    float left = keysLeft;
    float top = keysTop;

    return keysWidth > 0.f && x >= left && x <= left + keysWidth && y >= top && y <= top + keysHeight;
}

static bool IsCursorOnKeysPanel() {
    float x, y;

    return OverlayGetCursorPositionInWindow(&x, &y) && IsInsideKeysPanel(x, y);
}

// Moves the keys panel's top left corner to (x, y) in display pixels, which gives it a place of its own.
static void MoveKeysPanelTo(float x, float y) {
    float width = displayWidth;
    float height = displayHeight;
    if (width <= 0.f || height <= 0.f) {
        return;
    }

    x = ClampToRange(x, 0.f, width - keysWidth);
    y = ClampToRange(y, 0.f, height - keysHeight);
    keysFractionX = (x + keysWidth) / width;
    keysFractionY = (y + keysHeight * 0.5f) / height;
    isKeysPanelPlaced = true;
    hasKeysDragMoved = true;
}

void HudSetKeysPanelPosition(float fractionX, float fractionY) {
    if (fractionX < 0.f || fractionY < 0.f) {
        isKeysPanelPlaced = false;
        return;
    }
    keysFractionX = ClampToRange(fractionX, 0.f, 1.f);
    keysFractionY = ClampToRange(fractionY, 0.f, 1.f);
    isKeysPanelPlaced = true;
}

bool HudGetKeysPanelPosition(float* fractionX, float* fractionY) {
    if (!isKeysPanelPlaced) {
        return false;
    }

    *fractionX = keysFractionX;
    *fractionY = keysFractionY;
    return true;
}

static void PublishKeysLayout(HudKeysPanelLayout layout) {
    keysLeft = layout.position.x;
    keysTop = layout.position.y;
    keysWidth = layout.size.x;
    keysHeight = layout.size.y;
}

// cs-demo-ui: the HUD panel's controls (hud_panel_layout.h), shown while the cursor is out. The render thread publishes
// where they were drawn; the mouse handlers, on the game's main thread, press them. A button acts on release, if the
// cursor is still on it; the left edge's grip stretches the graph while it's dragged.
static std::mutex hudLayoutMutex;
// On the heap: written only by whole-object copies, a large static can land in read-only memory with link-time code
// generation (finding 12, hud_panel.cpp), and the layout holds every shot on the graph.
static HudPanelLayout& hudLayout = *new HudPanelLayout();
static std::atomic<HudControl> hudActiveControl{HudControl::None};
// The shot pressed on the graph, while hudActiveControl is ShotMarker.
static std::atomic<int> hudActiveMarkerTick{-1};
// Only touched by the mouse handlers: where the grip was taken, from the panel's left edge, and the right edge, which
// stays put while the panel widens to the left.
static float resizeGrabOffset = 0.f;
// Where a shot on the graph was pressed, in pixels (HudIsMarkerClick).
static float markerPressX = 0.f;
static float markerPressY = 0.f;
static float resizeRight = 0.f;

static HudControl HudControlAtPoint(float x, float y) {
    std::lock_guard<std::mutex> lock(hudLayoutMutex);
    if (hudLayout.size.x <= 0.f || hudLayout.scale <= 0.f) {
        return HudControl::None;
    }

    HudControl control = HudControlAt(hudLayout.geometry, (x - hudLayout.position.x) / hudLayout.scale,
                                      (y - hudLayout.position.y) / hudLayout.scale);
    // Not drawn (no history file, no player): the panel is dragged from there like elsewhere.
    bool isBadShotControl = control == HudControl::PreviousBadShot || control == HudControl::NextBadShot;
    return isBadShotControl && !hudLayout.hasBadShotControls ? HudControl::None : control;
}

// The demo tick of the shot drawn at this point, -1 none (HudMarkerAt).
static int HudMarkerTickAtPoint(float x, float y) {
    std::lock_guard<std::mutex> lock(hudLayoutMutex);
    if (hudLayout.size.x <= 0.f || hudLayout.scale <= 0.f) {
        return -1;
    }
    int i = HudMarkerAt(hudLayout.markers, hudLayout.markerCount, (x - hudLayout.position.x) / hudLayout.scale,
                        (y - hudLayout.position.y) / hudLayout.scale);
    return i >= 0 ? hudLayout.markers[i].tick : -1;
}

static void ResizeHudGraph(float x) {
    float scale;
    float tickInterval;
    {
        std::lock_guard<std::mutex> lock(hudLayoutMutex);
        scale = hudLayout.scale;
        tickInterval = hudLayout.tickInterval;
    }
    if (scale <= 0.f) {
        return;
    }

    float width = (resizeRight - (x - resizeGrabOffset)) / scale;
    HudSetGraphSeconds(HudGraphSecondsForWidth(width, tickInterval));
}

// Replay or skip: from the tick on screen (or the one a seek on its way is heading to), then play.
static void ReplayHud(HudControl control) {
    float tickInterval;
    {
        std::lock_guard<std::mutex> lock(hudLayoutMutex);
        tickInterval = hudLayout.tickInterval;
    }
    float seconds = control == HudControl::ReplayBack ? -kHudReplaySeconds : kHudReplaySeconds;
    int tick = playbackTick;
    int target = HudReplayTargetTick(tick, seconds, tickInterval, playbackTotalTicks);
    if (!SeekPlaybackToTick(target)) {
        Log("HUD: %s pressed, no demo playing", HudControlName(control));
        return;
    }
    // At 2x or 4x the panel can't judge the shots it replays ("tick skipped, play slower"): replays play at 1x. Slow
    // motion stays.
    float timeScale = GetHudSnapshot().timeScale;
    if (timeScale > 1.f) {
        QueueEngineCommand("demo_timescale 1");
    }
    QueueEngineCommand("demo_resume");
    Log("HUD: %s pressed at tick %d, seeking to tick %d (%+g s) and playing%s", HudControlName(control), tick, target,
        seconds, timeScale > 1.f ? " at 1x" : "");
}

static void PressHudControl(HudControl control) {
    switch (control) {
        case HudControl::ReplayBack:
        case HudControl::ReplayForward:
            ReplayHud(control);
            break;
        case HudControl::PreviousBadShot:
        case HudControl::NextBadShot:
            // hud_state.cpp has the shots and the tick on screen: it finds the shot and lands on it next frame.
            Log("HUD: %s pressed", HudControlName(control));
            HudRequestBadShotStep(control == HudControl::NextBadShot ? 1 : -1);
            break;
        case HudControl::LanesToggle:
            // Through the convar, like the settings menu, so it's logged and saved the same way.
            Log("HUD: %s pressed, %s the key lanes", HudControlName(control),
                HudIsKeyLanesVisible() ? "hiding" : "showing");
            QueueEngineCommand(HudIsKeyLanesVisible() ? "hud_key_lanes 0" : "hud_key_lanes 1");
            break;
        default:
            break;
    }
}

// The grip let go: the length set by the drag goes to the convar, rounded, so it reads the same in the settings file.
static void FinishHudResize() {
    float seconds = std::round(HudGraphSeconds() * 100.f) / 100.f;
    HudSetGraphSeconds(seconds);
    char command[48];
    snprintf(command, sizeof(command), "hud_graph_seconds %.2f", seconds);
    QueueEngineCommand(command);
    Log("HUD: graph_resize released, %.2f s", seconds);
}
#endif

bool ButtonsOverlayHandleMouseDown(float x, float y) {
    if (!isOverlayVisible) {
        return false;
    }

#ifdef HUD_MINIMAL
    // The keys panel is drawn over the main one, so it takes the press first.
    if (IsInsideKeysPanel(x, y)) {
        isDraggingKeys = true;
        hasKeysDragMoved = false;
        keysGrabOffsetX = x - keysLeft;
        keysGrabOffsetY = y - keysTop;
        return true;
    }
#endif

    if (!IsInsidePanel(x, y)) {
        return false;
    }

#ifdef HUD_MINIMAL
    HudControl control = HudControlAtPoint(x, y);
    if (control != HudControl::None) {
        hudActiveControl = control;
        if (control == HudControl::GraphResize) {
            resizeGrabOffset = x - panelLeft;
            resizeRight = panelLeft + panelWidth;
            Log("HUD: graph_resize grabbed at %.2f s", HudGraphSeconds());
        }
        return true;
    }
    // A shot on the graph: a click plays into it (on release, if still on it).
    int markerTick = HudMarkerTickAtPoint(x, y);
    if (markerTick >= 0) {
        hudActiveMarkerTick = markerTick;
        hudActiveControl = HudControl::ShotMarker;
        markerPressX = x;
        markerPressY = y;
        return true;
    }
#endif

    isDraggingPanel = true;
    dragGrabOffsetX = x - panelLeft;
    dragGrabOffsetY = y - panelTop;

    return true;
}

bool ButtonsOverlayHandleMouseMove(float x, float y, bool isLeftButtonHeld) {
#ifdef HUD_MINIMAL
    if (isDraggingKeys) {
        // A release outside of the window can be missed.
        if (!isLeftButtonHeld) {
            isDraggingKeys = false;
            return false;
        }
        MoveKeysPanelTo(x - keysGrabOffsetX, y - keysGrabOffsetY);
        return true;
    }

    HudControl active = hudActiveControl;
    if (active != HudControl::None) {
        // A release outside of the window can be missed: a button isn't pressed, a stretch keeps its length.
        if (!isLeftButtonHeld) {
            hudActiveControl = HudControl::None;
            if (active == HudControl::GraphResize) {
                FinishHudResize();
            }
            return false;
        }
        if (active == HudControl::GraphResize) {
            ResizeHudGraph(x);
        }
        return true;
    }
#endif

    if (!isDraggingPanel) {
        return false;
    }

    // The game owns the mouse capture, so a release outside of the window can be missed.
    if (!isLeftButtonHeld) {
        isDraggingPanel = false;
        return false;
    }

    MovePanelTo(x - dragGrabOffsetX, y - dragGrabOffsetY);

    return true;
}

bool ButtonsOverlayHandleMouseUp(float x, float y) {
    (void)x;
    (void)y;

#ifdef HUD_MINIMAL
    if (isDraggingKeys.exchange(false)) {
        if (hasKeysDragMoved) {
            Log("HUD: keys panel dropped at %.3f %.3f", (float)keysFractionX, (float)keysFractionY);
        }
        return true;
    }
    HudControl active = hudActiveControl.exchange(HudControl::None);
    if (active == HudControl::GraphResize) {
        ResizeHudGraph(x);
        FinishHudResize();
        return true;
    }
    if (active == HudControl::ShotMarker) {
        int tick = hudActiveMarkerTick.exchange(-1);
        float scale;
        {
            std::lock_guard<std::mutex> lock(hudLayoutMutex);
            scale = hudLayout.scale > 0.f ? hudLayout.scale : 1.f;
        }
        if (tick >= 0 && HudIsMarkerClick(markerPressX / scale, markerPressY / scale, x / scale, y / scale)) {
            Log("HUD: shot_marker pressed, the shot at tick %d", tick);
            HudRequestShotReplay(tick);
        }
        return true;
    }
    if (active != HudControl::None) {
        if (HudControlAtPoint(x, y) == active) {
            PressHudControl(active);
        }
        return true;
    }
#endif

    if (!isDraggingPanel) {
        return false;
    }

    isDraggingPanel = false;

    return true;
}

void ButtonsOverlayCancelDrag() {
    isDraggingPanel = false;
#ifdef HUD_MINIMAL
    isDraggingKeys = false;
    if (hudActiveControl.exchange(HudControl::None) == HudControl::GraphResize) {
        FinishHudResize();
    }
#endif
}

bool ButtonsOverlayIsMouseBusy() {
    if (isDraggingPanel) {
        return true;
    }
#ifdef HUD_MINIMAL
    if (hudActiveControl != HudControl::None || isDraggingKeys) {
        return true;
    }
    if (isOverlayVisible && IsCursorOnKeysPanel()) {
        return true;
    }
#endif

    return isOverlayVisible && IsCursorOnPanel();
}

static bool IsPanelHighlighted() {
    if (isDraggingPanel) {
        return true;
    }
#ifdef HUD_MINIMAL
    // Only the panel the cursor would move.
    if (isDraggingKeys || IsCursorOnKeysPanel()) {
        return false;
    }
#endif

    return IsCursorOnPanel();
}

#ifdef HUD_MINIMAL
static bool IsKeysPanelHighlighted() {
    if (isDraggingKeys) {
        return true;
    }

    return !isDraggingPanel && hudActiveControl == HudControl::None && IsCursorOnKeysPanel();
}
#endif

static void PublishPanelLayout(ButtonsPanelLayout layout, ImVec2 displaySize) {
    panelLeft = layout.position.x;
    panelTop = layout.position.y;
    panelWidth = layout.size.x;
    panelHeight = layout.size.y;
    displayWidth = displaySize.x;
    displayHeight = displaySize.y;
}

void ButtonsOverlayDrawFrame(float width, float height) {
    ImVec2 displaySize = ImVec2(width, height);
    if (isOverlayVisible && isPlaybackActive) {
#ifdef HUD_MINIMAL
        // cs-demo-ui: the HUD panel takes this panel's window, position, dragging and settings, and adds its controls
        // while the cursor is out.
        HudPanelStyle style = {panelFractionX, panelFractionY, IsPanelHighlighted(), GetOverlayBackgroundOpacity(),
                               GetOverlayScale()};
        style.isMouseUsable = OverlayGetCursorPositionInWindow(&style.cursorX, &style.cursorY);
        style.activeControl = hudActiveControl;
        style.activeMarkerTick = hudActiveMarkerTick;
        HudPanelLayout drawn = DrawHudPanel(style, displaySize);
        {
            std::lock_guard<std::mutex> lock(hudLayoutMutex);
            hudLayout = drawn;
        }
        PublishPanelLayout(ButtonsPanelLayout{drawn.position, drawn.size}, displaySize);
        HudKeysPanelStyle keysStyle = {keysFractionX, keysFractionY, !isKeysPanelPlaced, IsKeysPanelHighlighted(),
                                       GetOverlayScale()};
        PublishKeysLayout(DrawHudKeysPanel(keysStyle, drawn, displaySize));
        return;
#endif
        ButtonsPanelState state = {};
        state.buttons = pressedButtons;
        state.speed = spectatedPlayerSpeed;
        state.fractionX = panelFractionX;
        state.fractionY = panelFractionY;
        state.isHighlighted = IsPanelHighlighted();
        state.backgroundOpacity = GetOverlayBackgroundOpacity();
        state.scale = GetOverlayScale();
        ButtonsPanelLayout layout = DrawButtonsPanel(state, displaySize);
        PublishPanelLayout(layout, displaySize);
    } else {
        // Publish an empty rect so a hidden panel stops swallowing the mouse.
        PublishPanelLayout(ButtonsPanelLayout{}, displaySize);
#ifdef HUD_MINIMAL
        PublishKeysLayout(HudKeysPanelLayout{});
#endif
    }
}

void SetButtonsOverlayVisible(bool visible) { isOverlayVisible = visible; }

bool IsButtonsOverlayVisible() { return isOverlayVisible; }

void SetButtonsOverlayPressedButtons(uint64_t buttons) { pressedButtons = buttons; }

void SetButtonsOverlaySpeed(float speed) { spectatedPlayerSpeed = speed; }

void SetButtonsOverlayPosition(float fractionX, float fractionY) {
    panelFractionX = ClampToRange(fractionX, 0.f, 1.f);
    panelFractionY = ClampToRange(fractionY, 0.f, 1.f);
}

void GetButtonsOverlayPosition(float* fractionX, float* fractionY) {
    *fractionX = panelFractionX;
    *fractionY = panelFractionY;
}

#else

#include <dlfcn.h>

#include <cstdint>

typedef void (*OverlaySetVisibleFn)(int isVisible);
typedef void (*OverlaySetPressedButtonsFn)(uint64_t buttons);
typedef void (*OverlaySetSpeedFn)(float speed);
typedef void (*OverlaySetPositionFn)(float fractionX, float fractionY);
typedef void (*OverlaySetHighlightedFn)(int isHighlighted);
typedef int (*OverlayGetPanelRectFn)(float* x, float* y, float* width, float* height, float* displayWidth,
                                     float* displayHeight);

static OverlaySetVisibleFn layerSetVisible = NULL;
static OverlaySetPressedButtonsFn layerSetPressedButtons = NULL;
static OverlaySetSpeedFn layerSetSpeed = NULL;
static OverlaySetPositionFn layerSetPosition = NULL;
static OverlaySetHighlightedFn layerSetHighlighted = NULL;
static OverlayGetPanelRectFn layerGetPanelRect = NULL;

// Mirrored from the layer so the state survives the layer not being loaded and the commands reading it back answer
// the same on both platforms.
static std::atomic<bool> isOverlayVisible{false};
static std::atomic<uint64_t> pressedButtons{0};
static std::atomic<float> spectatedPlayerSpeed{0.f};
// The panel's right middle point as fractions of the display size.
static std::atomic<float> panelFractionX{buttonsOverlayDefaultFractionX};
static std::atomic<float> panelFractionY{buttonsOverlayDefaultFractionY};

// Only touched from the SDL event thread, where the mouse handlers run.
static bool isDraggingPanel = false;
static float dragGrabOffsetX = 0.f;
static float dragGrabOffsetY = 0.f;

static bool GetPanelRect(float& x, float& y, float& width, float& height, float& displayWidth, float& displayHeight) {
    return layerGetPanelRect != NULL && layerGetPanelRect(&x, &y, &width, &height, &displayWidth, &displayHeight) != 0;
}

static bool IsPointInPanel(float pointX, float pointY) {
    float x, y, width, height, displayWidth, displayHeight;
    if (!GetPanelRect(x, y, width, height, displayWidth, displayHeight)) {
        return false;
    }

    return width > 0.f && pointX >= x && pointX <= x + width && pointY >= y && pointY <= y + height;
}

static void SetPanelHighlighted(bool isHighlighted) {
    if (layerSetHighlighted != NULL) {
        layerSetHighlighted(isHighlighted ? 1 : 0);
    }
}

static void PushPanelPositionToLayer() {
    if (layerSetPosition != NULL) {
        layerSetPosition(panelFractionX, panelFractionY);
    }
}

// Moves the panel's top left corner to (x, y) in display pixels.
static void MovePanelTo(float x, float y, float panelWidth, float panelHeight, float displayWidth,
                        float displayHeight) {
    if (displayWidth <= 0.f || displayHeight <= 0.f) {
        return;
    }

    x = ClampToRange(x, 0.f, displayWidth - panelWidth);
    y = ClampToRange(y, 0.f, displayHeight - panelHeight);
    panelFractionX = (x + panelWidth) / displayWidth;
    panelFractionY = (y + panelHeight * 0.5f) / displayHeight;
    PushPanelPositionToLayer();
}

bool ButtonsOverlayHandleMouseDown(float x, float y) {
    if (!isOverlayVisible || !IsPointInPanel(x, y)) {
        return false;
    }

    float panelX, panelY, panelWidth, panelHeight, displayWidth, displayHeight;
    if (GetPanelRect(panelX, panelY, panelWidth, panelHeight, displayWidth, displayHeight)) {
        isDraggingPanel = true;
        dragGrabOffsetX = x - panelX;
        dragGrabOffsetY = y - panelY;
        SetPanelHighlighted(true);
    }

    return true;
}

bool ButtonsOverlayHandleMouseMove(float x, float y, bool isLeftButtonHeld) {
    if (!isDraggingPanel) {
        return false;
    }

    // A release outside of the window can be missed.
    if (!isLeftButtonHeld) {
        isDraggingPanel = false;
        SetPanelHighlighted(IsPointInPanel(x, y));
        return false;
    }

    float panelX, panelY, panelWidth, panelHeight, displayWidth, displayHeight;
    if (GetPanelRect(panelX, panelY, panelWidth, panelHeight, displayWidth, displayHeight)) {
        MovePanelTo(x - dragGrabOffsetX, y - dragGrabOffsetY, panelWidth, panelHeight, displayWidth, displayHeight);
    }

    return true;
}

bool ButtonsOverlayHandleMouseUp(float x, float y) {
    if (!isDraggingPanel) {
        return false;
    }

    isDraggingPanel = false;
    SetPanelHighlighted(IsPointInPanel(x, y));

    return true;
}

void ButtonsOverlayCancelDrag() { isDraggingPanel = false; }

void ButtonsOverlayUpdateHighlight(bool isMouseUsable, float x, float y) {
    SetPanelHighlighted(isMouseUsable && IsPointInPanel(x, y));
}

bool ButtonsOverlayIsMouseBusy(float x, float y) {
    if (isDraggingPanel) {
        return true;
    }

    return isOverlayVisible && IsPointInPanel(x, y);
}

// The layer only draws the panel during a demo playback, which it learns from the playback panel state.
static void PushVisibilityToLayer() {
    if (layerSetVisible != NULL) {
        layerSetVisible(isOverlayVisible ? 1 : 0);
    }
}

bool ButtonsOverlayConnectLayer(void* layerLib) {
    layerSetVisible = (OverlaySetVisibleFn)dlsym(layerLib, "CsdmOverlaySetVisible");
    layerSetPressedButtons = (OverlaySetPressedButtonsFn)dlsym(layerLib, "CsdmOverlaySetPressedButtons");
    layerSetSpeed = (OverlaySetSpeedFn)dlsym(layerLib, "CsdmOverlaySetSpeed");
    layerSetPosition = (OverlaySetPositionFn)dlsym(layerLib, "CsdmOverlaySetPosition");
    layerSetHighlighted = (OverlaySetHighlightedFn)dlsym(layerLib, "CsdmOverlaySetHighlighted");
    layerGetPanelRect = (OverlayGetPanelRectFn)dlsym(layerLib, "CsdmOverlayGetPanelRect");
    if (layerSetVisible == NULL || layerSetPressedButtons == NULL || layerSetSpeed == NULL ||
        layerSetPosition == NULL || layerSetHighlighted == NULL || layerGetPanelRect == NULL) {
        return false;
    }

    // The layer starts hidden and empty, so replay everything set before it was connected.
    PushPanelPositionToLayer();
    layerSetPressedButtons(pressedButtons);
    layerSetSpeed(spectatedPlayerSpeed);
    PushVisibilityToLayer();

    return true;
}

void ButtonsOverlayDisconnectLayer() {
    if (layerSetVisible != NULL) {
        layerSetVisible(0);
    }
    layerSetVisible = NULL;
    layerSetPressedButtons = NULL;
    layerSetSpeed = NULL;
    layerSetPosition = NULL;
    layerSetHighlighted = NULL;
    layerGetPanelRect = NULL;
}

void SetButtonsOverlayVisible(bool visible) {
    isOverlayVisible = visible;
    PushVisibilityToLayer();
}

bool IsButtonsOverlayVisible() { return isOverlayVisible; }

void SetButtonsOverlayPressedButtons(uint64_t buttons) {
    pressedButtons = buttons;
    if (layerSetPressedButtons != NULL) {
        layerSetPressedButtons(buttons);
    }
}

void SetButtonsOverlaySpeed(float speed) {
    spectatedPlayerSpeed = speed;
    if (layerSetSpeed != NULL) {
        layerSetSpeed(speed);
    }
}

void SetButtonsOverlayPosition(float fractionX, float fractionY) {
    panelFractionX = ClampToRange(fractionX, 0.f, 1.f);
    panelFractionY = ClampToRange(fractionY, 0.f, 1.f);
    PushPanelPositionToLayer();
}

void GetButtonsOverlayPosition(float* fractionX, float* fractionY) {
    *fractionX = panelFractionX;
    *fractionY = panelFractionY;
}

#endif
