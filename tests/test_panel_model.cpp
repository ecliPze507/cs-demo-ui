#include <doctest/doctest.h>

#include <string>

#include "hud_panel_model.h"
#include "hud_weapon.h"

TEST_CASE("Bar fraction is speed over max speed, clamped") {
    CHECK(HudBarFraction(0.f, 215.f) == 0.f);
    CHECK(HudBarFraction(73.1f, 215.f) == doctest::Approx(0.34f));
    CHECK(HudBarFraction(400.f, 215.f) == 1.f);
    CHECK(HudBarFraction(100.f, 0.f) == 0.f);
    CHECK(HudBarFraction(-5.f, 215.f) == 0.f);
}

TEST_CASE("Zones: accurate up to 34%, penalty up to 95%, then full") {
    CHECK(HudZoneFor(0.f) == HudSpeedZone::Accurate);
    CHECK(HudZoneFor(0.34f) == HudSpeedZone::Accurate);
    CHECK(HudZoneFor(0.35f) == HudSpeedZone::Penalty);
    // Colors only, no slack: the accuracy rule's slack is in u/s (HudSpeedAccuracyFor).
    CHECK(HudZoneFor(0.3401f) == HudSpeedZone::Penalty);
    CHECK(HudZoneFor(0.95f) == HudSpeedZone::Penalty);
    CHECK(HudZoneFor(0.96f) == HudSpeedZone::Full);
}

TEST_CASE("Zone colors: green, then one amber across the penalty zone, then red") {
    HudRgba green = HudZoneColor(0.2f);
    CHECK(green.g > green.r);
    HudRgba amber = HudZoneColor(0.343f);
    CHECK(amber.r == 242);
    CHECK(amber.g == 179);
    // The same amber up to full inaccuracy: amber means "moving", not how fast.
    HudRgba lateAmber = HudZoneColor(0.95f);
    CHECK(lateAmber.r == amber.r);
    CHECK(lateAmber.g == amber.g);
    HudRgba red = HudZoneColor(1.f);
    CHECK(red.r == 239);
    CHECK(red.g == 75);
    CHECK(HudZoneColor(0.34f).g == green.g);
    CHECK(HudZoneColor(0.3401f).g == amber.g);
}

