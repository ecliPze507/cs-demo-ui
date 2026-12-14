#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <string>

#include "hud_game_shot.h"
#include "hud_panel_frame.h"
#include "hud_panel_model.h"
#include "hud_shots.h"
#include "hud_weapon.h"

TEST_CASE("State looks: one per state, a shot's by its verdict") {
    for (int i = 0; i <= (int)HudShotVerdict::Recovering; i++) {
        HudShotVerdict verdict = (HudShotVerdict)i;
        CHECK(std::string(HudLiveStateName(HudLiveStateOf(verdict))) == HudShotVerdictName(verdict));
    }
    CHECK(std::string(HudLookOf(HudShotVerdict::Accurate).word) == "ACCURATE");
    CHECK(HudLookOf(HudShotVerdict::Accurate).icon == HudIcon::Check);
    CHECK(HudLookOf(HudShotVerdict::Accurate).color.g == kHudGreen.g);
    CHECK(std::string(HudLookOf(HudShotVerdict::Recovering).word) == "RECOVERING");
    CHECK(HudLookOf(HudShotVerdict::Recovering).icon == HudIcon::Cross);
    CHECK(HudLookOf(HudShotVerdict::Recovering).color.g == kHudAmber.g);
    CHECK(HudLookOf(HudShotVerdict::InAir).color.g == kHudRed.g);
    CHECK(HudLookOf(HudShotVerdict::Borderline).icon == HudIcon::Equal);
    CHECK(HudLookOf(HudLiveState::NoLimit).icon == HudIcon::None);
    CHECK(HudLiveColor(HudLiveState::Moving, 0.95f).g == kHudAmber.g);
    CHECK(HudLiveColor(HudLiveState::Moving, 0.96f).g == kHudRed.g);
    CHECK(HudLookOf(HudShotVerdict::Moving).color.g == kHudAmber.g);
    CHECK(HudLiveColor(HudLiveState::NoLimit, 1.f).g == kHudInk.g);
}

TEST_CASE("Shot note: why a shot has no timing") {
    HudBurst shot;
    shot.hasShot = true;
    shot.verdict = HudShotVerdict::Unknown;
    shot.isTickRead = false;
    CHECK(std::string(HudShotNote(shot)) == "too fast to judge: play slower");
    shot.isTickRead = true;
    CHECK(std::string(HudShotNote(shot)) == "can't tell if in the air");
    shot.isLimitUnknown = true;
    CHECK(std::string(HudShotNote(shot)) == "can't tell if scoped");
    shot.verdict = HudShotVerdict::Borderline;
    CHECK(std::string(HudShotNote(shot)) == "may be inaccurate");
    shot.verdict = HudShotVerdict::Moving;
    CHECK(std::string(HudShotNote(shot)) == "\xE2\x80\x94");
}

