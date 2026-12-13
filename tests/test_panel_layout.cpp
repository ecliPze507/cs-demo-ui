#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <set>
#include <string>

#include "hud_panel_layout.h"
#include "hud_speed_history.h"

static HudPanelGeometry Layout(float seconds, bool lanes = true, float interval = 1.f / 64.f) {
    HudPanelOptions options;
    options.graphSeconds = seconds;
    options.tickInterval = interval;
    options.showsLanes = lanes;
    return HudPanelGeometryFor(options);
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
    CHECK(g.tickNumbersBaseline == 236.f);
    CHECK(g.shotTop == 242.f);
    CHECK(g.height == doctest::Approx(284.f));
    CHECK(g.headerBaseline == 14.f);
    CHECK(g.wordBaseline == 40.f);
    CHECK(g.distanceBaseline == 61.f);
    CHECK(g.numberBaseline == 62.f);
    CHECK(g.barTop == 82.f);
    CHECK(g.hasTickNumbers);
    CHECK(g.verdictBaseline == 259.f);
    CHECK(g.detailsBaseline == 276.f);
}

static HudPanelOptions Parts(bool speed, bool distance, bool tagged) {
    HudPanelOptions options;
    options.showsSpeed = speed;
    options.showsDistance = distance;
    options.showsTagged = tagged;
    return options;
}

TEST_CASE("Parts off: every mix of the readout's parts closes up and keeps the graph's width") {
    HudPanelGeometry all = HudPanelGeometryFor(HudPanelOptions());
    for (int mix = 0; mix < 8; mix++) {
        bool speed = (mix & 1) != 0, distance = (mix & 2) != 0, tagged = (mix & 4) != 0;
        CAPTURE(mix);
        HudPanelGeometry g = HudPanelGeometryFor(Parts(speed, distance, tagged));
        CHECK(g.height <= all.height);
        CHECK(g.width == all.width);
        CHECK(g.plotLeft == all.plotLeft);
        CHECK(g.graphBottom - g.graphTop == doctest::Approx(60.f));
        CHECK(g.graphTop - g.barTop == doctest::Approx(24.f));
        CHECK(g.wordBaseline - 13.f >= 0.f);
        if (speed) {
            CHECK(g.numberBaseline - 43.f >= 0.f);
        }
        CHECK(g.wordBaseline == all.wordBaseline);
        if (distance) {
            CHECK(g.distanceBaseline >= g.wordBaseline);
            CHECK(g.distanceBaseline + 4.f < g.barTop - 4.f);
        }
    }
    CHECK(HudPanelGeometryFor(Parts(false, true, false)).height < all.height);
    CHECK(HudPanelGeometryFor(Parts(false, false, false)).height <
          HudPanelGeometryFor(Parts(false, true, false)).height);
    CHECK(HudPanelGeometryFor(Parts(false, false, true)).height == all.height);
}

TEST_CASE("Parts off: the time axis and the shot row's lines close up") {
    HudPanelGeometry all = HudPanelGeometryFor(HudPanelOptions());
    HudPanelOptions options;
    options.showsTickNumbers = false;
    HudPanelGeometry noAxis = HudPanelGeometryFor(options);
    CHECK_FALSE(noAxis.hasTickNumbers);
    CHECK(noAxis.shotTop == doctest::Approx(noAxis.plotBottom + 6.f));
    CHECK(all.height - noAxis.height == doctest::Approx(12.f));
    CHECK(noAxis.graphArea.y1 == doctest::Approx(noAxis.plotBottom + 3.f));
    CHECK(noAxis.graphArea.y1 < noAxis.verdictBaseline - 13.f);

    options = HudPanelOptions();
    options.showsVerdict = false;
    HudPanelGeometry noVerdict = HudPanelGeometryFor(options);
    CHECK(noVerdict.detailsBaseline == doctest::Approx(noVerdict.shotTop + 17.f));
    CHECK(all.height - noVerdict.height == doctest::Approx(17.f));

    options.showsDetailsLine = false;
    CHECK(HudPanelGeometryFor(options).height == doctest::Approx(all.shotTop + 8.f));
    options.showsPunchStrip = false;
    CHECK(HudPanelGeometryFor(options).height == doctest::Approx(all.shotTop));

    options = HudPanelOptions();
    options.showsDetailsLine = false;
    options.showsPunchStrip = false;
    CHECK(HudPanelGeometryFor(options).height == doctest::Approx(all.verdictBaseline + 8.f));
}

