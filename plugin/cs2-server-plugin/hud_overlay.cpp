#include "hud_overlay.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>

#include "buttons_overlay.h"
#include "hud_panel.h"
#include "hud_review.h"
#include "hud_settings.h"
#include "hud_state.h"
#include "imgui.h"
#include "log.h"
#include "maths.h"
#include "overlay.h"
#include "playback_overlay.h"
#include "playback_overlay_state.h"
#include "plugin.h"

namespace {

// A panel the mouse drags by its body. Its place is a point on its right edge, as fractions of the display size: the
// main panel's is the overlay's (csdm_buttons_overlay_pos); the keys and buttons panels have one of their own once
// moved, and are docked to the main panel until then.
struct Panel {
    // Where it was drawn, published by the render thread for the mouse handlers.
    std::atomic<float> left{0.f};
    std::atomic<float> top{0.f};
    std::atomic<float> width{0.f};
    std::atomic<float> height{0.f};
    std::atomic<float> fractionX{0.f};
    std::atomic<float> fractionY{0.f};
    std::atomic<bool> isPlaced{false};
    std::atomic<bool> isDragging{false};
    // Only touched by the mouse handlers.
    float grabX = 0.f;
    float grabY = 0.f;
    bool hasMoved = false;

    bool Contains(float x, float y) const {
        float l = left;
        float t = top;
        float w = width;
        return w > 0.f && x >= l && x <= l + w && y >= t && y <= t + height;
    }

    void Publish(ImVec2 position, ImVec2 size) {
        left = position.x;
        top = position.y;
        width = size.x;
        height = size.y;
    }

    void Grab(float x, float y) {
        isDragging = true;
        hasMoved = false;
        grabX = x - left;
        grabY = y - top;
    }

    void Place(float x, float y) {
        if (x < 0.f || y < 0.f) {
            isPlaced = false;
            return;
        }
        fractionX = ClampToRange(x, 0.f, 1.f);
        fractionY = ClampToRange(y, 0.f, 1.f);
        isPlaced = true;
    }

    bool GetPlace(float* x, float* y) const {
        if (!isPlaced) {
            return false;
        }
        *x = fractionX;
        *y = fractionY;
        return true;
    }
};

}  // namespace

static Panel mainPanel;
static Panel keysPanel;
static Panel buttonsPanel;
static std::atomic<float> displayWidth{0.f};
static std::atomic<float> displayHeight{0.f};

// The place a drag gives the panel (HudPlaceOf), of the part below rowTop: what the buttons panel stacks above its row
// (the 5 and 10 s buttons, the kill line) isn't part of what's placed.
static bool DragTo(Panel& panel, float x, float y, float rowTop, float* fractionX, float* fractionY) {
    float w = displayWidth;
    float h = displayHeight;
    if (w <= 0.f || h <= 0.f) {
        return false;
    }
    float panelWidth = panel.width;
    float panelHeight = panel.height;
    x = ClampToRange(x - panel.grabX, 0.f, w - panelWidth);
    y = ClampToRange(y - panel.grabY, 0.f, h - panelHeight);
    HudPlaceOf({x, y + rowTop, x + panelWidth, y + panelHeight}, w, h, fractionX, fractionY);
    panel.hasMoved = true;
    return true;
}

static std::mutex layoutMutex;
// On the heap: written only by whole-object copies, a large static can land in read-only memory with link-time code
// generation (finding 12, hud_panel.cpp), and the layout holds every shot on the graph.
static HudPanelLayout& mainLayout = *new HudPanelLayout();
static HudButtonsPanelLayout& buttonsLayout = *new HudButtonsPanelLayout();
static std::atomic<HudControl> activeControl{HudControl::None};
// The shot pressed on the graph, while activeControl is ShotMarker.
static std::atomic<int> activeMarkerTick{-1};
// The main panel's menu (≡): opened and closed by its button, closed by a press elsewhere on the panels or when the
// cursor goes back to the camera.
static std::atomic<bool> isMenuOpen{false};
// Only touched by the mouse handlers: where the grip was taken, from the panel's left edge, and the right edge, which
// stays put while the panel widens to the left.
static float resizeGrabOffset = 0.f;
static float resizeRight = 0.f;
// Where a shot on the graph was pressed, in pixels (HudIsMarkerClick).
static float markerPressX = 0.f;
static float markerPressY = 0.f;
// The graph's zoom from the wheel (HudWheelGraphZoom), for the panel to ease to.
static std::atomic<float> graphZoom{1.f};

