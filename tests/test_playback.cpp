#include <doctest/doctest.h>

#include <vector>

#include "hud_panel_model.h"
#include "hud_playback.h"

namespace {

struct Frame {
    int tick;
    bool isPaused;
    bool isSkipping;
};

std::vector<int> Shown(const std::vector<Frame>& frames) {
    HudPauseTick pauseTick;
    std::vector<int> shown;
    for (const Frame& frame : frames) {
        shown.push_back(pauseTick.Update(frame.tick, frame.isPaused, frame.isSkipping));
    }
    return shown;
}

// Feeds the frames to a history the way PublishPanel does, with the tick as read or as HudPauseTick shows it, and
// returns whether the history still holds `kept` at the end.
bool HistoryKeeps(const std::vector<Frame>& frames, int kept, bool isSteady) {
    HudSpeedHistory history;
    HudPauseTick pauseTick;
    for (const Frame& frame : frames) {
        int tick = isSteady ? pauseTick.Update(frame.tick, frame.isPaused, frame.isSkipping) : frame.tick;
        history.Push(tick, 100.f, 0.4f, true);
    }
    return history.At(kept) != nullptr;
}

std::vector<Frame> PlayedUpTo(int tick, std::vector<Frame> then) {
    std::vector<Frame> frames;
    for (int played = tick - 120; played < tick; played++) {
        frames.push_back({played, false, false});
    }
    frames.insert(frames.end(), then.begin(), then.end());
    return frames;
}

}  // namespace

// Ticks read around pauses with CS2's play button, v1.0.0 (m4/pausefix/*/hud-ticks.csv and csdm.log).
// 1x: the first paused frame reads one more, the next ones one less, the resume one more again.
const std::vector<Frame> kPauseAt1x = {
    {129850, false, false}, {129851, true, false},  {129850, true, false},
    {129850, true, false},  {129851, false, false}, {129852, false, false},
};
// 1x, another pause: the paused frames read one less straight away, and so does the resume frame.
const std::vector<Frame> kPauseAt1xResumeBehind = {
    {129633, false, false}, {129632, true, false},  {129632, true, false},
    {129632, false, false}, {129633, false, false}, {129634, false, false},
};
// 4x: 3 ticks back, then the resume counts up through them.
const std::vector<Frame> kPauseAt4x = {
    {131362, false, false}, {131364, false, false}, {131365, true, false},  {131362, true, false},
    {131363, false, false}, {131364, false, false}, {131365, false, false}, {131366, false, false},
};

TEST_CASE("Pause: v1.0.0 took the step back for a seek and cleared the graph") {
    CHECK_FALSE(HistoryKeeps(PlayedUpTo(129850, kPauseAt1x), 129800, false));
    CHECK_FALSE(HistoryKeeps(PlayedUpTo(129633, kPauseAt1xResumeBehind), 129600, false));
    CHECK_FALSE(HistoryKeeps(PlayedUpTo(131362, kPauseAt4x), 131300, false));
}

TEST_CASE("Pause: the newest tick read stays through the pause and the resume") {
    CHECK(Shown(kPauseAt1x) == std::vector<int>{129850, 129851, 129851, 129851, 129851, 129852});
    CHECK(Shown(kPauseAt1xResumeBehind) == std::vector<int>{129633, 129633, 129633, 129633, 129633, 129634});
    CHECK(Shown(kPauseAt4x) == std::vector<int>{131362, 131364, 131365, 131365, 131365, 131365, 131365, 131366});

    CHECK(HistoryKeeps(PlayedUpTo(129850, kPauseAt1x), 129800, true));
    CHECK(HistoryKeeps(PlayedUpTo(129633, kPauseAt1xResumeBehind), 129600, true));
    CHECK(HistoryKeeps(PlayedUpTo(131362, kPauseAt4x), 131300, true));
}

TEST_CASE("Pause: a step back while playing, with no pause before, is still a seek") {
    CHECK(Shown({{100, false, false}, {101, false, false}, {99, false, false}}) == std::vector<int>{100, 101, 99});
    // Once the tick has moved past the pause, too.
    CHECK(Shown({{100, false, false},
                 {101, true, false},
                 {100, true, false},
                 {101, false, false},
                 {102, false, false},
                 {101, false, false}}) == std::vector<int>{100, 101, 101, 101, 102, 101});
}

TEST_CASE("Pause: skipping frames and long steps back are seeks") {
    CHECK(Shown({{100, true, false}, {99, true, true}}) == std::vector<int>{100, 99});
    CHECK(Shown({{100, true, false}, {100 - kHudPauseStepBackTicks, true, false}}) == std::vector<int>{100, 100});
    CHECK(Shown({{100, true, false}, {99 - kHudPauseStepBackTicks, true, false}}) ==
          std::vector<int>{100, 99 - kHudPauseStepBackTicks});
}