TEST_CASE("INFO folds the shot row away, its toggle under the graph's left; the panel keeps room for it") {
    HudPanelGeometry open = HudPanelGeometryFor(HudPanelOptions());
    HudPanelOptions options;
    options.showsShotInfo = false;
    HudPanelGeometry folded = HudPanelGeometryFor(options);
    CHECK(open.hasShotInfo);
    CHECK_FALSE(folded.hasShotInfo);
    CHECK(folded.height == doctest::Approx(open.shotTop));
    CHECK(open.height - folded.height == doctest::Approx(2.f * 17.f + 8.f));
    CHECK(folded.graphTop == open.graphTop);
    CHECK(folded.plotBottom == open.plotBottom);
    options.showsTickNumbers = false;
    options.showsLanes = false;
    HudPanelGeometry bare = HudPanelGeometryFor(options);
    for (const HudPanelGeometry* g : {&open, &folded, &bare}) {
        CHECK(g->infoToggle.x1 <= g->plotLeft);
        CHECK(g->infoToggle.y0 > g->plotBottom);
        CHECK(g->infoToggle.y1 <= g->height);
        CHECK(HudControlAt(*g, Middle(g->infoToggle, true), Middle(g->infoToggle, false)) == HudControl::InfoToggle);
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
    CHECK(six.width - two.width == doctest::Approx(256.f * 298.f / 127.f));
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
    HudPanelGeometry fast = Layout(10.f, true, 1.f / 128.f);
    CHECK(fast.windowTicks == kHudHistoryTicks);
    CHECK(fast.windowSeconds == doctest::Approx(5.f));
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
    CHECK(HudGraphSecondsForWidth(800.f, 1.f / 64.f) > HudGraphSecondsForWidth(600.f, 1.f / 64.f));
}

TEST_CASE("Graph zoom: the wheel from the whole window down to 0.25 s, the panel the same size") {
    const float interval = 1.f / 64.f;
    CHECK(HudGraphMaxZoom(128, interval) == doctest::Approx(127.f / 16.f));
    CHECK(HudGraphMaxZoom(640, interval) == doctest::Approx(639.f / 16.f));
    CHECK(HudGraphMaxZoom(10, interval) == 1.f);
    CHECK(HudClampGraphZoom(0.5f, 128, interval) == 1.f);
    CHECK(HudClampGraphZoom(std::numeric_limits<float>::quiet_NaN(), 128, interval) == 1.f);
    CHECK(HudClampGraphZoom(100.f, 128, interval) == doctest::Approx(127.f / 16.f));
    CHECK(HudWheelGraphZoom(1.f, 1.f, 128, interval) == doctest::Approx(1.25f));
    CHECK(HudWheelGraphZoom(1.25f, -1.f, 128, interval) == doctest::Approx(1.f));
    CHECK(HudWheelGraphZoom(1.f, -3.f, 128, interval) == 1.f);
    CHECK(HudWheelGraphZoom(7.9f, 2.f, 128, interval) == doctest::Approx(127.f / 16.f));

    HudPanelOptions options;
    options.tickInterval = interval;
    HudPanelGeometry whole = HudPanelGeometryFor(options);
    options.zoom = 4.f;
    HudPanelGeometry zoomed = HudPanelGeometryFor(options);
    CHECK(whole.zoom == 1.f);
    CHECK(whole.shownSteps == 127.f);
    CHECK(whole.shownTicks == 128);
    CHECK(zoomed.zoom == 4.f);
    CHECK(zoomed.shownSteps == doctest::Approx(31.75f));
    CHECK(zoomed.shownTicks == 34);
    CHECK(zoomed.windowTicks == 128);
    CHECK(zoomed.width == whole.width);
    CHECK(zoomed.height == whole.height);
    CHECK(zoomed.graphArea.x0 == zoomed.plotLeft);
    CHECK(zoomed.graphArea.x1 == zoomed.right);
    CHECK(zoomed.graphArea.y0 == zoomed.graphTop);
    CHECK(zoomed.graphArea.y1 > zoomed.tickNumbersBaseline);
}

TEST_CASE("Graph zoom: eased over about a tenth of a second, the axis' lines closer as it zooms") {
    CHECK(HudEaseGraphZoom(1.f, 4.f, 0.f) == 4.f);
    float step = HudEaseGraphZoom(1.f, 4.f, 1.f / 60.f);
    CHECK(step > 1.f);
    CHECK(step < 4.f);
    float shown = 1.f;
    for (int frame = 0; frame < 9; frame++) {
        shown = HudEaseGraphZoom(shown, 4.f, 1.f / 60.f);
    }
    CHECK(shown > 3.5f);
    for (int frame = 0; frame < 60; frame++) {
        shown = HudEaseGraphZoom(shown, 4.f, 1.f / 60.f);
    }
    CHECK(shown == 4.f);
    CHECK(HudEaseGraphZoom(4.f, 1.f, 1.f) == 1.f);
    CHECK(HudEaseGraphZoom(std::numeric_limits<float>::quiet_NaN(), 2.f, 1.f / 60.f) == 2.f);

    CHECK(HudGraphGridTicks(1.f, 1.f / 64.f) == 50);
    CHECK(HudGraphGridTicks(2.f, 1.f / 64.f) == 20);
    CHECK(HudGraphGridTicks(4.f, 1.f / 64.f) == 10);
    CHECK(HudGraphGridTicks(7.9f, 1.f / 64.f) == 5);
    CHECK(HudGraphGridTicks(30.f, 1.f / 64.f) == 1);
    CHECK(HudGraphGridTicks(1.f, 1.f / 128.f) == 50);
    CHECK(HudGraphGridTicks(0.f, 0.f) == 50);
}

TEST_CASE("Item 1: the grip is on the panel's left edge, along the graph and lanes, wherever that edge is") {
    for (float seconds : {2.f, 7.f}) {
        HudPanelGeometry g = Layout(seconds);
        CHECK(g.resizeHandle.x0 == 0.f);
        CHECK(g.resizeHandle.y0 == g.graphTop);
        CHECK(g.resizeHandle.y1 == g.plotBottom);
        CHECK(HudControlAt(g, 5.f, 150.f) == HudControl::GraphResize);
        CHECK(HudControlAt(g, 5.f, 60.f) == HudControl::None);
    }
}

TEST_CASE("Item 2: keyboard cluster is W / A S D / WALK DUCK JUMP, mouse buttons on the right") {
    HudKeysPanelGeometry panel = HudKeysPanelGeometryFor();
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

    for (const HudKeyCap& key : panel.keys) {
        CHECK(std::string(key.key.label) != "SHIFT");
        CHECK(std::string(key.key.label) != "CTRL");
        CHECK(std::string(key.key.label) != "SPACE");
    }

    CHECK(w.y < a.y);
    CHECK(a.y == s.y);
    CHECK(s.y == d.y);
    CHECK(d.y < walk.y);
    CHECK(walk.y == duck.y);
    CHECK(duck.y == jump.y);
    CHECK(w.x == s.x);
    CHECK(a.x < s.x);
    CHECK(s.x < d.x);
    CHECK(walk.x < duck.x);
    CHECK(duck.x < jump.x);
    CHECK((a.x + d.x + d.width) * 0.5f == doctest::Approx((walk.x + jump.x + jump.width) * 0.5f));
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
    CHECK(Layout(2.f, true).height == doctest::Approx(284.f));
    CHECK(Layout(2.f, false).height == doctest::Approx(284.f - (224.f - 166.f)));
    HudKeysPanelGeometry keys = HudKeysPanelGeometryFor();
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

    HudRect low = {1500.f, 900.f, 1880.f, 1060.f};
    HudRect above = HudDockedKeysPanel(low, 220.f, 100.f, 2.f, 1920.f, 1080.f);
    CHECK(above.y1 == doctest::Approx(low.y0 - 2.f));

    HudRect tall = {1500.f, 0.f, 1880.f, 1080.f};
    HudRect over = HudDockedKeysPanel(tall, 220.f, 100.f, 2.f, 1920.f, 1080.f);
    CHECK(over.y1 == doctest::Approx(1080.f));
    CHECK(over.y0 >= 0.f);

    HudRect left = {0.f, 100.f, 150.f, 300.f};
    HudRect clamped = HudDockedKeysPanel(left, 220.f, 100.f, 2.f, 1920.f, 1080.f);
    CHECK(clamped.x0 == doctest::Approx(0.f));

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
    CHECK(hidden.tickNumbersBaseline == doctest::Approx(166.f + 12.f));
    CHECK(hidden.lanesToggle.x0 == shown.lanesToggle.x0);
    CHECK(hidden.lanesToggle.y0 == shown.lanesToggle.y0);
    CHECK(shown.lanesToggle.x1 <= shown.plotLeft);
    CHECK(shown.lanesToggle.y1 <= shown.lanesTop);
    CHECK(HudControlAt(shown, Middle(shown.lanesToggle, true), Middle(shown.lanesToggle, false)) ==
          HudControl::LanesToggle);
    CHECK(HudControlAt(hidden, Middle(hidden.lanesToggle, true), Middle(hidden.lanesToggle, false)) ==
          HudControl::LanesToggle);
}

TEST_CASE("Item 5: replay buttons in one row, back on the left, forward on the right, the longest outside") {
    HudButtonsPanelGeometry b = HudButtonsPanelGeometryFor(HudButtonsPanelOptions());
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
        CHECK(back.y0 == b.replayBack[0].y0);
        CHECK(back.x0 >= 0.f);
        CHECK(forward.x1 <= b.width);
        CHECK(HudButtonsPanelControlAt(b, Middle(back, true), Middle(back, false)) == HudReplayControl(row, true));
        CHECK(HudButtonsPanelControlAt(b, Middle(forward, true), Middle(forward, false)) ==
              HudReplayControl(row, false));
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
            CHECK(back.x1 < b.replayBack[row - 1].x0);
            CHECK(forward.x0 > b.replayForward[row - 1].x1);
        }
    }
    int row = -1;
    bool isBack = false;
    CHECK_FALSE(HudReplayOf(HudControl::LanesToggle, &row, &isBack));
    CHECK(HudReplaySecondsOf(HudControl::LanesToggle) == 0.f);
    for (float seconds : {2.f, 9.f}) {
        HudPanelGeometry g = Layout(seconds);
        CAPTURE(seconds);
        CHECK(HudControlAt(g, g.right - 20.f, 50.f) == HudControl::None);
        CHECK(HudControlAt(g, (g.headerLeft + g.headerRight) * 0.5f, 14.f) == HudControl::None);
    }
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
    rect = HudPlacedRect(0.05f, 0.f, 400.f, 200.f, 1920.f, 1080.f, 30.f);
    CHECK(rect.x0 == 0.f);
    CHECK(rect.y0 == 30.f);
    rect = HudPlacedRect(1.f, 1.f, 400.f, 200.f, 1920.f, 1080.f);
    CHECK(rect.x1 == 1920.f);
    CHECK(rect.y1 == 1080.f);
    rect = HudPlacedRect(0.5f, 0.5f, 2000.f, 1200.f, 1920.f, 1080.f);
    CHECK(rect.x0 == 0.f);
    CHECK(rect.y0 == 0.f);
}