void HudSetKeysPanelPosition(float fractionX, float fractionY) { keysPanel.Place(fractionX, fractionY); }

bool HudGetKeysPanelPosition(float* fractionX, float* fractionY) { return keysPanel.GetPlace(fractionX, fractionY); }

void HudSetButtonsPanelPosition(float fractionX, float fractionY) { buttonsPanel.Place(fractionX, fractionY); }

bool HudGetButtonsPanelPosition(float* fractionX, float* fractionY) {
    return buttonsPanel.GetPlace(fractionX, fractionY);
}

static HudControl MainControlAt(float x, float y) {
    std::lock_guard<std::mutex> lock(layoutMutex);
    if (mainLayout.size.x <= 0.f || mainLayout.scale <= 0.f) {
        return HudControl::None;
    }
    return HudControlAt(mainLayout.geometry, (x - mainLayout.position.x) / mainLayout.scale,
                        (y - mainLayout.position.y) / mainLayout.scale);
}

static int MarkerTickAt(float x, float y) {
    std::lock_guard<std::mutex> lock(layoutMutex);
    if (mainLayout.size.x <= 0.f || mainLayout.scale <= 0.f) {
        return -1;
    }
    int i = HudMarkerAt(mainLayout.markers, mainLayout.markerCount, (x - mainLayout.position.x) / mainLayout.scale,
                        (y - mainLayout.position.y) / mainLayout.scale);
    return i >= 0 ? mainLayout.markers[i].tick : -1;
}

// The open menu is drawn over the other panels.
static bool IsInsideOpenMenu(float x, float y) {
    std::lock_guard<std::mutex> lock(layoutMutex);
    const HudRect& menu = mainLayout.geometry.menu;
    float s = mainLayout.scale;
    if (menu.IsEmpty() || s <= 0.f) {
        return false;
    }
    return menu.Contains((x - mainLayout.position.x) / s, (y - mainLayout.position.y) / s);
}

static HudControl ButtonsControlAt(float x, float y) {
    std::lock_guard<std::mutex> lock(layoutMutex);
    float s = buttonsLayout.scale;
    if (buttonsLayout.size.x <= 0.f || s <= 0.f) {
        return HudControl::None;
    }
    float rowY = buttonsLayout.position.y + buttonsLayout.rowTop;
    return HudButtonsPanelControlAt(buttonsLayout.geometry, (x - buttonsLayout.position.x) / s, (y - rowY) / s);
}

static bool DockButtonsPanelIfNear() {
    std::lock_guard<std::mutex> lock(layoutMutex);
    const HudButtonsPanelLayout& b = buttonsLayout;
    float rowRight = b.position.x + b.size.x;
    float rowTop = b.position.y + b.rowTop;
    if (b.size.x <= 0.f || !HudIsNearDock(rowRight, rowTop, b.dockedRight, b.dockedTop, b.scale)) {
        return false;
    }
    buttonsPanel.isPlaced = false;
    return true;
}

// Which panel a point is on, the one drawn on top first.
enum class PanelUnder { None, Main, Menu, Keys, Buttons };

static PanelUnder PanelAt(float x, float y) {
    if (IsInsideOpenMenu(x, y)) {
        return PanelUnder::Menu;
    }
    if (keysPanel.Contains(x, y)) {
        return PanelUnder::Keys;
    }
    if (buttonsPanel.Contains(x, y)) {
        return PanelUnder::Buttons;
    }
    return mainPanel.Contains(x, y) ? PanelUnder::Main : PanelUnder::None;
}

