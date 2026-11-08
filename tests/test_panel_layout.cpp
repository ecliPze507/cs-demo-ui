#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <set>
#include <string>

#include "hud_panel_layout.h"
#include "hud_speed_history.h"

// The tester's changelog v1 (5 Nov 2026), item by item: 1 the graph stretches to show more time, 2 the keyboard is a
// W / A S D / WALK DUCK JUMP cluster with the mouse beside it, 3 the first-shot count is gone (hud_panel.cpp draws no
// such row; nothing to lay out), 4 the key lanes collapse, 5 replay and skip 2 s. Changelog v2 (5 Nov 2026): the
// keyboard moves to a panel of its own.

static HudPanelGeometry Layout(float seconds, bool lanes = true, float interval = 1.f / 64.f) {
    HudPanelOptions options;
    options.graphSeconds = seconds;
    options.tickInterval = interval;
    options.showsLanes = lanes;
    return HudPanelLayoutFor(options);
}

static float Middle(const HudRect& r, bool isX) { return isX ? (r.x0 + r.x1) * 0.5f : (r.y0 + r.y1) * 0.5f; }

TEST_CASE("Default layout is the original panel: 360 wide, 2 s across 128 ticks, same rows") {
    HudPanelGeometry g = Layout(kHudGraphMinSeconds, true);
    CHECK(g.width == doctest::Approx(360.f));
    CHECK(g.right == doctest::Approx(354.f));
    CHECK(g.plotLeft == doctest::Approx(56.f));
    CHECK(g.barLeft == doctest::Approx(56.f));
    CHECK(g.windowTicks == 128);
    CHECK(g.windowSeconds == doctest::Approx(2.f));
    CHECK(g.graphTop == 106.f);
    CHECK(g.graphBottom == 166.f);
    CHECK(g.lanesTop == 170.f);
    CHECK(g.lanesBottom == 224.f);
    CHECK(g.axisBaseline == 236.f);
    CHECK(g.shotTop == 242.f);
    CHECK(g.height == doctest::Approx(284.f));
    // The readout and the shot row's lines, where hud_panel.cpp drew them before they could be turned off.
    CHECK(g.headerBaseline == 14.f);
    CHECK(g.wordBaseline == 40.f);
    CHECK(g.distanceBaseline == 61.f);
    CHECK(g.numberBaseline == 62.f);
    CHECK(g.barTop == 82.f);
    CHECK(g.hasAxis);
    CHECK(g.verdictBaseline == 259.f);
    CHECK(g.shotLineBaseline == 276.f);
}

// The parts the menu turns off (8 Nov 2026, for Jeff's video): each closes up.
static HudPanelOptions Parts(bool header, bool speed, bool distance, bool tagged) {
    HudPanelOptions options;
    options.showsHeader = header;
    options.showsSpeed = speed;
    options.showsDistance = distance;
    options.showsTagged = tagged;
    return options;
}

TEST_CASE("Parts off: without the top line the readout moves up, clear of the menu's ≡") {
    HudPanelGeometry all = HudPanelLayoutFor(HudPanelOptions());
    HudPanelGeometry g = HudPanelLayoutFor(Parts(false, true, true, true));
    CHECK(g.wordBaseline == doctest::Approx(24.f));
    CHECK(g.numberBaseline == doctest::Approx(46.f));
    CHECK(g.barTop == doctest::Approx(66.f));
    CHECK(all.height - g.height == doctest::Approx(16.f));
    // "U/S" at the right starts under the ≡.
    CHECK(g.numberBaseline - 10.f > g.menuToggle.y1);

    // The distance alone: one line, at the right, under the ≡.
    HudPanelGeometry distance = HudPanelLayoutFor(Parts(false, false, true, false));
    CHECK(distance.distanceBaseline - 10.f > distance.menuToggle.y1);
    CHECK(distance.barTop < all.barTop);

    // Nothing above the bar: the ≡'s room stays, the same as under the top line.
    HudPanelGeometry bare = HudPanelLayoutFor(Parts(false, false, false, false));
    CHECK(bare.barTop == HudPanelLayoutFor(Parts(true, false, false, false)).barTop);
    CHECK(bare.barTop >= bare.menuToggle.y1);
}

