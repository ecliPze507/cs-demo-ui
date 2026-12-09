#include <doctest/doctest.h>

#include <cstring>
#include <string>

#include "hud_contract.h"
#include "hud_panel_layout.h"
#include "hud_settings.h"

static bool IsShownByLauncher(const char* name) {
    for (const char* shown : kHudShownSettings) {
        if (strcmp(shown, name) == 0) {
            return true;
        }
    }
    return false;
}

TEST_CASE("settings: the launcher's window shows every HUD setting") {
    for (const HudToggleSetting& toggle : kHudToggles) {
        CHECK_MESSAGE(IsShownByLauncher(toggle.name), toggle.name);
    }
    for (const char* name :
         {kHudGraphSecondsSetting, kHudStepsSetting, kHudKeysPositionSetting, kHudButtonsPositionSetting}) {
        CHECK_MESSAGE(IsShownByLauncher(name), name);
    }
}

TEST_CASE("settings: each toggle has one row in the menu, and starts at its default") {
    for (int i = 0; i < kHudToggleCount; i++) {
        int rows = 0;
        for (HudControl row : kHudMenu) {
            rows += row == HudToggleControl((HudToggle)i) ? 1 : 0;
        }
        CHECK_MESSAGE(rows == 1, kHudToggles[i].name);
        CHECK(HudIsOn((HudToggle)i) == kHudToggles[i].isOnByDefault);
        HudToggle toggle = HudToggle::KeysPanel;
        CHECK(HudToggleOf(HudToggleControl((HudToggle)i), &toggle));
        CHECK(toggle == (HudToggle)i);
    }
    HudToggle toggle = HudToggle::KeysPanel;
    CHECK_FALSE(HudToggleOf(HudControl::MenuKillSheet, &toggle));
    CHECK(std::string(HudControlName(HudToggleControl(HudToggle::KeysPanel))) == "menu_keys_panel");
}

TEST_CASE("settings: kHudToggles is in HudToggle order") {
    const struct {
        HudToggle toggle;
        const char* name;
    } names[] = {
        {HudToggle::KeysPanel, "hud_keyboard"},
        {HudToggle::KeyLanes, "hud_key_lanes"},
        {HudToggle::KillsOfPlayer, "hud_kills_of_player"},
        {HudToggle::ReplayButtons, "hud_replay_buttons"},
        {HudToggle::HitMarks, "hud_hit_marks"},
        {HudToggle::PunchLine, "hud_punch"},
        {HudToggle::ShotDetails, "hud_shot_details"},
        {HudToggle::WeaponLine, "hud_weapon_line"},
        {HudToggle::SpeedReadout, "hud_speed_readout"},
        {HudToggle::LimitDistance, "hud_limit_distance"},
        {HudToggle::Tagged, "hud_tagged"},
        {HudToggle::TickNumbers, "hud_time_axis"},
        {HudToggle::ShotVerdict, "hud_shot_verdict"},
        {HudToggle::PunchStrip, "hud_punch_strip"},
        {HudToggle::ShotInfo, "hud_shot_info"},
        {HudToggle::AllTicks, "hud_all_ticks"},
        {HudToggle::Latency, "hud_latency"},
    };
    CHECK((int)(sizeof(names) / sizeof(names[0])) == kHudToggleCount);
    for (const auto& entry : names) {
        CHECK(std::string(kHudToggles[(int)entry.toggle].name) == entry.name);
    }
}

TEST_CASE("settings: the commands the panel's controls queue") {
    CHECK(HudFlipCommand(HudToggle::PunchLine) == "hud_punch 0");
    HudSetOn(HudToggle::PunchLine, false);
    CHECK(HudFlipCommand(HudToggle::PunchLine) == "hud_punch 1");
    HudSetOn(HudToggle::PunchLine, true);
    CHECK(HudFlipCommand(HudToggle::KillsOfPlayer) == "hud_kills_of_player 1");
    CHECK_FALSE(kHudToggles[(int)HudToggle::ShotInfo].isOnByDefault);
    CHECK(HudFlipCommand(HudToggle::ShotInfo) == "hud_shot_info 1");
    CHECK(HudStepsCommand(HudStepMode::Kills) == "hud_steps 1");
    CHECK(HudStepsCommand(HudStepMode::BadShots) == "hud_steps 0");
}