static PanelUnder PanelUnderCursor() {
    float x, y;
    return OverlayGetCursorPositionInWindow(&x, &y) ? PanelAt(x, y) : PanelUnder::None;
}

static HudControl AnyControlAt(float x, float y) {
    switch (PanelAt(x, y)) {
        case PanelUnder::Menu:
        case PanelUnder::Main:
            return MainControlAt(x, y);
        case PanelUnder::Buttons:
            return ButtonsControlAt(x, y);
        default:
            return HudControl::None;
    }
}

static bool IsAnyPanelDragged() { return mainPanel.isDragging || keysPanel.isDragging || buttonsPanel.isDragging; }

static void ResizeGraph(float x) {
    float scale;
    float tickInterval;
    {
        std::lock_guard<std::mutex> lock(layoutMutex);
        scale = mainLayout.scale;
        tickInterval = mainLayout.tickInterval;
    }
    if (scale <= 0.f) {
        return;
    }
    float width = (resizeRight - (x - resizeGrabOffset)) / scale;
    HudSetGraphSeconds(HudGraphSecondsForWidth(width, tickInterval));
}

// The grip let go: the length set by the drag goes to the convar, rounded, so it reads the same in the settings file.
static void FinishResize() {
    float seconds = std::round(HudGraphSeconds() * 100.f) / 100.f;
    HudSetGraphSeconds(seconds);
    char command[48];
    snprintf(command, sizeof(command), "%s %.2f", kHudGraphSecondsSetting, seconds);
    QueueEngineCommand(command);
    Log("HUD: graph_resize released, %.2f s", seconds);
}

// Replay or skip: from the tick on screen (or the one a seek on its way is heading to), then play.
static void Replay(HudControl control) {
    float tickInterval;
    {
        std::lock_guard<std::mutex> lock(layoutMutex);
        tickInterval = mainLayout.tickInterval;
    }
    float seconds = HudReplaySecondsOf(control);
    int tick = playbackTick;
    int target = HudReplayTargetTick(tick, seconds, tickInterval, playbackTotalTicks);
    if (!SeekPlaybackToTick(target)) {
        Log("HUD: %s pressed, no demo playing", HudControlName(control));
        return;
    }
    bool isFast = HudResumeAtMostRealTime(GetHudSnapshot().timeScale);
    Log("HUD: %s pressed at tick %d, seeking to tick %d (%+g s) and playing%s", HudControlName(control), tick, target,
        seconds, isFast ? " at 1x" : "");
}

static void Press(HudControl control) {
    switch (control) {
        case HudControl::ReplayBack:
        case HudControl::ReplayForward:
        case HudControl::ReplayBack5:
        case HudControl::ReplayForward5:
        case HudControl::ReplayBack10:
        case HudControl::ReplayForward10:
            Replay(control);
            break;
        case HudControl::PreviousBadShot:
        case HudControl::NextBadShot:
            // hud_review.cpp has the shots and the tick on screen: it finds the shot and lands on it next frame.
            Log("HUD: %s pressed", HudControlName(control));
            HudRequestBadShotStep(control == HudControl::NextBadShot ? 1 : -1);
            break;
        case HudControl::LanesToggle:
            // Through the convar, like the menu, so it's logged and saved the same way.
            Log("HUD: %s pressed, %s the key lanes", HudControlName(control),
                HudIsOn(HudToggle::KeyLanes) ? "hiding" : "showing");
            QueueEngineCommand(HudFlipCommand(HudToggle::KeyLanes));
            break;
        case HudControl::InfoToggle:
            Log("HUD: %s pressed, %s the shot row", HudControlName(control),
                HudIsOn(HudToggle::ShotInfo) ? "folding" : "showing");
            QueueEngineCommand(HudFlipCommand(HudToggle::ShotInfo));
            break;
        case HudControl::KillerView:
        case HudControl::VictimView:
            Log("HUD: %s pressed", HudControlName(control));
            HudRequestKillView(control == HudControl::VictimView);
            break;
        case HudControl::MenuToggle:
            isMenuOpen = !isMenuOpen;
            Log("HUD: menu %s", isMenuOpen ? "opened" : "closed");
            break;
        case HudControl::MenuKillSheet:
            // hud_review.cpp has the sheet, made when the demo was indexed: it writes it on a thread of its own.
            Log("HUD: %s pressed", HudControlName(control));
            HudRequestKillSheet();
            break;
        default: {
            // A menu row: the setting's convar, so it's logged and saved like the console's.
            HudToggle toggle = HudToggle::KeysPanel;
            std::string command = control == HudControl::MenuStepKills      ? HudStepsCommand(HudStepMode::Kills)
                                  : control == HudControl::MenuStepBadShots ? HudStepsCommand(HudStepMode::BadShots)
                                  : HudToggleOf(control, &toggle)           ? HudFlipCommand(toggle)
                                                                            : "";
            if (!command.empty()) {
                Log("HUD: %s pressed: %s", HudControlName(control), command.c_str());
                QueueEngineCommand(command);
            }
            break;
        }
    }
}