TEST_CASE("Parts off: every mix of the readout's parts closes up and keeps the graph's width") {
    HudPanelGeometry all = HudPanelLayoutFor(HudPanelOptions());
    for (int mix = 0; mix < 16; mix++) {
        bool header = (mix & 1) != 0, speed = (mix & 2) != 0, distance = (mix & 4) != 0, tagged = (mix & 8) != 0;
        CAPTURE(mix);
        HudPanelGeometry g = HudPanelLayoutFor(Parts(header, speed, distance, tagged));
        CHECK(g.height <= all.height);
        CHECK(g.width == all.width);
        CHECK(g.plotLeft == all.plotLeft);
        CHECK(g.graphBottom - g.graphTop == doctest::Approx(60.f));
        CHECK(g.graphTop - g.barTop == doctest::Approx(24.f));
        // Text stays inside the panel: the state word's and TAGGED's capitals, the speed's 60.
        CHECK(g.wordBaseline - 13.f >= 0.f);
        if (speed) {
            CHECK(g.numberBaseline - 43.f >= 0.f);
        }
        // Without the top line nothing at the right starts above the ≡'s bottom. The bar's limit mark stands up a third
        // of the way along, away from it.
        if (!header) {
            CHECK(g.barTop >= g.menuToggle.y1);
            if (speed) {
                CHECK(g.numberBaseline - 10.f > g.menuToggle.y1);
            } else if (distance) {
                CHECK(g.distanceBaseline - 10.f > g.menuToggle.y1);
            }
        }
        // The distance sits on the bar's side of the word line, above the bar's limit mark.
        if (distance) {
            CHECK(g.distanceBaseline >= g.wordBaseline);
            CHECK(g.distanceBaseline + 4.f < g.barTop - 4.f);
        }
    }
    // Less shown, never taller.
    CHECK(HudPanelLayoutFor(Parts(true, false, true, false)).height < all.height);
    CHECK(HudPanelLayoutFor(Parts(true, false, false, false)).height <
          HudPanelLayoutFor(Parts(true, false, true, false)).height);
    // TAGGED keeps both lines' room while it's on, so the panel doesn't jump when a hit slows the player.
    CHECK(HudPanelLayoutFor(Parts(true, false, false, true)).height == all.height);
}

TEST_CASE("Parts off: the time axis and the shot row's lines close up") {
    HudPanelGeometry all = HudPanelLayoutFor(HudPanelOptions());
    HudPanelOptions options;
    options.showsAxis = false;
    HudPanelGeometry noAxis = HudPanelLayoutFor(options);
    CHECK_FALSE(noAxis.hasAxis);
    CHECK(noAxis.shotTop == doctest::Approx(noAxis.plotBottom + 6.f));
    CHECK(all.height - noAxis.height == doctest::Approx(12.f));
    CHECK(noAxis.graphArea.y1 == doctest::Approx(noAxis.plotBottom + 3.f));
    CHECK(noAxis.graphArea.y1 < noAxis.verdictBaseline - 13.f);

    options = HudPanelOptions();
    options.showsVerdict = false;
    HudPanelGeometry noVerdict = HudPanelLayoutFor(options);
    CHECK(noVerdict.shotLineBaseline == doctest::Approx(noVerdict.shotTop + 17.f));
    CHECK(all.height - noVerdict.height == doctest::Approx(17.f));

    options.showsShotLine = false;
    CHECK(HudPanelLayoutFor(options).height == doctest::Approx(all.shotTop + 8.f));  // the punch strip alone
    options.showsPunchStrip = false;
    CHECK(HudPanelLayoutFor(options).height == doctest::Approx(all.shotTop));  // no shot row

    options = HudPanelOptions();
    options.showsShotLine = false;
    options.showsPunchStrip = false;
    // The verdict alone keeps the row's foot under it.
    CHECK(HudPanelLayoutFor(options).height == doctest::Approx(all.verdictBaseline + 8.f));
}