TEST_CASE("Controls come out with the cursor 40 units from a panel and stay until it is 60 away") {
    HudRect panel = {1000.f, 400.f, 1360.f, 700.f};
    CHECK(HudDistanceToRect(panel, 1100.f, 500.f) == 0.f);
    CHECK(HudDistanceToRect(panel, 960.f, 500.f) == 40.f);
    CHECK(HudDistanceToRect(panel, 1100.f, 730.f) == 30.f);
    CHECK(HudDistanceToRect(panel, 970.f, 360.f) == 50.f);
    CHECK(HudDistanceToRect(HudRect(), 0.f, 0.f) > 1e6f);

    CHECK(HudIsCursorNear(false, 40.f, 1.f));
    CHECK_FALSE(HudIsCursorNear(false, 41.f, 1.f));
    CHECK(HudIsCursorNear(true, 60.f, 1.f));
    CHECK_FALSE(HudIsCursorNear(true, 61.f, 1.f));
    CHECK(HudIsCursorNear(false, 59.f, 1.5f));
    CHECK_FALSE(HudIsCursorNear(false, 61.f, 1.5f));
}

TEST_CASE("Without a player the panel goes after half a second, unless its controls are out") {
    CHECK(HudIsPanelShown(true, false, false, 0.f));
    CHECK(HudIsPanelShown(false, false, false, 0.49f));
    CHECK_FALSE(HudIsPanelShown(false, false, false, kHudNoPlayerHoldSeconds));
    CHECK(HudIsPanelShown(false, false, true, 10.f));
    CHECK(HudIsPanelShown(false, true, false, 10.f));
}