bool HudOverlayMouseDown(float x, float y) {
    PanelUnder under = PanelAt(x, y);
    if (under == PanelUnder::None) {
        return false;
    }
    // While the menu is open, a press anywhere else on the panels only closes it.
    if (isMenuOpen && under != PanelUnder::Menu &&
        !(under == PanelUnder::Main && MainControlAt(x, y) == HudControl::MenuToggle)) {
        isMenuOpen = false;
        Log("HUD: menu closed");
        return true;
    }
    if (under == PanelUnder::Keys) {
        keysPanel.Grab(x, y);
        return true;
    }
    if (under == PanelUnder::Buttons) {
        HudControl control = ButtonsControlAt(x, y);
        if (control != HudControl::None) {
            activeControl = control;
        } else {
            buttonsPanel.Grab(x, y);
        }
        return true;
    }

    HudControl control = MainControlAt(x, y);
    if (control != HudControl::None) {
        activeControl = control;
        if (control == HudControl::GraphResize) {
            resizeGrabOffset = x - mainPanel.left;
            resizeRight = mainPanel.left + mainPanel.width;
            Log("HUD: graph_resize grabbed at %.2f s", HudGraphSeconds());
        }
        return true;
    }
    // A shot on the graph: a click plays into it (on release, if still on it).
    int markerTick = MarkerTickAt(x, y);
    if (markerTick >= 0) {
        activeMarkerTick = markerTick;
        activeControl = HudControl::ShotMarker;
        markerPressX = x;
        markerPressY = y;
        return true;
    }
    mainPanel.Grab(x, y);
    return true;
}

bool HudOverlayMouseMove(float x, float y, bool isLeftButtonHeld) {
    // The game owns the mouse capture, so a release outside of the window can be missed: a drag ends, a button isn't
    // pressed, a stretch keeps its length.
    float fractionX = 0.f;
    float fractionY = 0.f;
    if (keysPanel.isDragging) {
        if (!isLeftButtonHeld) {
            keysPanel.isDragging = false;
            return false;
        }
        if (DragTo(keysPanel, x, y, 0.f, &fractionX, &fractionY)) {
            keysPanel.Place(fractionX, fractionY);
        }
        return true;
    }
    if (buttonsPanel.isDragging) {
        if (!isLeftButtonHeld) {
            buttonsPanel.isDragging = false;
            return false;
        }
        float rowTop;
        {
            std::lock_guard<std::mutex> lock(layoutMutex);
            rowTop = buttonsLayout.rowTop;
        }
        if (DragTo(buttonsPanel, x, y, rowTop, &fractionX, &fractionY)) {
            buttonsPanel.Place(fractionX, fractionY);
        }
        return true;
    }

    HudControl active = activeControl;
    if (active != HudControl::None) {
        if (!isLeftButtonHeld) {
            activeControl = HudControl::None;
            if (active == HudControl::GraphResize) {
                FinishResize();
            }
            return false;
        }
        if (active == HudControl::GraphResize) {
            ResizeGraph(x);
        }
        return true;
    }

    if (mainPanel.isDragging) {
        if (!isLeftButtonHeld) {
            mainPanel.isDragging = false;
            return false;
        }
        if (DragTo(mainPanel, x, y, 0.f, &fractionX, &fractionY)) {
            SetButtonsOverlayPosition(fractionX, fractionY);
        }
        return true;
    }
    return false;
}