TEST_CASE("INFO folds the shot row away, its toggle under the graph's left; the panel keeps room for it") {
    // Jeff's change list, 8 Nov 2026: the shot row "can take the whole screen for no reason", one click hides it.
    HudPanelGeometry open = HudPanelLayoutFor(HudPanelOptions());
    HudPanelOptions options;
    options.showsShotInfo = false;
    HudPanelGeometry folded = HudPanelLayoutFor(options);
    CHECK(open.hasShotInfo);
    CHECK_FALSE(folded.hasShotInfo);
    CHECK(folded.height == doctest::Approx(open.shotTop));
    CHECK(open.height - folded.height == doctest::Approx(2.f * 17.f + 8.f));
    // The graph and the lanes stay where they were.
    CHECK(folded.graphTop == open.graphTop);
    CHECK(folded.plotBottom == open.plotBottom);
    options.showsAxis = false;
    options.showsLanes = false;
    HudPanelGeometry bare = HudPanelLayoutFor(options);
    for (const HudPanelGeometry* g : {&open, &folded, &bare}) {
        CHECK(g->infoToggle.x1 <= g->plotLeft);
        CHECK(g->infoToggle.y0 > g->plotBottom);
        CHECK(g->infoToggle.y1 <= g->height);
        CHECK(HudControlAt(*g, Middle(g->infoToggle, true), Middle(g->infoToggle, false)) == HudControl::InfoToggle);
        // Clear of the KEYS toggle and the grip above it.
        CHECK(g->infoToggle.y0 > g->lanesToggle.y1);
        CHECK(g->infoToggle.y0 > g->resizeHandle.y1);
    }
}

TEST_CASE("Item 1: a longer window widens the panel to the left at the same room per second") {
    HudPanelGeometry two = Layout(2.f);
    HudPanelGeometry six = Layout(6.f);
    HudPanelGeometry ten = Layout(10.f);
    CHECK(six.windowTicks == 384);
    CHECK(ten.windowTicks == 640);
    CHECK(ten.windowSeconds == doctest::Approx(10.f));
    CHECK(six.tickStep == doctest::Approx(two.tickStep));
    float perSecondTwo = (two.right - two.plotLeft) / (two.windowTicks - 1);
    float perSecondSix = (six.right - six.plotLeft) / (six.windowTicks - 1);
    CHECK(perSecondSix == doctest::Approx(perSecondTwo));
    // 4 more seconds, 256 more ticks, at the original 298 units per 127 ticks.
    CHECK(six.width - two.width == doctest::Approx(256.f * 298.f / 127.f));
    // Only the graph stretches: the readout, the bar and the rows below keep their place from the right edge.
    CHECK(six.right - six.barLeft == doctest::Approx(two.right - two.barLeft));
    CHECK(six.height == doctest::Approx(two.height));
    CHECK(six.shotTop == two.shotTop);
}

TEST_CASE("Item 1: the window is clamped to 2..10 s and to what the history keeps") {
    CHECK(HudClampGraphSeconds(1.f) == kHudGraphMinSeconds);
    CHECK(HudClampGraphSeconds(25.f) == kHudGraphMaxSeconds);
    CHECK(HudClampGraphSeconds(std::numeric_limits<float>::quiet_NaN()) == kHudGraphMinSeconds);
    CHECK(Layout(25.f).windowTicks == 640);
    CHECK(Layout(0.f).windowTicks == 128);
    // A 128-tick demo: 10 s would be 1280 ticks, the history holds 640 (5 s).
    HudPanelGeometry fast = Layout(10.f, true, 1.f / 128.f);
    CHECK(fast.windowTicks == kHudHistoryTicks);
    CHECK(fast.windowSeconds == doctest::Approx(5.f));
    // A bad tick interval counts as 64 ticks.
    CHECK(Layout(2.f, true, 0.f).windowTicks == 128);
}

TEST_CASE("Item 1: dragging the edge to a width gives back the seconds of that width") {
    for (float seconds : {2.f, 3.5f, 6.f, 8.25f, 10.f}) {
        HudPanelGeometry g = Layout(seconds);
        CAPTURE(seconds);
        CHECK(HudGraphSecondsForWidth(g.width, 1.f / 64.f) == doctest::Approx(seconds).epsilon(0.01));
    }
    CHECK(HudGraphSecondsForWidth(100.f, 1.f / 64.f) == kHudGraphMinSeconds);
    CHECK(HudGraphSecondsForWidth(5000.f, 1.f / 64.f) == kHudGraphMaxSeconds);
    // Wider is longer.
    CHECK(HudGraphSecondsForWidth(800.f, 1.f / 64.f) > HudGraphSecondsForWidth(600.f, 1.f / 64.f));
}