TEST_CASE("Header: the credit at the left, the control panel button left of the menu") {
    HudPanelGeometry g = Layout(2.f);
    CHECK(g.credit.x0 >= 0.f);
    CHECK(g.credit.x1 < g.headerLeft);
    CHECK(g.controlPanelToggle.x1 < g.menuToggle.x0);
    CHECK(g.headerRight < g.controlPanelToggle.x0);
    CHECK(g.headerLeft < g.headerRight);
    CHECK(g.controlPanelToggle.y0 == g.menuToggle.y0);
    CHECK(HudControlAt(g, Middle(g.credit, true), Middle(g.credit, false)) == HudControl::Credit);
    CHECK(HudControlAt(g, Middle(g.controlPanelToggle, true), Middle(g.controlPanelToggle, false)) ==
          HudToggleControl(HudToggle::ControlPanel));
    CHECK(std::string(HudControlName(HudControl::Credit)) == "credit");
    CHECK(std::string(HudControlName(HudToggleControl(HudToggle::ControlPanel))) == "control_panel_toggle");
}

TEST_CASE("Control panel: replay around play, tick arrows beside it, speed and view below, each control hit") {
    HudControlPanelGeometry g = HudControlPanelGeometryFor(HudControlPanelOptions());
    REQUIRE(g.width > 0.f);
    CHECK(g.AboveHeight() == 0.f);
    CHECK(g.strip.replayBack[2].x1 < g.strip.replayBack[1].x0);
    CHECK(g.strip.replayBack[0].x1 < g.strip.previousTick.x0);
    CHECK(g.strip.previousTick.x1 < g.playPause.x0);
    CHECK(g.playPause.x1 < g.strip.nextTick.x0);
    CHECK(g.strip.nextTick.x1 < g.strip.replayForward[0].x0);
    CHECK(g.strip.replayForward[1].x1 < g.strip.replayForward[2].x0);
    CHECK(Middle(g.playPause, true) == doctest::Approx(g.width * 0.5f));
    CHECK(g.strip.tickLabel.IsEmpty());
    CHECK(g.strip.stepLabel.IsEmpty());
    CHECK(g.playPause.y1 < g.speedSlider.y0);
    CHECK(g.speedSlider.y1 < g.speedPresets[0].y0);
    CHECK(g.speedPresets[0].y1 < g.xray.y0);
    CHECK(g.xray.x1 < g.killerPov.x0);
    CHECK(g.killerPov.x1 - g.killerPov.x0 > 2.f * (g.xray.x1 - g.xray.x0));
    CHECK(g.killerPov.y1 < g.height);

    struct Expected {
        const HudRect* rect;
        HudControl control;
    } expected[] = {
        {&g.close, HudControl::ControlPanelClose},
        {&g.playPause, HudControl::PlayPause},
        {&g.strip.previousTick, HudControl::PreviousTick},
        {&g.strip.nextTick, HudControl::NextTick},
        {&g.strip.replayBack[2], HudControl::ReplayBack10},
        {&g.strip.replayForward[1], HudControl::ReplayForward5},
        {&g.speedSlider, HudControl::SpeedSlider},
        {&g.xray, HudControl::Xray},
        {&g.killerPov, HudControl::KillerPov},
    };
    for (const Expected& e : expected) {
        CAPTURE(HudControlName(e.control));
        CHECK(HudControlPanelControlAt(g, Middle(*e.rect, true), Middle(*e.rect, false)) == e.control);
    }
    for (int i = 0; i < kHudSpeedPresetCount; i++) {
        CHECK(HudControlPanelControlAt(g, Middle(g.speedPresets[i], true), Middle(g.speedPresets[i], false)) ==
              HudSpeedPresetControl(i));
        int index = -1;
        CHECK(HudSpeedPresetOf(HudSpeedPresetControl(i), &index));
        CHECK(index == i);
    }
    CHECK(HudControlPanelControlAt(g, 2.f, g.height - 2.f) == HudControl::None);

    HudControlPanelOptions options;
    options.showsSteps = true;
    options.hasKillLine = true;
    options.hasSeenLine = true;
    HudControlPanelGeometry full = HudControlPanelGeometryFor(options);
    CHECK(full.height > g.height);
    CHECK(full.playPause.y1 <= full.strip.previousStep.y0);
    CHECK(full.strip.killLine.y1 == doctest::Approx(0.f));
    CHECK(full.strip.seenLine.y1 == doctest::Approx(full.strip.killLine.y0));
    CHECK(full.AboveHeight() == doctest::Approx(full.strip.killLineHeight + full.strip.seenLineHeight));
    CHECK(HudControlPanelControlAt(full, Middle(full.strip.killerView, true), Middle(full.strip.killerView, false)) ==
          HudControl::KillerView);
    CHECK(HudControlPanelControlAt(full, Middle(full.strip.nextStep, true), Middle(full.strip.nextStep, false)) ==
          HudControl::NextStep);
}