bool HudOverlayMouseUp(float x, float y) {
    if (keysPanel.isDragging.exchange(false)) {
        if (keysPanel.hasMoved) {
            Log("HUD: keys panel dropped at %.3f %.3f", (float)keysPanel.fractionX, (float)keysPanel.fractionY);
        }
        return true;
    }
    if (buttonsPanel.isDragging.exchange(false)) {
        if (buttonsPanel.hasMoved) {
            if (DockButtonsPanelIfNear()) {
                Log("HUD: buttons panel docked on the main panel");
            } else {
                Log("HUD: buttons panel dropped at %.3f %.3f", (float)buttonsPanel.fractionX,
                    (float)buttonsPanel.fractionY);
            }
        }
        return true;
    }
    HudControl active = activeControl.exchange(HudControl::None);
    if (active == HudControl::GraphResize) {
        ResizeGraph(x);
        FinishResize();
        return true;
    }
    if (active == HudControl::ShotMarker) {
        int tick = activeMarkerTick.exchange(-1);
        float scale;
        {
            std::lock_guard<std::mutex> lock(layoutMutex);
            scale = mainLayout.scale > 0.f ? mainLayout.scale : 1.f;
        }
        if (tick >= 0 && HudIsMarkerClick(markerPressX / scale, markerPressY / scale, x / scale, y / scale)) {
            Log("HUD: shot_marker pressed, the shot at tick %d", tick);
            HudRequestShotReplay(tick);
        }
        return true;
    }
    if (active != HudControl::None) {
        if (AnyControlAt(x, y) == active) {
            Press(active);
        }
        return true;
    }
    return mainPanel.isDragging.exchange(false);
}

bool HudOverlayMouseWheel(float x, float y, float notches) {
    if (PanelAt(x, y) != PanelUnder::Main || IsAnyPanelDragged() || activeControl != HudControl::None) {
        return false;
    }
    int windowTicks = 0;
    float tickInterval = 0.f;
    {
        std::lock_guard<std::mutex> lock(layoutMutex);
        float s = mainLayout.scale;
        if (mainLayout.size.x <= 0.f || s <= 0.f ||
            !mainLayout.geometry.graphArea.Contains((x - mainLayout.position.x) / s, (y - mainLayout.position.y) / s)) {
            return false;
        }
        windowTicks = mainLayout.geometry.windowTicks;
        tickInterval = mainLayout.tickInterval;
    }
    float zoom = HudWheelGraphZoom(graphZoom, notches, windowTicks, tickInterval);
    if (zoom != graphZoom) {
        graphZoom = zoom;
        Log("HUD: graph zoom %.2fx, %.2f s shown", zoom,
            (windowTicks - 1) / zoom * HudTickIntervalOrDefault(tickInterval));
    }
    // At either end too: the wheel over the graph is the graph's.
    return true;
}

void HudOverlayCancelDrag() {
    mainPanel.isDragging = false;
    keysPanel.isDragging = false;
    buttonsPanel.isDragging = false;
    if (activeControl.exchange(HudControl::None) == HudControl::GraphResize) {
        FinishResize();
    }
}

bool HudOverlayIsMouseBusy(bool isOverlayOn) {
    if (IsAnyPanelDragged() || activeControl != HudControl::None) {
        return true;
    }
    return isOverlayOn && PanelUnderCursor() != PanelUnder::None;
}