TEST_CASE("Graph zoom: the wheel from the whole window down to 0.25 s, the panel the same size") {
    const float interval = 1.f / 64.f;
    // 2 s is 128 ticks, 127 steps; 0.25 s is 16 steps.
    CHECK(HudGraphMaxZoom(128, interval) == doctest::Approx(127.f / 16.f));
    CHECK(HudGraphMaxZoom(640, interval) == doctest::Approx(639.f / 16.f));
    CHECK(HudGraphMaxZoom(10, interval) == 1.f);  // shorter than 0.25 s already
    CHECK(HudClampGraphZoom(0.5f, 128, interval) == 1.f);
    CHECK(HudClampGraphZoom(std::numeric_limits<float>::quiet_NaN(), 128, interval) == 1.f);
    CHECK(HudClampGraphZoom(100.f, 128, interval) == doctest::Approx(127.f / 16.f));
    // A notch in is 1.25 times, out the same back; out from 1 stays 1, in past the most stays there.
    CHECK(HudWheelGraphZoom(1.f, 1.f, 128, interval) == doctest::Approx(1.25f));
    CHECK(HudWheelGraphZoom(1.25f, -1.f, 128, interval) == doctest::Approx(1.f));
    CHECK(HudWheelGraphZoom(1.f, -3.f, 128, interval) == 1.f);
    CHECK(HudWheelGraphZoom(7.9f, 2.f, 128, interval) == doctest::Approx(127.f / 16.f));

    HudPanelOptions options;
    options.tickInterval = interval;
    HudPanelGeometry whole = HudPanelLayoutFor(options);
    options.zoom = 4.f;
    HudPanelGeometry zoomed = HudPanelLayoutFor(options);
    CHECK(whole.zoom == 1.f);
    CHECK(whole.shownSteps == 127.f);
    CHECK(whole.shownTicks == 128);
    CHECK(zoomed.zoom == 4.f);
    CHECK(zoomed.shownSteps == doctest::Approx(31.75f));
    CHECK(zoomed.shownTicks == 34);  // the steps shown, the newest and one off the left edge
    CHECK(zoomed.windowTicks == 128);
    CHECK(zoomed.width == whole.width);
    CHECK(zoomed.height == whole.height);
    // The wheel works over the graph and its lanes and axis.
    CHECK(zoomed.graphArea.x0 == zoomed.plotLeft);
    CHECK(zoomed.graphArea.x1 == zoomed.right);
    CHECK(zoomed.graphArea.y0 == zoomed.graphTop);
    CHECK(zoomed.graphArea.y1 > zoomed.axisBaseline);
}

TEST_CASE("Graph zoom: eased over about a tenth of a second, the axis' lines closer as it zooms") {
    CHECK(HudEaseGraphZoom(1.f, 4.f, 0.f) == 4.f);  // no time: there at once
    float step = HudEaseGraphZoom(1.f, 4.f, 1.f / 60.f);
    CHECK(step > 1.f);
    CHECK(step < 4.f);
    float shown = 1.f;
    for (int frame = 0; frame < 9; frame++) {  // 0.15 s at 60 fps
        shown = HudEaseGraphZoom(shown, 4.f, 1.f / 60.f);
    }
    CHECK(shown > 3.5f);
    for (int frame = 0; frame < 60; frame++) {
        shown = HudEaseGraphZoom(shown, 4.f, 1.f / 60.f);
    }
    CHECK(shown == 4.f);  // stops moving
    CHECK(HudEaseGraphZoom(4.f, 1.f, 1.f) == 1.f);
    CHECK(HudEaseGraphZoom(std::numeric_limits<float>::quiet_NaN(), 2.f, 1.f / 60.f) == 2.f);

    CHECK(HudGraphGridSeconds(1.f) == 1.f);
    CHECK(HudGraphGridSeconds(2.f) == 0.5f);
    CHECK(HudGraphGridSeconds(4.f) == 0.25f);
    CHECK(HudGraphGridSeconds(7.9f) == 0.1f);
    CHECK(HudGraphGridSeconds(16.f) == 0.05f);  // a 10 s graph zooms that far
}