TEST_CASE("Slowed: the modifier in whole percent while under 100%, as the comparison reads it") {
    char text[32] = "x";
    CHECK(HudFormatSlowed(0.2510f, text, sizeof(text)));
    CHECK(std::string(text) == "slowed to 25%");
    CHECK(HudFormatSlowed(0.2951f, text, sizeof(text)));
    CHECK(std::string(text) == "slowed to 30%");
    CHECK(HudFormatSlowed(0.9949f, text, sizeof(text)));
    CHECK(std::string(text) == "slowed to 99%");
    CHECK_FALSE(HudFormatSlowed(0.9950f, text, sizeof(text)));
    CHECK(std::string(text).empty());
    CHECK_FALSE(HudFormatSlowed(1.f, text, sizeof(text)));
    CHECK_FALSE(HudFormatSlowed(std::nanf(""), text, sizeof(text)));
    CHECK(HudFormatSlowed(0.f, text, sizeof(text)));
    CHECK(std::string(text) == "slowed to 0%");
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
    const float threshold = 76.5f;
    CHECK(HudLiveStateFor(false, true, true, 10.f, threshold) == HudLiveState::NoPlayer);
    CHECK(HudLiveStateFor(true, false, true, 10.f, threshold) == HudLiveState::NoLimit);
    CHECK(HudLiveStateFor(true, true, false, 10.f, threshold) == HudLiveState::InAir);
    CHECK(HudLiveStateFor(true, true, -1, 10.f, threshold) == HudLiveState::Unknown);
    CHECK(HudLiveStateFor(true, false, -1, 10.f, threshold) == HudLiveState::NoLimit);
    CHECK(std::string(HudLiveStateName(HudLiveState::Unknown)) == "unknown");
    CHECK(HudLiveStateFor(true, true, true, 76.44f, threshold) == HudLiveState::Accurate);
    CHECK(HudLiveStateFor(true, true, true, 76.46f, threshold) == HudLiveState::Borderline);
    CHECK(HudLiveStateFor(true, true, true, 76.5f, threshold) == HudLiveState::Borderline);
    CHECK(HudLiveStateFor(true, true, true, 76.54f, threshold) == HudLiveState::Borderline);
    CHECK(HudLiveStateFor(true, true, true, 76.56f, threshold) == HudLiveState::Moving);
    CHECK(HudLiveStateFor(true, true, true, 77.f, threshold) == HudLiveState::Moving);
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
    const float threshold = 73.1f;
    CHECK(HudSpeedAccuracyFor(0.f, threshold) == HudSpeedAccuracy::Accurate);
    CHECK(HudSpeedAccuracyFor(73.04f, threshold) == HudSpeedAccuracy::Accurate);
    CHECK(HudSpeedAccuracyFor(threshold - kHudThresholdSlack, threshold) == HudSpeedAccuracy::Borderline);
    CHECK(HudSpeedAccuracyFor(73.099998f, threshold) == HudSpeedAccuracy::Borderline);
    CHECK(HudSpeedAccuracyFor(73.100006f, threshold) == HudSpeedAccuracy::Borderline);
    CHECK(HudSpeedAccuracyFor(73.0875f, threshold) == HudSpeedAccuracy::Borderline);
    CHECK(HudSpeedAccuracyFor(73.116f, threshold) == HudSpeedAccuracy::Borderline);
    CHECK(HudSpeedAccuracyFor(threshold + kHudThresholdSlack, threshold) == HudSpeedAccuracy::Borderline);
    CHECK(HudSpeedAccuracyFor(73.16f, threshold) == HudSpeedAccuracy::Moving);
    CHECK(HudSpeedAccuracyFor(250.f, threshold) == HudSpeedAccuracy::Moving);
}

TEST_CASE("Distance to the limit agrees with the word") {
    const float threshold = 76.5f;
    CHECK(Distance(HudLiveState::Accurate, 10.f, threshold) == "67 under limit");
    CHECK(Distance(HudLiveState::Accurate, 75.4f, threshold) == "2 under limit");
    CHECK(Distance(HudLiveState::Accurate, 76.4f, threshold) == "1 under limit");
    CHECK(Distance(HudLiveState::Accurate, 76.44f, threshold) == "1 under limit");
    CHECK(Distance(HudLiveState::Accurate, 73.f, 73.1f) == "just under limit");
    CHECK(Distance(HudLiveState::Borderline, 76.46f, threshold) == "may be inaccurate");
    CHECK(Distance(HudLiveState::Borderline, 76.5f, threshold) == "may be inaccurate");
    CHECK(Distance(HudLiveState::Borderline, 76.54f, threshold) == "may be inaccurate");
    CHECK(Distance(HudLiveState::Moving, 76.6f, threshold) == "just over limit");
    CHECK(Distance(HudLiveState::Moving, 77.f, threshold) == "just over limit");
    CHECK(Distance(HudLiveState::Moving, 77.6f, threshold) == "1 over limit");
    CHECK(Distance(HudLiveState::Moving, 225.f, threshold) == "148 over limit");
    CHECK(Distance(HudLiveState::Moving, 156.0999f, 73.1f) == "83 over limit");
    CHECK(Distance(HudLiveState::InAir, 225.f, threshold) == "no accuracy in the air");
    CHECK(Distance(HudLiveState::Unknown, 10.f, threshold) == "can't tell if in the air");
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
    CHECK(HudInaccurateColor(0.3f).g == kHudAmber.g);
    CHECK(HudInaccurateColor(0.95f).g == kHudAmber.g);
    CHECK(HudInaccurateColor(0.96f).g == kHudRed.g);
    CHECK(kHudAmber.r == 242);
    CHECK(kHudRed.g == 75);
}