// A panel lights up while it's dragged, or while the cursor is on it with nothing else going on: only the one the
// cursor would move, and not the buttons panel while one of its own buttons is under the cursor (that lights up
// instead).
static bool IsHighlighted(const Panel& panel, PanelUnder which, PanelUnder under, HudControl underButtons) {
    if (panel.isDragging) {
        return true;
    }
    bool isIdle = !IsAnyPanelDragged() && (which == PanelUnder::Main || activeControl == HudControl::None);
    return isIdle && under == which && (which != PanelUnder::Buttons || underButtons == HudControl::None);
}

void HudOverlayDrawFrame(float width, float height, bool isShown) {
    ImVec2 displaySize = ImVec2(width, height);
    displayWidth = width;
    displayHeight = height;
    if (!isShown) {
        // Empty rects, so hidden panels stop swallowing the mouse. The menu comes back closed.
        isMenuOpen = false;
        mainPanel.Publish(ImVec2(), ImVec2());
        keysPanel.Publish(ImVec2(), ImVec2());
        buttonsPanel.Publish(ImVec2(), ImVec2());
        std::lock_guard<std::mutex> lock(layoutMutex);
        mainLayout = HudPanelLayout();
        buttonsLayout = HudButtonsPanelLayout();
        return;
    }

    float cursorX = 0.f;
    float cursorY = 0.f;
    bool isMouseUsable = OverlayGetCursorPositionInWindow(&cursorX, &cursorY);
    // Only the panel on top under the cursor lights up what's under it (last frame's rects).
    PanelUnder under = isMouseUsable ? PanelAt(cursorX, cursorY) : PanelUnder::None;
    HudControl underButtons = under == PanelUnder::Buttons ? ButtonsControlAt(cursorX, cursorY) : HudControl::None;

    float fractionX = 0.f;
    float fractionY = 0.f;
    GetButtonsOverlayPosition(&fractionX, &fractionY);
    HudPanelStyle style = {fractionX, fractionY, IsHighlighted(mainPanel, PanelUnder::Main, under, underButtons),
                           GetOverlayBackgroundOpacity(), GetOverlayScale()};
    style.isMouseUsable = isMouseUsable;
    style.cursorX = cursorX;
    style.cursorY = cursorY;
    style.activeControl = activeControl;
    style.activeMarkerTick = activeMarkerTick;
    if (!isMouseUsable) {
        isMenuOpen = false;
    }
    style.isMenuOpen = isMenuOpen;
    style.hasCursor = under == PanelUnder::Main || under == PanelUnder::Menu;
    style.graphZoom = graphZoom;
    HudPanelLayout drawn = DrawHudPanel(style, displaySize);
    mainPanel.Publish(drawn.position, drawn.size);

    HudButtonsPanelStyle buttonsStyle = {
        buttonsPanel.fractionX,        buttonsPanel.fractionY,
        !buttonsPanel.isPlaced,        IsHighlighted(buttonsPanel, PanelUnder::Buttons, under, underButtons),
        GetOverlayBackgroundOpacity(), GetOverlayScale()};
    buttonsStyle.isMouseUsable = isMouseUsable;
    buttonsStyle.hasCursor = under == PanelUnder::Buttons;
    buttonsStyle.cursorX = cursorX;
    buttonsStyle.cursorY = cursorY;
    buttonsStyle.activeControl = activeControl;
    HudButtonsPanelLayout buttons = DrawHudButtonsPanel(buttonsStyle, drawn, displaySize);
    buttonsPanel.Publish(buttons.position, buttons.size);

    HudKeysPanelStyle keysStyle = {keysPanel.fractionX, keysPanel.fractionY, !keysPanel.isPlaced,
                                   IsHighlighted(keysPanel, PanelUnder::Keys, under, underButtons), GetOverlayScale()};
    HudKeysPanelLayout keys = DrawHudKeysPanel(keysStyle, drawn, displaySize);
    keysPanel.Publish(keys.position, keys.size);
    {
        std::lock_guard<std::mutex> lock(layoutMutex);
        mainLayout = drawn;
        buttonsLayout = buttons;
    }
    // Last, over the other panels.
    DrawHudPanelMenu(style, drawn);
}