TEST_CASE("Item 1: the grip is on the panel's left edge, along the graph and lanes, wherever that edge is") {
    for (float seconds : {2.f, 7.f}) {
        HudPanelGeometry g = Layout(seconds);
        CHECK(g.resizeHandle.x0 == 0.f);
        CHECK(g.resizeHandle.y0 == g.graphTop);
        CHECK(g.resizeHandle.y1 == g.plotBottom);
        CHECK(HudControlAt(g, 5.f, 150.f) == HudControl::GraphResize);
        CHECK(HudControlAt(g, 5.f, 60.f) == HudControl::None);  // above the graph: moves the panel
    }
}

TEST_CASE("Item 2: keyboard cluster is W / A S D / WALK DUCK JUMP, mouse buttons on the right") {
    HudKeysPanelGeometry panel = HudKeysPanelLayoutFor();
    const HudKeyCap* keys = panel.keys;
    auto find = [&](const char* label) -> const HudKeyCap& {
        for (const HudKeyCap& key : panel.keys) {
            if (std::string(key.key.label) == label) {
                return key;
            }
        }
        FAIL("no key " << label);
        return keys[0];
    };
    const HudKeyCap& w = find("W");
    const HudKeyCap& a = find("A");
    const HudKeyCap& s = find("S");
    const HudKeyCap& d = find("D");
    const HudKeyCap& walk = find("WALK");
    const HudKeyCap& duck = find("DUCK");
    const HudKeyCap& jump = find("JUMP");
    const HudKeyCap& left = find("L");
    const HudKeyCap& right = find("R");

    // Our action names, not the tester's SHIFT / CTRL / SPACE.
    for (const HudKeyCap& key : panel.keys) {
        CHECK(std::string(key.key.label) != "SHIFT");
        CHECK(std::string(key.key.label) != "CTRL");
        CHECK(std::string(key.key.label) != "SPACE");
    }

    // Three rows, top to bottom.
    CHECK(w.y < a.y);
    CHECK(a.y == s.y);
    CHECK(s.y == d.y);
    CHECK(d.y < walk.y);
    CHECK(walk.y == duck.y);
    CHECK(duck.y == jump.y);
    // W right above S; A S D and WALK DUCK JUMP left to right; the middle row centered over the bottom one.
    CHECK(w.x == s.x);
    CHECK(a.x < s.x);
    CHECK(s.x < d.x);
    CHECK(walk.x < duck.x);
    CHECK(duck.x < jump.x);
    CHECK((a.x + d.x + d.width) * 0.5f == doctest::Approx((walk.x + jump.x + jump.width) * 0.5f));
    // The mouse: both buttons right of every key, level with A S D.
    for (const HudKeyCap& key : panel.keys) {
        if (!key.key.isMouse) {
            CHECK(key.x + key.width < left.x);
        }
    }
    CHECK(left.key.isMouse);
    CHECK(right.key.isMouse);
    CHECK(left.x < right.x);
    CHECK(left.y == s.y);
    CHECK(right.y == s.y);
    // Inside the panel with the same margin all round (room for the shadow and the hover outline), none overlapping.
    float margin = walk.x;
    CHECK(margin > 0.f);
    CHECK(w.y == doctest::Approx(margin));
    CHECK(panel.width - (right.x + right.width) == doctest::Approx(margin));
    CHECK(panel.height - (jump.y + jump.height) == doctest::Approx(margin));
    for (int i = 0; i < kHudKeyCaps; i++) {
        CHECK(keys[i].x >= 0.f);
        CHECK(keys[i].y >= 0.f);
        CHECK(keys[i].x + keys[i].width <= panel.width);
        CHECK(keys[i].y + keys[i].height <= panel.height);
        for (int j = i + 1; j < kHudKeyCaps; j++) {
            bool isApart = keys[i].x + keys[i].width <= keys[j].x || keys[j].x + keys[j].width <= keys[i].x ||
                           keys[i].y + keys[i].height <= keys[j].y || keys[j].y + keys[j].height <= keys[i].y;
            CAPTURE(keys[i].key.label);
            CAPTURE(keys[j].key.label);
            CHECK(isApart);
        }
    }
}

