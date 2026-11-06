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