TEST_CASE("Weapon display names") {
    CHECK(std::string(HudWeaponDisplayName("weapon_ak47")) == "AK-47");
    CHECK(std::string(HudWeaponDisplayName("weapon_m4a1_silencer")) == "M4A1-S");
    CHECK(std::string(HudWeaponDisplayName("weapon_knife_karambit")) == "Knife");
    CHECK(std::string(HudWeaponDisplayName("weapon_bayonet")) == "Knife");
    CHECK(std::string(HudWeaponDisplayName("weapon_newthing")) == "newthing");
    CHECK(std::string(HudWeaponDisplayName(nullptr)).empty());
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

TEST_CASE("Tick clock: no blending at normal speed") {
    HudTickClock clock;
    CHECK(clock.Update(100, false, 1.f, 0.0, 1.f / 64.f) == 1.f);
    CHECK(clock.Update(101, false, 1.f, 0.016, 1.f / 64.f) == 1.f);
    CHECK(clock.Update(101, false, 1.f, 0.020, 1.f / 64.f) == 1.f);
}

TEST_CASE("Tick clock: glides from the previous tick to this one in slow motion") {
    const float interval = 1.f / 64.f;  // 156 ms of real time per tick at 0.1x
    HudTickClock clock;
    clock.Update(100, false, 0.1f, 0.0, interval);
    // 1 ms of demo time into the tick.
    CHECK(clock.Update(101, false, 0.1f, 0.010, interval) == doctest::Approx(0.064f).epsilon(0.01));
    CHECK(clock.Update(101, false, 0.1f, 0.010 + 0.078125, interval) == doctest::Approx(0.564f).epsilon(0.01));
    // Stops at the tick if the next one is late.
    CHECK(clock.Update(101, false, 0.1f, 0.010 + 0.2, interval) == 1.f);
}

TEST_CASE("Tick clock: carries the time past the tick into the next one") {
    const float interval = 1.f / 64.f;
    HudTickClock clock;
    clock.Update(100, false, 0.1f, 0.0, interval);
    clock.Update(101, false, 0.1f, 0.0, interval);
    clock.Update(101, false, 0.1f, 0.15, interval);  // 0.96 of a tick
    // 0.02 s more: 1.088 ticks counted, the tick moves on 0.088 in.
    CHECK(clock.Update(102, false, 0.1f, 0.17, interval) == doctest::Approx(0.088f).epsilon(0.01));
}

TEST_CASE("Tick clock: back in step on the tick after a seek") {
    const float interval = 1.f / 64.f;
    const double frame = 1.0 / 30.0;  // 0.21 of a tick at 0.1x; a tick lasts 4.7 frames
    HudTickClock clock;
    double now = 0.0;
    clock.Update(5000, false, 0.1f, now, interval);  // the seek: on the tick
    int tick = 5000;
    double tickEnds = interval / 0.1;
    float firstOfTick = 1.f;
    for (int i = 0; i < 60; i++) {
        now += frame;
        if (now >= tickEnds) {
            tick++;
            tickEnds += interval / 0.1;
            firstOfTick = clock.Update(tick, false, 0.1f, now, interval);
            // Each tick starts within one frame's worth of its start, never most of a tick ahead.
            CHECK(firstOfTick <= 0.22f);
        } else {
            clock.Update(tick, false, 0.1f, now, interval);
        }
    }
}

TEST_CASE("Tick clock: holds while paused, restarts on a seek, ignores hitches") {
    const float interval = 1.f / 64.f;
    HudTickClock clock;
    clock.Update(100, false, 0.25f, 0.0, interval);
    clock.Update(101, false, 0.25f, 0.0, interval);
    float half = clock.Update(101, false, 0.25f, 0.03125, interval);
    CHECK(half == doctest::Approx(0.5f));
    CHECK(clock.Update(101, true, 0.25f, 5.0, interval) == doctest::Approx(half));
    CHECK(clock.Update(101, false, 0.25f, 5.01, interval) == doctest::Approx(0.66f).epsilon(0.01));
    // A seek lands on its tick.
    CHECK(clock.Update(5000, false, 0.25f, 5.02, interval) == 1.f);
    // A long frame (loading) doesn't jump ahead.
    float before = clock.Update(5001, false, 0.25f, 5.03, interval);
    CHECK(clock.Update(5001, false, 0.25f, 9.0, interval) == doctest::Approx(before));
}

TEST_CASE("Tick clock: turns blending on and off with the timescale") {
    const float interval = 1.f / 64.f;
    HudTickClock clock;
    clock.Update(100, false, 1.f, 0.0, interval);
    clock.Update(101, false, 1.f, 0.016, interval);
    // Slowed down mid-tick: it was at the tick at full speed, and stays there until the next one.
    CHECK(clock.Update(101, false, 0.1f, 0.03, interval) == 1.f);
    // The clock was past the tick, but carries at most this frame's 1 ms.
    CHECK(clock.Update(102, false, 0.1f, 0.04, interval) == doctest::Approx(0.064f).epsilon(0.01));
    CHECK(clock.Update(102, false, 2.f, 0.05, interval) == 1.f);
}

static std::string Distance(HudLiveState state, float speed, float threshold) {
    char text[48];
    HudFormatLimitDistance(state, speed, threshold, false, text, sizeof(text));
    return text;
}

TEST_CASE("Live state: one accuracy rule, the same as the shot verdicts") {
    const float threshold = 76.5f;  // M4A4
    CHECK(HudLiveStateFor(false, true, true, 10.f, threshold) == HudLiveState::NoPlayer);
    CHECK(HudLiveStateFor(true, false, true, 10.f, threshold) == HudLiveState::NoLimit);
    CHECK(HudLiveStateFor(true, true, false, 10.f, threshold) == HudLiveState::InAir);
    // Unknown ground state (measurement spec G5): unknown for a gun, the plain speed for a knife.
    CHECK(HudLiveStateFor(true, true, -1, 10.f, threshold) == HudLiveState::Unknown);
    CHECK(HudLiveStateFor(true, false, -1, 10.f, threshold) == HudLiveState::NoLimit);
    CHECK(std::string(HudLiveStateName(HudLiveState::Unknown)) == "unknown");
    CHECK(HudLiveStateFor(true, true, true, 76.44f, threshold) == HudLiveState::Accurate);
    // Within the slack of the threshold either way: borderline, the HUD can't tell (finding 33). Crouch-walking at
    // full speed reads here.
    CHECK(HudLiveStateFor(true, true, true, 76.46f, threshold) == HudLiveState::Borderline);
    CHECK(HudLiveStateFor(true, true, true, 76.5f, threshold) == HudLiveState::Borderline);
    CHECK(HudLiveStateFor(true, true, true, 76.54f, threshold) == HudLiveState::Borderline);
    CHECK(HudLiveStateFor(true, true, true, 76.56f, threshold) == HudLiveState::Moving);
    CHECK(HudLiveStateFor(true, true, true, 77.f, threshold) == HudLiveState::Moving);
    // In the air or unknown ground state, the speed doesn't matter.
    CHECK(HudLiveStateFor(true, true, false, 76.5f, threshold) == HudLiveState::InAir);
    CHECK(HudLiveStateFor(true, true, -1, 76.5f, threshold) == HudLiveState::Unknown);
    CHECK(std::string(HudLiveStateName(HudLiveState::Borderline)) == "borderline");
    for (float speed = 76.f; speed < 77.5f; speed += 0.01f) {
        HudLiveState state = HudLiveStateFor(true, true, true, speed, threshold);
        HudSpeedAccuracy accuracy = HudSpeedAccuracyFor(speed, threshold);
        CHECK((state == HudLiveState::Accurate) == (accuracy == HudSpeedAccuracy::Accurate));
        CHECK((state == HudLiveState::Borderline) == (accuracy == HudSpeedAccuracy::Borderline));
        CHECK((state == HudLiveState::Moving) == (accuracy == HudSpeedAccuracy::Moving));
    }
}

TEST_CASE("Speed accuracy: borderline within the slack of the threshold, either way") {
    const float threshold = 73.1f;  // AK-47
    CHECK(HudSpeedAccuracyFor(0.f, threshold) == HudSpeedAccuracy::Accurate);
    CHECK(HudSpeedAccuracyFor(73.04f, threshold) == HudSpeedAccuracy::Accurate);
    CHECK(HudSpeedAccuracyFor(threshold - kHudThresholdSlack, threshold) == HudSpeedAccuracy::Borderline);
    // The game's own crouch-walking speeds, on either side of its float threshold (finding 33).
    CHECK(HudSpeedAccuracyFor(73.099998f, threshold) == HudSpeedAccuracy::Borderline);
    CHECK(HudSpeedAccuracyFor(73.100006f, threshold) == HudSpeedAccuracy::Borderline);
    // And the demo's readings of them, up to 0.018 u/s off.
    CHECK(HudSpeedAccuracyFor(73.0875f, threshold) == HudSpeedAccuracy::Borderline);
    CHECK(HudSpeedAccuracyFor(73.116f, threshold) == HudSpeedAccuracy::Borderline);
    CHECK(HudSpeedAccuracyFor(threshold + kHudThresholdSlack, threshold) == HudSpeedAccuracy::Borderline);
    CHECK(HudSpeedAccuracyFor(73.16f, threshold) == HudSpeedAccuracy::Moving);
    CHECK(HudSpeedAccuracyFor(250.f, threshold) == HudSpeedAccuracy::Moving);
}

TEST_CASE("Distance to the limit agrees with the word") {
    const float threshold = 76.5f;
    // The numbers on screen: the limit shows as 77.
    CHECK(Distance(HudLiveState::Accurate, 10.f, threshold) == "67 under limit");
    CHECK(Distance(HudLiveState::Accurate, 75.4f, threshold) == "2 under limit");
    CHECK(Distance(HudLiveState::Accurate, 76.4f, threshold) == "1 under limit");
    CHECK(Distance(HudLiveState::Accurate, 76.44f, threshold) == "1 under limit");
    // Shown as 73 like the AK-47's limit, but under it by more than the slack.
    CHECK(Distance(HudLiveState::Accurate, 73.f, 73.1f) == "just under limit");
    CHECK(Distance(HudLiveState::Borderline, 76.46f, threshold) == "may be inaccurate");
    CHECK(Distance(HudLiveState::Borderline, 76.5f, threshold) == "may be inaccurate");
    CHECK(Distance(HudLiveState::Borderline, 76.54f, threshold) == "may be inaccurate");
    // Past the slack, shown as 77 too: moving, so never "under".
    CHECK(Distance(HudLiveState::Moving, 76.6f, threshold) == "just over limit");
    CHECK(Distance(HudLiveState::Moving, 77.f, threshold) == "just over limit");
    CHECK(Distance(HudLiveState::Moving, 77.6f, threshold) == "1 over limit");
    CHECK(Distance(HudLiveState::Moving, 225.f, threshold) == "148 over limit");
    // 156.1 against 73.1 shows as 156 and 73: 83 over, even where the float difference is a hair under 83.
    CHECK(Distance(HudLiveState::Moving, 156.0999f, 73.1f) == "83 over limit");
    CHECK(Distance(HudLiveState::InAir, 225.f, threshold) == "no accuracy in the air");
    CHECK(Distance(HudLiveState::Unknown, 10.f, threshold) == "ground state unknown");
    CHECK(Distance(HudLiveState::NoLimit, 225.f, threshold) == "no accuracy limit");
    CHECK(Distance(HudLiveState::NoPlayer, 0.f, threshold).empty());
    for (float speed = 70.f; speed < 83.f; speed += 0.01f) {
        HudLiveState state = HudLiveStateFor(true, true, true, speed, threshold);
        std::string text = Distance(state, speed, threshold);
        if (state == HudLiveState::Accurate) {
            CHECK(text.find("under") != std::string::npos);
        } else if (state == HudLiveState::Borderline) {
            CHECK(text == "may be inaccurate");
        } else {
            CHECK(text.find("over") != std::string::npos);
        }
    }
}

TEST_CASE("Inaccurate color: amber, red past full inaccuracy") {
    CHECK(HudInaccurateColor(0.3f).g == HudZoneColor(0.5f).g);
    CHECK(HudInaccurateColor(0.95f).g == HudZoneColor(0.5f).g);
    CHECK(HudInaccurateColor(0.96f).g == HudZoneColor(1.f).g);
}

TEST_CASE("Drawn speed: blends the two ticks, never beyond them") {
    CHECK(HudDrawnSpeed(100.f, 200.f, 0.f) == 100.f);
    CHECK(HudDrawnSpeed(100.f, 200.f, 0.25f) == doctest::Approx(125.f));
    CHECK(HudDrawnSpeed(100.f, 200.f, 1.f) == 200.f);
    CHECK(HudDrawnSpeed(100.f, 200.f, 1.5f) == 200.f);
    CHECK(HudDrawnSpeed(100.f, 200.f, -1.f) == 100.f);
}