TEST_CASE("Changelog v2: the keys are a panel of their own, the main panel ends at the shot row") {
    // Same main panel whatever the keyboard setting: the convar now only shows or hides the keys panel.
    CHECK(Layout(2.f, true).height == doctest::Approx(284.f));
    CHECK(Layout(2.f, false).height == doctest::Approx(284.f - (224.f - 166.f)));
    HudKeysPanelGeometry keys = HudKeysPanelLayoutFor();
    // Smaller than the main panel, and the caps rounded but still keys, not pills.
    CHECK(keys.width < 360.f * 0.75f);
    CHECK(keys.height < 284.f * 0.5f);
    CHECK(keys.keyRadius > 0.f);
    CHECK(keys.keyRadius * 2.f < keys.keys[0].height * 0.5f);
}

TEST_CASE("Changelog v2: docked, the keys panel sits under the main panel, right edges lined up, on the display") {
    HudRect main = {1500.f, 400.f, 1880.f, 700.f};
    HudRect docked = HudDockedKeysPanel(main, 220.f, 100.f, 2.f, 1920.f, 1080.f);
    CHECK(docked.x1 == doctest::Approx(main.x1));
    CHECK(docked.y0 == doctest::Approx(main.y1 + 2.f));
    CHECK(docked.x1 - docked.x0 == doctest::Approx(220.f));
    CHECK(docked.y1 - docked.y0 == doctest::Approx(100.f));

    // No room below: right above the main panel instead.
    HudRect low = {1500.f, 900.f, 1880.f, 1060.f};
    HudRect above = HudDockedKeysPanel(low, 220.f, 100.f, 2.f, 1920.f, 1080.f);
    CHECK(above.y1 == doctest::Approx(low.y0 - 2.f));

    // A main panel as tall as the display: no room either way, the keys stay on screen over its bottom.
    HudRect tall = {1500.f, 0.f, 1880.f, 1080.f};
    HudRect over = HudDockedKeysPanel(tall, 220.f, 100.f, 2.f, 1920.f, 1080.f);
    CHECK(over.y1 == doctest::Approx(1080.f));
    CHECK(over.y0 >= 0.f);

    // A main panel narrower than the keys panel at the left edge: kept on the display.
    HudRect left = {0.f, 100.f, 150.f, 300.f};
    HudRect clamped = HudDockedKeysPanel(left, 220.f, 100.f, 2.f, 1920.f, 1080.f);
    CHECK(clamped.x0 == doctest::Approx(0.f));

    // A display smaller than the panel keeps its top left on it.
    HudRect tiny = HudDockedKeysPanel(main, 220.f, 100.f, 2.f, 200.f, 80.f);
    CHECK(tiny.x0 == doctest::Approx(0.f));
    CHECK(tiny.y0 == doctest::Approx(0.f));
}

TEST_CASE("Item 4: hidden lanes fold the panel up to the graph, the KEYS toggle stays by the graph") {
    HudPanelGeometry shown = Layout(2.f, true);
    HudPanelGeometry hidden = Layout(2.f, false);
    CHECK(shown.hasLanes);
    CHECK_FALSE(hidden.hasLanes);
    CHECK(hidden.plotBottom == hidden.graphBottom);
    CHECK(shown.plotBottom == shown.lanesBottom);
    CHECK(shown.height - hidden.height == doctest::Approx(224.f - 166.f));
    CHECK(hidden.axisBaseline == doctest::Approx(166.f + 12.f));
    // Same place either way, left of the graph's bottom, over the lane labels.
    CHECK(hidden.lanesToggle.x0 == shown.lanesToggle.x0);
    CHECK(hidden.lanesToggle.y0 == shown.lanesToggle.y0);
    CHECK(shown.lanesToggle.x1 <= shown.plotLeft);
    CHECK(shown.lanesToggle.y1 <= shown.lanesTop);
    CHECK(HudControlAt(shown, Middle(shown.lanesToggle, true), Middle(shown.lanesToggle, false)) ==
          HudControl::LanesToggle);
    CHECK(HudControlAt(hidden, Middle(hidden.lanesToggle, true), Middle(hidden.lanesToggle, false)) ==
          HudControl::LanesToggle);
}

