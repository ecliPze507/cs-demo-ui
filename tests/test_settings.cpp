#include <doctest/doctest.h>

#include <cstring>
#include <string>

#include "hud_contract.h"
#include "hud_panel_layout.h"
#include "hud_settings.h"

TEST_CASE("settings: each toggle with a menu label has one row in the menu, and starts at its default") {
    for (int i = 0; i < kHudToggleCount; i++) {
        int rows = 0;
        for (HudControl row : kHudMenu) {
            rows += row == HudToggleControl((HudToggle)i) ? 1 : 0;
        }
        CHECK_MESSAGE(rows == (kHudToggles[i].menuLabel != nullptr ? 1 : 0), kHudToggles[i].name);
        CHECK(HudIsOn((HudToggle)i) == kHudToggles[i].isOnByDefault);
        HudToggle toggle = HudToggle::KeysPanel;
        CHECK(HudToggleOf(HudToggleControl((HudToggle)i), &toggle));
        CHECK(toggle == (HudToggle)i);
    }
    HudToggle toggle = HudToggle::KeysPanel;
    CHECK_FALSE(HudToggleOf(HudControl::MenuStepBadShots, &toggle));
    CHECK(std::string(HudControlName(HudToggleControl(HudToggle::KeysPanel))) == "menu_keys_panel");
    CHECK(std::string(HudControlName(HudToggleControl(HudToggle::ShotInfo))) == "info_toggle");
}

TEST_CASE("settings: kHudToggles is in HudToggle order") {
    const struct {
        HudToggle toggle;
        const char* name;
    } names[] = {
        {HudToggle::KeysPanel, "hud_keyboard"},           {HudToggle::KeyLanes, "hud_key_lanes"},
        {HudToggle::ReplayButtons, "hud_replay_buttons"}, {HudToggle::HitMarks, "hud_hit_marks"},
        {HudToggle::WeaponLine, "hud_weapon_line"},       {HudToggle::SpeedReadout, "hud_speed_readout"},
        {HudToggle::LimitDistance, "hud_limit_distance"}, {HudToggle::Tagged, "hud_tagged"},
        {HudToggle::TickNumbers, "hud_time_axis"},        {HudToggle::ShotInfo, "hud_shot_info"},
        {HudToggle::AllTicks, "hud_all_ticks"},           {HudToggle::Latency, "hud_latency"},
        {HudToggle::ControlPanel, "hud_control_panel"},
    };
    CHECK((int)(sizeof(names) / sizeof(names[0])) == kHudToggleCount);
    for (const auto& entry : names) {
        CHECK(std::string(kHudToggles[(int)entry.toggle].name) == entry.name);
    }
}

TEST_CASE("settings: the commands the panel's controls queue") {
    CHECK(HudFlipCommand(HudToggle::HitMarks) == "hud_hit_marks 0");
    HudSetOn(HudToggle::HitMarks, false);
    CHECK(HudFlipCommand(HudToggle::HitMarks) == "hud_hit_marks 1");
    HudSetOn(HudToggle::HitMarks, true);
    CHECK(HudFlipCommand(HudToggle::Latency) == "hud_latency 1");
    CHECK_FALSE(kHudToggles[(int)HudToggle::ShotInfo].isOnByDefault);
    CHECK(HudFlipCommand(HudToggle::ShotInfo) == "hud_shot_info 1");
    CHECK(HudGetStepMode() == HudStepMode::Duels);
    CHECK(HudStepsCommand(HudStepMode::Duels) == "hud_steps 0");
    CHECK(HudStepsCommand(HudStepMode::Kills) == "hud_steps 1");
    CHECK(HudStepsCommand(HudStepMode::BadShots) == "hud_steps 2");
    CHECK(HudStepsCommand(HudStepMode::Deaths) == "hud_steps 3");
    for (int i = 0; i < kHudStepModeCount; i++) {
        HudStepMode mode = HudStepMode::Kills;
        CHECK(HudStepModeOf(HudStepTabControl((HudStepMode)i), &mode));
        CHECK(mode == (HudStepMode)i);
    }
    HudStepMode mode = HudStepMode::Duels;
    CHECK_FALSE(HudStepModeOf(HudControl::MenuFirstToggle, &mode));
    CHECK_FALSE(HudStepModeOf(HudControl::MenuArea, &mode));
}

TEST_CASE("settings: the step modes in the menu's and the control panel's order, each once") {
    bool isListed[kHudStepModeCount] = {};
    for (HudStepMode mode : kHudStepModeOrder) {
        CHECK_FALSE(isListed[(int)mode]);
        isListed[(int)mode] = true;
    }
    CHECK(kHudStepModeOrder[0] == HudStepMode::Duels);
    CHECK(kHudStepModeOrder[1] == HudStepMode::Kills);
    CHECK(kHudStepModeOrder[2] == HudStepMode::Deaths);
    CHECK(kHudStepModeOrder[3] == HudStepMode::BadShots);
}