TEST_CASE("Seeks still clear the graph, paused or not") {
    // CS2's -15s while playing, then while paused, v1.0.0 (before-v1.0.0/hud-ticks.csv): each goes through skipping
    // frames back to a snapshot and forward again. The pause after the first one landed as it ended.
    std::vector<Frame> whilePlaying = {{131469, false, false},
                                       {131470, false, false},
                                       {129221, false, true},
                                       {130511, false, true},
                                       {130510, true, false}};
    CHECK(Shown(whilePlaying) == std::vector<int>{131469, 131470, 129221, 130511, 130511});
    CHECK_FALSE(HistoryKeeps(PlayedUpTo(131469, whilePlaying), 131400, true));
    CHECK(HistoryKeeps(PlayedUpTo(131469, whilePlaying), 130511, true));

    std::vector<Frame> whilePaused = {{130510, true, false}, {129220, false, true},  {129551, false, true},
                                      {129550, true, false}, {129551, false, false}, {129552, false, false}};
    CHECK(Shown(whilePaused) == std::vector<int>{130510, 129220, 129551, 129551, 129551, 129552});
    CHECK_FALSE(HistoryKeeps(PlayedUpTo(130510, whilePaused), 130450, true));
    CHECK(HistoryKeeps(PlayedUpTo(130510, whilePaused), 129551, true));
}

TEST_CASE("Resume speed: CS2's play button after a pause in slow motion gets the speed back") {
    HudResumeSpeed keeper;
    CHECK(keeper.Update(false, 0.1f, false) == 0.f);
    CHECK(keeper.Update(true, 0.1f, false) == 0.f);
    CHECK(keeper.Update(true, 0.1f, false) == 0.f);
    CHECK(keeper.Update(false, 1.f, false) == 0.1f);  // the play button: 1x and unpaused in one frame
    CHECK(keeper.Update(false, 1.f, false) == 0.f);   // once
    CHECK(keeper.Update(false, 0.1f, false) == 0.f);
}

TEST_CASE("Resume speed: every slow speed, the one at the time of the resume") {
    for (float speed : {0.1f, 0.25f, 0.5f}) {
        HudResumeSpeed keeper;
        keeper.Update(false, speed, false);
        keeper.Update(true, speed, false);
        CHECK(keeper.Update(false, 1.f, false) == speed);
    }

    // Changed while paused (demo_timescale in the console): the newer one.
    HudResumeSpeed keeper;
    keeper.Update(true, 0.25f, false);
    keeper.Update(true, 0.5f, false);
    CHECK(keeper.Update(false, 1.f, false) == 0.5f);
}

TEST_CASE("Resume speed: nothing to do otherwise") {
    SUBCASE("paused at 1x") {
        HudResumeSpeed keeper;
        keeper.Update(true, 1.f, false);
        CHECK(keeper.Update(false, 1.f, false) == 0.f);
    }
    SUBCASE("fast playback isn't kept") {
        HudResumeSpeed keeper;
        keeper.Update(true, 4.f, false);
        CHECK(keeper.Update(false, 1.f, false) == 0.f);
    }
    SUBCASE("resumed at the same slow speed (demo_resume, CS2's speed bar)") {
        HudResumeSpeed keeper;
        keeper.Update(true, 0.1f, false);
        CHECK(keeper.Update(false, 0.1f, false) == 0.f);
    }
    SUBCASE("resumed at another slow speed on CS2's speed bar") {
        HudResumeSpeed keeper;
        keeper.Update(true, 0.1f, false);
        CHECK(keeper.Update(false, 0.25f, false) == 0.f);
    }
    SUBCASE("set to 1x while playing") {
        HudResumeSpeed keeper;
        keeper.Update(false, 0.1f, false);
        CHECK(keeper.Update(false, 1.f, false) == 0.f);
    }
    SUBCASE("a seek out of the pause") {
        HudResumeSpeed keeper;
        keeper.Update(true, 0.1f, false);
        CHECK(keeper.Update(false, 1.f, true) == 0.f);
    }
    SUBCASE("first frame") {
        HudResumeSpeed keeper;
        CHECK(keeper.Update(false, 1.f, false) == 0.f);
    }
    SUBCASE("after a reset") {
        HudResumeSpeed keeper;
        keeper.Update(true, 0.1f, false);
        keeper.Reset();
        CHECK(keeper.Update(false, 1.f, false) == 0.f);
    }
}
