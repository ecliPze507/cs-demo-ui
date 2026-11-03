#include <doctest/doctest.h>

#include <string>

#include "hud_panel_model.h"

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
    // Crouch-walking sits exactly on the threshold, give or take rounding: the slack keeps it accurate.
    CHECK(HudZoneFor(76.508f / 225.f) == HudSpeedZone::Accurate);
    CHECK(HudZoneFor(0.3419f) == HudSpeedZone::Accurate);
    CHECK(HudZoneFor(0.3421f) == HudSpeedZone::Penalty);
    CHECK(HudZoneFor(0.95f) == HudSpeedZone::Penalty);
    CHECK(HudZoneFor(0.96f) == HudSpeedZone::Full);
}

TEST_CASE("Zone colors: green, amber to orange, red") {
    HudRgba green = HudZoneColor(0.2f);
    CHECK(green.g > green.r);
    HudRgba amber = HudZoneColor(0.343f);
    CHECK(amber.r == 255);
    CHECK(amber.g == doctest::Approx(193).epsilon(0.01));
    HudRgba orange = HudZoneColor(0.95f);
    CHECK(orange.r == 244);
    CHECK(orange.g == 81);
    HudRgba red = HudZoneColor(1.f);
    CHECK(red.r == 229);
    CHECK(red.g == 57);
    // The gradient only gets redder across the penalty zone.
    int previousGreen = 256;
    for (float f = 0.35f; f <= 0.95f; f += 0.05f) {
        int g = HudZoneColor(f).g;
        CHECK(g <= previousGreen);
        previousGreen = g;
    }
}

TEST_CASE("Weapon display names") {
    CHECK(std::string(HudWeaponDisplayName("weapon_ak47")) == "AK-47");
    CHECK(std::string(HudWeaponDisplayName("weapon_m4a1_silencer")) == "M4A1-S");
    CHECK(std::string(HudWeaponDisplayName("weapon_knife_karambit")) == "Knife");
    CHECK(std::string(HudWeaponDisplayName("weapon_bayonet")) == "Knife");
    CHECK(std::string(HudWeaponDisplayName("weapon_newthing")) == "newthing");
    CHECK(std::string(HudWeaponDisplayName(nullptr)).empty());
}

TEST_CASE("History keeps the last 128 ticks") {
    HudSpeedHistory history;
    CHECK(history.IsEmpty());
    for (int tick = 1; tick <= 200; tick++) {
        history.Push(tick, (float)tick, 0.f, true);
    }
    CHECK(history.NewestTick() == 200);
    REQUIRE(history.At(200) != nullptr);
    CHECK(history.At(200)->speed == 200.f);
    REQUIRE(history.At(73) != nullptr);
    CHECK(history.At(73)->speed == 73.f);
    CHECK(history.At(72) == nullptr);
    CHECK(history.At(201) == nullptr);
}

TEST_CASE("History: skipped ticks are empty, not samples from 128 ticks ago") {
    HudSpeedHistory history;
    for (int tick = 0; tick < 128; tick++) {
        history.Push(tick, 1.f, 0.f, true);
    }
    history.Push(130, 2.f, 0.f, true);
    CHECK(history.At(128) == nullptr);
    CHECK(history.At(129) == nullptr);
    REQUIRE(history.At(130) != nullptr);
    CHECK(history.At(130)->speed == 2.f);
    CHECK(history.At(3) != nullptr);
    CHECK(history.At(2) == nullptr);
}

TEST_CASE("History: pause repeats a tick, seeks clear") {
    HudSpeedHistory history;
    history.Push(100, 10.f, 0.f, true);
    history.Push(100, 20.f, 0.f, true);
    REQUIRE(history.At(100) != nullptr);
    CHECK(history.At(100)->speed == 20.f);

    history.Push(90, 5.f, 0.f, true);
    CHECK(history.At(100) == nullptr);
    CHECK(history.NewestTick() == 90);

    history.Push(90 + 33, 5.f, 0.f, true);
    CHECK(history.At(90) == nullptr);
    CHECK(history.NewestTick() == 123);
}