TEST_CASE("Speed slider: 0.1x to 4x on a log scale, the presets only") {
    CHECK(HudSpeedSliderFractionFor(0.1f) == doctest::Approx(0.f));
    CHECK(HudSpeedSliderFractionFor(4.f) == doctest::Approx(1.f));
    CHECK(HudSpeedSliderFractionFor(0.05f) == 0.f);
    CHECK(HudSpeedSliderFractionFor(8.f) == 1.f);
    CHECK(HudSpeedSliderFractionFor(1.f) == doctest::Approx(std::log(10.f) / std::log(40.f)));
    for (int i = 0; i < kHudSpeedPresetCount; i++) {
        float preset = kHudSpeedPresets[i];
        CAPTURE(preset);
        float at = HudSpeedSliderFractionFor(preset);
        CHECK(HudSpeedSliderPresetAt(at) == preset);
        if (i + 1 < kHudSpeedPresetCount) {
            float next = HudSpeedSliderFractionFor(kHudSpeedPresets[i + 1]);
            CHECK(HudSpeedSliderPresetAt(at + (next - at) * 0.49f) == preset);
            CHECK(HudSpeedSliderPresetAt(at + (next - at) * 0.51f) == kHudSpeedPresets[i + 1]);
        }
    }
    CHECK(HudSpeedSliderPresetAt(-1.f) == 0.1f);
    CHECK(HudSpeedSliderPresetAt(2.f) == 4.f);
    CHECK(HudIsSameTimeScale(0.999f, 1.f));
    CHECK_FALSE(HudIsSameTimeScale(1.1f, 1.f));
    char text[16];
    HudFormatTimeScale(1.f, text, sizeof(text));
    CHECK(std::string(text) == "1x");
    HudFormatTimeScale(0.1f, text, sizeof(text));
    CHECK(std::string(text) == "0.1x");
    HudFormatTimeScale(1.4000001f, text, sizeof(text));
    CHECK(std::string(text) == "1.4x");

    HudControlPanelGeometry g = HudControlPanelGeometryFor(HudControlPanelOptions());
    CHECK(HudSpeedSliderFractionAt(g, g.speedSlider.x0) == 0.f);
    CHECK(HudSpeedSliderFractionAt(g, g.speedSlider.x1) == 1.f);
    CHECK(HudSpeedSliderFractionAt(g, Middle(g.speedSlider, true)) == doctest::Approx(0.5f));
}

TEST_CASE("Control panel home: bottom middle of the screen, clear of the demo toolbar") {
    HudRect home = HudControlPanelHome(360.f, 160.f, 1920.f, 1080.f);
    CHECK(Middle(home, true) == doctest::Approx(960.f));
    CHECK(home.y1 == doctest::Approx(1080.f * kHudControlPanelHomeBottom));
    HudRect small = HudControlPanelHome(360.f, 160.f, 300.f, 100.f);
    CHECK(small.x0 >= 0.f);
    CHECK(small.y0 >= 0.f);
}