TEST_CASE("Item 5: replay buttons in the buttons panel, back then forward; the main panel keeps its own controls") {
    HudButtonsPanelGeometry b = HudButtonsPanelLayoutFor(HudButtonsPanelOptions());
    // Jeff's change list, 8 Nov 2026: -2 +2 in the row, -5 +5 and -10 +10 stacked above it in the same columns.
    CHECK(kHudReplaySeconds[0] == 2.f);
    CHECK(kHudReplaySeconds[1] == 5.f);
    CHECK(kHudReplaySeconds[2] == 10.f);
    CHECK(b.replayForward[0].y1 <= b.rowHeight);
    for (int row = 0; row < kHudReplayRows; row++) {
        CAPTURE(row);
        const HudRect& back = b.replayBack[row];
        const HudRect& forward = b.replayForward[row];
        CHECK(back.x1 < forward.x0);
        CHECK(back.y0 == forward.y0);
        CHECK(back.x0 >= 0.f);
        CHECK(back.x0 == b.replayBack[0].x0);
        CHECK(forward.x1 == b.replayForward[0].x1);
        CHECK(HudButtonsPanelControlAt(b, Middle(back, true), Middle(back, false)) == HudReplayControl(row, true));
        CHECK(HudButtonsPanelControlAt(b, Middle(forward, true), Middle(forward, false)) ==
              HudReplayControl(row, false));
        // Between them: no control, so a press there moves the panel.
        CHECK(HudButtonsPanelControlAt(b, (back.x1 + forward.x0) * 0.5f, Middle(back, false)) == HudControl::None);
        for (bool isBack : {true, false}) {
            int foundRow = -1;
            bool foundBack = !isBack;
            CHECK(HudReplayOf(HudReplayControl(row, isBack), &foundRow, &foundBack));
            CHECK(foundRow == row);
            CHECK(foundBack == isBack);
            CHECK(HudReplaySecondsOf(HudReplayControl(row, isBack)) == (isBack ? -1.f : 1.f) * kHudReplaySeconds[row]);
        }
        if (row > 0) {
            // Stacked upward, apart, and inside what the panel draws above its row.
            CHECK(back.y1 < b.replayBack[row - 1].y0);
            CHECK(back.y0 >= -b.AboveHeight());
        }
    }
    int row = -1;
    bool isBack = false;
    CHECK_FALSE(HudReplayOf(HudControl::LanesToggle, &row, &isBack));
    CHECK(HudReplaySecondsOf(HudControl::LanesToggle) == 0.f);
    for (float seconds : {2.f, 9.f}) {
        HudPanelGeometry g = Layout(seconds);
        CAPTURE(seconds);
        // Over the readout: no control.
        CHECK(HudControlAt(g, g.right - 20.f, 50.f) == HudControl::None);
        // Where the replay buttons were: the top line now, no control.
        CHECK(HudControlAt(g, g.plotLeft + 10.f, 14.f) == HudControl::None);
    }
    // No two of the main panel's controls overlap.
    HudPanelGeometry g = Layout(2.f);
    const HudRect* rects[] = {&g.menuToggle, &g.lanesToggle, &g.resizeHandle, &g.infoToggle};
    for (int i = 0; i < 4; i++) {
        for (int j = i + 1; j < 4; j++) {
            bool isApart = rects[i]->x1 < rects[j]->x0 || rects[j]->x1 < rects[i]->x0 || rects[i]->y1 < rects[j]->y0 ||
                           rects[j]->y1 < rects[i]->y0;
            CHECK(isApart);
        }
    }
}