TEST_CASE("Drawn speed: blends the two ticks, never beyond them") {
    CHECK(HudDrawnSpeed(100.f, 200.f, 0.f) == 100.f);
    CHECK(HudDrawnSpeed(100.f, 200.f, 0.25f) == doctest::Approx(125.f));
    CHECK(HudDrawnSpeed(100.f, 200.f, 1.f) == 200.f);
    CHECK(HudDrawnSpeed(100.f, 200.f, 1.5f) == 200.f);
    CHECK(HudDrawnSpeed(100.f, 200.f, -1.f) == 100.f);
}

static HudPanelReading Holding(int tick, float speed, uint16_t itemDef, int isScoped = 0) {
    HudWeaponLimit limit = HudWeaponLimitOf(itemDef != 0 ? FindHudWeapon(itemDef) : nullptr, isScoped, isScoped);
    HudPanelReading reading;
    reading.tick = tick;
    reading.speed = speed;
    reading.showsThreshold = limit.showsThreshold;
    reading.maxSpeed = limit.maxSpeed;
    reading.threshold = limit.threshold;
    reading.isScoped = isScoped != 0;
    reading.isOnGround = 1;
    return reading;
}

TEST_CASE("Graph limit: after a death, the gun's while its ticks are on the graph") {
    auto frame = std::make_unique<HudPanelFrame>();
    frame->hasPlayer = true;
    int shownTick = -1;
    for (int tick = 100; tick < 110; tick++) {
        HudShowReading(Holding(tick, 60.f, 7), &shownTick, frame.get());
    }
    HudGraphLimit ak = HudGraphLimitOf(*frame, 640);
    CHECK(ak.showsThreshold);
    CHECK(ak.maxSpeed == 215.f);
    CHECK(ak.threshold == GetHudAccuracyThreshold(215.f));

    frame->isAlive = false;
    for (int tick = 110; tick < 120; tick++) {
        HudShowReading(Holding(tick, 0.f, 0), &shownTick, frame.get());
    }
    HudGraphLimit dead = HudGraphLimitOf(*frame, 640);
    CHECK(dead.showsThreshold);
    CHECK(dead.maxSpeed == ak.maxSpeed);
    CHECK(dead.threshold == ak.threshold);
    CHECK(HudGraphLimitOf(*frame, 11).showsThreshold);
    CHECK_FALSE(HudGraphLimitOf(*frame, 10).showsThreshold);

    frame->hasPlayer = false;
    CHECK_FALSE(HudGraphLimitOf(*frame, 640).showsThreshold);
}

TEST_CASE("Graph limit: a scoped AWP's own, and none for a knife while alive") {
    auto frame = std::make_unique<HudPanelFrame>();
    frame->hasPlayer = true;
    int shownTick = -1;
    HudShowReading(Holding(100, 20.f, 9, 1), &shownTick, frame.get());
    frame->isAlive = false;
    HudShowReading(Holding(101, 0.f, 0), &shownTick, frame.get());
    CHECK(HudGraphLimitOf(*frame, 640).maxSpeed == 100.f);

    frame->isAlive = true;
    HudShowReading(Holding(102, 0.f, 42), &shownTick, frame.get());
    HudGraphLimit knife = HudGraphLimitOf(*frame, 640);
    CHECK_FALSE(knife.showsThreshold);
    CHECK(knife.maxSpeed == 0.f);
}
