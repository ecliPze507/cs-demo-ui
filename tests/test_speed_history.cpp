#include <doctest/doctest.h>

#include "hud_speed_history.h"

TEST_CASE("Bar fraction is speed over max speed, clamped") {
    CHECK(HudBarFraction(0.f, 215.f) == 0.f);
    CHECK(HudBarFraction(73.1f, 215.f) == doctest::Approx(0.34f));
    CHECK(HudBarFraction(400.f, 215.f) == 1.f);
    CHECK(HudBarFraction(100.f, 0.f) == 0.f);
    CHECK(HudBarFraction(-5.f, 215.f) == 0.f);
}

TEST_CASE("History keeps the last 640 ticks (10 s at 64 ticks), the stretched graph's longest window") {
    CHECK(kHudHistoryTicks == 640);
    HudSpeedHistory history;
    CHECK(history.IsEmpty());
    for (int tick = 1; tick <= 700; tick++) {
        history.Push(tick, (float)tick, 0.f, true);
    }
    CHECK(history.NewestTick() == 700);
    REQUIRE(history.At(700) != nullptr);
    CHECK(history.At(700)->speed == 700.f);
    REQUIRE(history.At(61) != nullptr);
    CHECK(history.At(61)->speed == 61.f);
    CHECK(history.At(60) == nullptr);
    CHECK(history.At(701) == nullptr);
}

TEST_CASE("History: skipped ticks are empty, not samples from a window ago") {
    HudSpeedHistory history;
    for (int tick = 0; tick < kHudHistoryTicks; tick++) {
        history.Push(tick, 1.f, 0.f, true);
    }
    history.Push(kHudHistoryTicks + 2, 2.f, 0.f, true);
    CHECK(history.At(kHudHistoryTicks) == nullptr);
    CHECK(history.At(kHudHistoryTicks + 1) == nullptr);
    REQUIRE(history.At(kHudHistoryTicks + 2) != nullptr);
    CHECK(history.At(kHudHistoryTicks + 2)->speed == 2.f);
    CHECK(history.At(3) != nullptr);
    CHECK(history.At(2) == nullptr);
}

TEST_CASE("History: pause repeats a tick, seeks clear") {
    HudSpeedHistory history;
    // The tick's first frame stays: a later frame on it can hold the next tick's keys already.
    history.Push(100, 10.f, 0.f, true, 0x8, true);
    history.Push(100, 10.f, 0.f, true, 0x208, true);
    REQUIRE(history.At(100) != nullptr);
    CHECK(history.At(100)->buttons == 0x8);
    // A tick filled in without a frame (keys only) is replaced once it's drawn.
    history.PushUndrawn(101, 0x8, true);
    history.Push(101, 20.f, 0.f, true, 0x208, true);
    REQUIRE(history.At(101) != nullptr);
    CHECK(history.At(101)->isDrawn);
    CHECK(history.At(101)->speed == 20.f);

    history.Push(90, 5.f, 0.f, true);
    CHECK(history.At(100) == nullptr);
    CHECK(history.NewestTick() == 90);

    history.Push(90 + 33, 5.f, 0.f, true);
    CHECK(history.At(90) == nullptr);
    CHECK(history.NewestTick() == 123);
}

TEST_CASE("History keeps each tick's keys and ground state for the key lanes") {
    HudSpeedHistory history;
    history.Push(10, 100.f, 0.4f, true, 0x200, true, true);
    history.Push(11, 90.f, 0.4f, true, 0x400, true, false);
    history.Push(12, 80.f, 0.4f, true);
    REQUIRE(history.At(10) != nullptr);
    CHECK(history.At(10)->buttons == 0x200);
    CHECK(history.At(10)->hasButtons);
    CHECK(history.At(11)->buttons == 0x400);
    CHECK_FALSE(history.At(11)->isOnGround);
    CHECK_FALSE(history.At(12)->hasButtons);
    CHECK(history.At(12)->isOnGround == 1);
    history.Push(13, 80.f, 0.4f, true, 0, false, -1);
    CHECK(history.At(13)->isOnGround == -1);
    CHECK(history.At(13)->isDrawn);
}

TEST_CASE("History keeps a hit's aim punch time for the ms over its mark, only on a hit") {
    HudSpeedHistory history;
    history.Push(10, 100.f, 0.4f, true, 0, false, 1, HudSpeedAccuracy::Moving, true, 25);
    history.Push(11, 40.f, 0.2f, true, 0, false, 1, HudSpeedAccuracy::Moving, true, 0);
    history.Push(12, 40.f, 0.2f, true, 0, false, 1, HudSpeedAccuracy::Moving, true);
    history.Push(13, 40.f, 0.2f, true, 0, false, 1, HudSpeedAccuracy::Moving, false, 25);
    history.PushUndrawn(14, 0, false);
    CHECK(history.At(10)->hitPunchMs == 25);
    CHECK(history.At(11)->hitPunchMs == 0);   // a hit without a punch
    CHECK(history.At(12)->hitPunchMs == -1);  // not known
    CHECK(history.At(13)->hitPunchMs == -1);  // no hit
    CHECK(history.At(14)->hitPunchMs == -1);
}

TEST_CASE("History: ticks the game drew no frame on keep their keys (measurement spec G13)") {
    HudSpeedHistory history;
    history.Push(10, 100.f, 0.4f, true, 0x8, true);
    history.PushUndrawn(11, 0x208, true);
    history.PushUndrawn(12, 0, false);
    history.Push(13, 90.f, 0.4f, true, 0x200, true);
    REQUIRE(history.At(11) != nullptr);
    CHECK_FALSE(history.At(11)->isDrawn);
    CHECK(history.At(11)->buttons == 0x208);
    CHECK(history.At(11)->hasButtons);
    CHECK_FALSE(history.At(11)->hasZone);
    REQUIRE(history.At(12) != nullptr);
    CHECK_FALSE(history.At(12)->hasButtons);
    CHECK(history.At(13)->isDrawn);
    CHECK(history.NewestTick() == 13);
}
