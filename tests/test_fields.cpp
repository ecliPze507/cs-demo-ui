#include <doctest/doctest.h>

#include <string>

#include "hud_fields.h"
#include "hud_shots.h"

static std::string FieldsOff(const HudFieldStatus& status, bool speedEstimated = false) {
    char out[96];
    HudFormatFieldsOff(status, speedEstimated, out, sizeof(out));
    return out;
}

static std::string FieldsLog(const HudFieldStatus& status) {
    char out[96];
    HudFormatFieldsLog(status, out, sizeof(out));
    return out;
}

TEST_CASE("Fields: every field found leaves nothing off") {
    HudFieldStatus status = HudFieldStatusFor(HudFieldsFound());
    CHECK(status.IsComplete());
    CHECK(FieldsOff(status) == "");
    CHECK(FieldsLog(status) == "HUD fields: all read");
}

TEST_CASE("Fields: each missing field turns off the feature it feeds, and only that") {
    SUBCASE("the velocity modifier: hits") {
        HudFieldsFound found;
        found.velocityModifier = false;
        HudFieldStatus status = HudFieldStatusFor(found);
        CHECK_FALSE(status.hasHits);
        CHECK(status.hasShots);
        CHECK(status.hasScope);
        CHECK(FieldsOff(status) == "can't show hits");
        CHECK(FieldsLog(status) == "HUD fields: off: hits");
    }
    SUBCASE("the magazine: shots") {
        HudFieldsFound found;
        found.clip = false;
        HudFieldStatus status = HudFieldStatusFor(found);
        CHECK_FALSE(status.hasShots);
        CHECK(status.hasWeapon);
        CHECK(FieldsOff(status) == "can't show shots");
        CHECK(FieldsLog(status) == "HUD fields: off: shots");
    }
    SUBCASE("the active weapon: the weapon, and with it the shots and the mode") {
        HudFieldsFound found;
        found.activeWeapon = false;
        found.isScoped = false;
        HudFieldStatus status = HudFieldStatusFor(found);
        CHECK_FALSE(status.hasWeapon);
        CHECK_FALSE(status.hasShots);
        CHECK_FALSE(status.hasScope);
        CHECK(FieldsOff(status) == "can't show weapon");
        CHECK(FieldsLog(status) == "HUD fields: off: weapon, shots, scope");
    }
    SUBCASE("the ground entity: ground") {
        HudFieldsFound found;
        found.groundEntity = false;
        CHECK(FieldsOff(HudFieldStatusFor(found)) == "can't show jumps");
    }
    SUBCASE("the networked velocity: speed estimated, said on the frames it is") {
        HudFieldsFound found;
        found.serverVelocity = false;
        HudFieldStatus status = HudFieldStatusFor(found);
        CHECK_FALSE(status.hasNetworkedSpeed);
        CHECK(FieldsLog(status) == "HUD fields: off: speed");
        CHECK(FieldsOff(status, true) == "speed estimated");
    }
}

TEST_CASE("Fields: the scope needs only one of the pawn's flag and the weapon's mode") {
    HudFieldsFound noFlag;
    noFlag.isScoped = false;
    CHECK(HudFieldStatusFor(noFlag).hasScope);
    HudFieldsFound noMode;
    noMode.weaponMode = false;
    CHECK(HudFieldStatusFor(noMode).hasScope);
    HudFieldsFound neither;
    neither.isScoped = false;
    neither.weaponMode = false;
    HudFieldStatus status = HudFieldStatusFor(neither);
    CHECK_FALSE(status.hasScope);
    CHECK(FieldsOff(status) == "can't show scope");
}

TEST_CASE("Fields: an unknown scope makes the limit unknown only for guns with a scoped speed") {
    HudFieldsFound neither;
    neither.isScoped = false;
    neither.weaponMode = false;
    HudFieldStatus status = HudFieldStatusFor(neither);
    CHECK(HudIsLimitUnknown(status, true));
    CHECK_FALSE(HudIsLimitUnknown(status, false));
    CHECK_FALSE(HudIsLimitUnknown(HudFieldStatus(), true));
}

TEST_CASE("Fields: several off, in a fixed order") {
    HudFieldsFound found;
    found.clip = false;
    found.velocityModifier = false;
    found.groundEntity = false;
    HudFieldStatus status = HudFieldStatusFor(found);
    CHECK(FieldsOff(status, true) == "can't show shots, hits, jumps  \xC2\xB7  speed estimated");
    CHECK(FieldsOff(status) == "can't show shots, hits, jumps");
    CHECK(FieldsLog(status) == "HUD fields: off: shots, hits, ground");
}

TEST_CASE("Fields: HUD_DEV_HIDE_FIELD names a field alone or with its class") {
    CHECK(HudIsFieldHiddenIn("m_flVelocityModifier", "CCSPlayerPawn", "m_flVelocityModifier"));
    CHECK(HudIsFieldHiddenIn("CCSPlayerPawn::m_bIsScoped", "CCSPlayerPawn", "m_bIsScoped"));
    CHECK_FALSE(HudIsFieldHiddenIn("CCSPlayerPawn::m_bIsScoped", "CCSWeaponBase", "m_bIsScoped"));
    const char* list = "m_iClip1, CCSWeaponBase::m_weaponMode ,m_bIsScoped";
    CHECK(HudIsFieldHiddenIn(list, "CBasePlayerWeapon", "m_iClip1"));
    CHECK(HudIsFieldHiddenIn(list, "CCSWeaponBase", "m_weaponMode"));
    CHECK(HudIsFieldHiddenIn(list, "CCSPlayerPawn", "m_bIsScoped"));
    CHECK_FALSE(HudIsFieldHiddenIn(list, "CCSPlayerPawn", "m_flVelocityModifier"));
    CHECK_FALSE(HudIsFieldHiddenIn("m_vecX", "CNetworkVelocityVector", "m_vecXY"));
    CHECK_FALSE(HudIsFieldHiddenIn("", "CCSPlayerPawn", "m_bIsScoped"));
    CHECK_FALSE(HudIsFieldHiddenIn(nullptr, "CCSPlayerPawn", "m_bIsScoped"));
    CHECK_FALSE(HudIsFieldHiddenIn(",,", "CCSPlayerPawn", "m_bIsScoped"));
}

TEST_CASE("Fields: a shot judged unknown for its scope keeps that reason after a weapon switch") {
    HudShotTracker tracker;
    HudShotLimit unknownLimit = {true, 100.f, true};
    for (int t = 100; t < 110; t++) {
        tracker.Update(t, 10.f, 100.f, true, -1, 0, unknownLimit);
    }
    tracker.Update(110, 10.f, 100.f, true, -1, 1, unknownLimit);
    REQUIRE(tracker.LatestBurst().hasShot);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Unknown);
    CHECK(tracker.LatestBurst().isLimitUnknown);
    for (int t = 111; t < 140; t++) {
        tracker.Update(t, 200.f, 0.f, false, 1, 0, HudShotLimit());
    }
    CHECK(tracker.LatestBurst().isLimitUnknown);
    HudShotTracker ground;
    ground.Update(200, 10.f, 73.f, true, -1, 1, HudShotLimit{true, 73.f});
    CHECK(ground.LatestBurst().verdict == HudShotVerdict::Unknown);
    CHECK_FALSE(ground.LatestBurst().isLimitUnknown);
    HudShotTracker known;
    known.Update(300, 10.f, 100.f, true, 1, 1, unknownLimit);
    CHECK(known.LatestBurst().verdict == HudShotVerdict::Unknown);
}
