#include <doctest/doctest.h>

#include "hud_frame_stage.h"

TEST_CASE("Frame stages from the SDK enum are plausible") {
    for (int stage = -1; stage <= 6; stage++) {
        CHECK(IsPlausibleFrameStage(stage));
    }
}

TEST_CASE("Stages past the SDK enum that CS2 sends are still plausible") {
    CHECK(IsPlausibleFrameStage(12));
    CHECK(IsPlausibleFrameStage(63));
}

TEST_CASE("Out-of-range stages mean the slot isn't FrameStageNotify") {
    CHECK_FALSE(IsPlausibleFrameStage(-2));
    CHECK_FALSE(IsPlausibleFrameStage(64));
    // What a pointer or garbage register passed as the "stage" argument looks like.
    CHECK_FALSE(IsPlausibleFrameStage(0x7ff6a000));
    CHECK_FALSE(IsPlausibleFrameStage(-2147483647 - 1));
}

TEST_CASE("Polling gives up after 120 s") {
    CHECK(kFrameHookPollIntervalMs == 50);
    CHECK_FALSE(HasFrameHookPollTimedOut(0));
    CHECK_FALSE(HasFrameHookPollTimedOut(119999));
    CHECK(HasFrameHookPollTimedOut(120000));
    CHECK(HasFrameHookPollTimedOut(600000));
}