TEST_CASE("Item 5: replay goes 2, 5 or 10 s back, skip as far forward, kept within the demo") {
    constexpr float k64 = 1.f / 64.f;
    float two = HudReplaySecondsOf(HudControl::ReplayForward);
    CHECK(HudReplayTargetTick(1000, -two, k64, 50000) == 872);
    CHECK(HudReplayTargetTick(1000, two, k64, 50000) == 1128);
    CHECK(HudReplayTargetTick(1000, -two, 1.f / 128.f, 50000) == 744);
    CHECK(HudReplayTargetTick(100, -two, k64, 50000) == 0);
    CHECK(HudReplayTargetTick(49950, two, k64, 50000) == 50000);
    // The demo's length unknown: no upper limit.
    CHECK(HudReplayTargetTick(49950, two, k64, 0) == 50078);
    CHECK(HudReplayTargetTick(1000, HudReplaySecondsOf(HudControl::ReplayBack5), k64, 50000) == 680);
    CHECK(HudReplayTargetTick(1000, HudReplaySecondsOf(HudControl::ReplayForward5), k64, 50000) == 1320);
    CHECK(HudReplayTargetTick(1000, HudReplaySecondsOf(HudControl::ReplayBack10), k64, 50000) == 360);
    CHECK(HudReplayTargetTick(1000, HudReplaySecondsOf(HudControl::ReplayForward10), k64, 50000) == 1640);
}

TEST_CASE("Control names for the logs") {
    CHECK(std::string(HudControlName(HudControl::ReplayBack)) == "replay_back");
    CHECK(std::string(HudControlName(HudControl::ReplayForward)) == "replay_forward");
    CHECK(std::string(HudControlName(HudControl::ReplayBack5)) == "replay_back_5");
    CHECK(std::string(HudControlName(HudControl::ReplayForward5)) == "replay_forward_5");
    CHECK(std::string(HudControlName(HudControl::ReplayBack10)) == "replay_back_10");
    CHECK(std::string(HudControlName(HudControl::ReplayForward10)) == "replay_forward_10");
    CHECK(std::string(HudControlName(HudControl::InfoToggle)) == "info_toggle");
    CHECK(std::string(HudControlName(HudControl::LanesToggle)) == "lanes_toggle");
    CHECK(std::string(HudControlName(HudControl::GraphResize)) == "graph_resize");
    CHECK(std::string(HudControlName(HudControl::None)) == "none");
}

TEST_CASE("Each control has a name of its own, up to kHudControlCount") {
    std::set<std::string> names;
    for (int control = 1; control < kHudControlCount; control++) {
        std::string name = HudControlName((HudControl)control);
        CHECK_MESSAGE(name != "none", control);
        CHECK_MESSAGE(names.insert(name).second, name);
    }
    // A control added after MenuFirstToggle would have a name here: it must stay last.
    CHECK(std::string(HudControlName((HudControl)kHudControlCount)) == "none");
}

TEST_CASE("A panel's place: the middle of its right edge, there and back, kept on the display") {
    HudRect rect = HudPlacedRect(0.75f, 0.5f, 400.f, 200.f, 1920.f, 1080.f);
    CHECK(rect.x0 == 1040.f);
    CHECK(rect.y0 == 440.f);
    CHECK(rect.x1 == 1440.f);
    CHECK(rect.y1 == 640.f);
    float x = 0.f;
    float y = 0.f;
    HudPlaceOf(rect, 1920.f, 1080.f, &x, &y);
    CHECK(x == 0.75f);
    CHECK(y == 0.5f);
    // Off the display: back on it, and the top at least minTop (room for the buttons panel's kill line).
    rect = HudPlacedRect(0.05f, 0.f, 400.f, 200.f, 1920.f, 1080.f, 30.f);
    CHECK(rect.x0 == 0.f);
    CHECK(rect.y0 == 30.f);
    rect = HudPlacedRect(1.f, 1.f, 400.f, 200.f, 1920.f, 1080.f);
    CHECK(rect.x1 == 1920.f);
    CHECK(rect.y1 == 1080.f);
    // Bigger than the display: its top left on it.
    rect = HudPlacedRect(0.5f, 0.5f, 2000.f, 1200.f, 1920.f, 1080.f);
    CHECK(rect.x0 == 0.f);
    CHECK(rect.y0 == 0.f);
}
