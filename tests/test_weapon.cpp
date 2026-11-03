#include <doctest/doctest.h>

#include <string>

#include "hud_weapon.h"
#include "hud_weapon_speeds.generated.h"

TEST_CASE("The generated table is sorted and has the common guns") {
    uint16_t previous = 0;
    for (const HudWeaponSpeed& weapon : kHudWeaponSpeeds) {
        CHECK(weapon.itemDefinitionIndex > previous);
        previous = weapon.itemDefinitionIndex;
    }

    const HudWeaponSpeed* ak47 = FindHudWeapon(7);
    REQUIRE(ak47 != nullptr);
    CHECK(std::string(ak47->className) == "weapon_ak47");
    CHECK(ak47->maxSpeedUnscoped == 215.f);
    CHECK(ak47->category == HudWeaponCategory::Rifle);

    const HudWeaponSpeed* awp = FindHudWeapon(9);
    REQUIRE(awp != nullptr);
    CHECK(awp->maxSpeedUnscoped == 200.f);
    CHECK(awp->maxSpeedScoped == 100.f);

    CHECK(FindHudWeapon(60000) == nullptr);
    REQUIRE(FindHudWeaponByClassName("weapon_ssg08") != nullptr);
    CHECK(FindHudWeaponByClassName("weapon_ssg08")->maxSpeedUnscoped == 230.f);
    CHECK(FindHudWeaponByClassName("weapon_nope") == nullptr);
    CHECK(FindHudWeaponByClassName(nullptr) == nullptr);
}

TEST_CASE("Accuracy threshold is 34% of the current max speed") {
    CHECK(GetHudAccuracyThreshold(215.f) == doctest::Approx(73.1f));
    CHECK(GetHudAccuracyThreshold(200.f) == doctest::Approx(68.f));
    CHECK(GetHudAccuracyThreshold(100.f) == doctest::Approx(34.f));
}

TEST_CASE("Scope picks the scoped speed") {
    const HudWeaponSpeed* awp = FindHudWeapon(9);
    const HudWeaponSpeed* ak47 = FindHudWeapon(7);
    REQUIRE(awp != nullptr);
    REQUIRE(ak47 != nullptr);

    HudWeaponModeInput unscoped;
    unscoped.hasWeaponMode = true;
    CHECK(SelectHudWeaponModeIndex(*awp, unscoped) == 0);

    HudWeaponModeInput byMode = unscoped;
    byMode.weaponMode = 1;
    CHECK(SelectHudWeaponModeIndex(*awp, byMode) == 1);
    CHECK(GetHudWeaponMaxSpeed(*awp, 1) == 100.f);

    // T4 fallback: the mode isn't filled during playback but the pawn says scoped.
    HudWeaponModeInput byScopeFlag;
    byScopeFlag.hasIsScoped = true;
    byScopeFlag.isScoped = true;
    CHECK(SelectHudWeaponModeIndex(*awp, byScopeFlag) == 1);
    // A weapon without a separate scoped speed ignores the flag.
    CHECK(SelectHudWeaponModeIndex(*ak47, byScopeFlag) == 0);
}

TEST_CASE("Threshold is shown for guns only") {
    CHECK(HudWeaponShowsThreshold(HudWeaponCategory::Rifle));
    CHECK(HudWeaponShowsThreshold(HudWeaponCategory::Sniper));
    CHECK(HudWeaponShowsThreshold(HudWeaponCategory::Pistol));
    CHECK_FALSE(HudWeaponShowsThreshold(HudWeaponCategory::Knife));
    CHECK_FALSE(HudWeaponShowsThreshold(HudWeaponCategory::Grenade));
    CHECK_FALSE(HudWeaponShowsThreshold(HudWeaponCategory::Taser));
    REQUIRE(FindHudWeapon(42) != nullptr);
    CHECK(FindHudWeapon(42)->category == HudWeaponCategory::Knife);
}
