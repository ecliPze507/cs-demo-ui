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
        CHECK(FieldsOff(status) == "hits off");
        CHECK(FieldsLog(status) == "HUD fields: off: hits");
    }
    SUBCASE("the magazine: shots") {
        HudFieldsFound found;
        found.clip = false;
        HudFieldStatus status = HudFieldStatusFor(found);
        CHECK_FALSE(status.hasShots);
        CHECK(status.hasWeapon);
        CHECK(FieldsOff(status) == "shots off");
        CHECK(FieldsLog(status) == "HUD fields: off: shots");
    }
    SUBCASE("the active weapon: the weapon, and with it the shots and the mode") {
        HudFieldsFound found;
        found.activeWeapon = false;
        found.isScoped = false;
        HudFieldStatus status = HudFieldStatusFor(found);
        CHECK_FALSE(status.hasWeapon);
        CHECK_FALSE(status.hasShots);
        CHECK_FALSE(status.hasScope);  // the mode is the weapon's own field
        // The header says it once: no "shots off" or "scope off" on top of "weapon off".
        CHECK(FieldsOff(status) == "weapon off");
        CHECK(FieldsLog(status) == "HUD fields: off: weapon, shots, scope");
    }
    SUBCASE("the ground entity: ground") {
        HudFieldsFound found;
        found.groundEntity = false;
        CHECK(FieldsOff(HudFieldStatusFor(found)) == "ground off");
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
    CHECK(FieldsOff(status) == "scope off");
}

TEST_CASE("Fields: an unknown scope makes the limit unknown only for guns with a scoped speed") {
    HudFieldsFound neither;
    neither.isScoped = false;
    neither.weaponMode = false;
    HudFieldStatus status = HudFieldStatusFor(neither);
    CHECK(HudIsLimitUnknown(status, true));         // AWP: 200 unscoped, 100 scoped
    CHECK_FALSE(HudIsLimitUnknown(status, false));  // AK-47: one speed
    CHECK_FALSE(HudIsLimitUnknown(HudFieldStatus(), true));
}

TEST_CASE("Fields: several off, in a fixed order") {
    HudFieldsFound found;
    found.clip = false;
    found.velocityModifier = false;
    found.groundEntity = false;
    HudFieldStatus status = HudFieldStatusFor(found);
    // Several in one list, shorter beside the panel's controls (in game, 5 Nov 2026).
    CHECK(FieldsOff(status, true) == "off: shots, hits, ground  \xC2\xB7  speed estimated");
    CHECK(FieldsOff(status) == "off: shots, hits, ground");
    CHECK(FieldsLog(status) == "HUD fields: off: shots, hits, ground");
}

TEST_CASE("Fields: HUD_DEV_HIDE_FIELD names a field alone or with its class") {
    CHECK(HudIsFieldHiddenIn("m_flVelocityModifier", "CCSPlayerPawn", "m_flVelocityModifier"));
    CHECK(HudIsFieldHiddenIn("CCSPlayerPawn::m_bIsScoped", "CCSPlayerPawn", "m_bIsScoped"));
    CHECK_FALSE(HudIsFieldHiddenIn("CCSPlayerPawn::m_bIsScoped", "CCSWeaponBase", "m_bIsScoped"));
    // A list, spaces allowed.
    const char* list = "m_iClip1, CCSWeaponBase::m_weaponMode ,m_bIsScoped";
    CHECK(HudIsFieldHiddenIn(list, "CBasePlayerWeapon", "m_iClip1"));
    CHECK(HudIsFieldHiddenIn(list, "CCSWeaponBase", "m_weaponMode"));
    CHECK(HudIsFieldHiddenIn(list, "CCSPlayerPawn", "m_bIsScoped"));
    CHECK_FALSE(HudIsFieldHiddenIn(list, "CCSPlayerPawn", "m_flVelocityModifier"));
    // A name is whole: m_vecX doesn't hide m_vecXY, and nothing hides nothing.
    CHECK_FALSE(HudIsFieldHiddenIn("m_vecX", "CNetworkVelocityVector", "m_vecXY"));
    CHECK_FALSE(HudIsFieldHiddenIn("", "CCSPlayerPawn", "m_bIsScoped"));
    CHECK_FALSE(HudIsFieldHiddenIn(nullptr, "CCSPlayerPawn", "m_bIsScoped"));
    CHECK_FALSE(HudIsFieldHiddenIn(",,", "CCSPlayerPawn", "m_bIsScoped"));
}

TEST_CASE("Fields: a shot judged unknown for its scope keeps that reason after a weapon switch") {
    // In game, 5 Nov 2026 (scope fields hidden): w0nderful's scoped AWP shot read "UNKNOWN · scope unknown"; once he
    // took his knife, the same shot's row said "ground state unknown", from the frame instead of the shot.
    HudShotTracker tracker;
    HudShotLimit unknownLimit = {true, 100.f, true};
    for (int t = 100; t < 110; t++) {
        tracker.Update(t, 10.f, 100.f, true, -1, 0, unknownLimit);  // the frame's ground is unknown too (G5)
    }
    tracker.Update(110, 10.f, 100.f, true, -1, 1, unknownLimit);
    REQUIRE(tracker.Summary().hasShot);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Unknown);
    CHECK(tracker.Summary().isLimitUnknown);
    // The knife: no limit, ground known again. The shot keeps its reason.
    for (int t = 111; t < 140; t++) {
        tracker.Update(t, 200.f, 0.f, false, 1, 0, HudShotLimit());
    }
    CHECK(tracker.Summary().isLimitUnknown);
    // A shot unknown for its ground state alone says so.
    HudShotTracker ground;
    ground.Update(200, 10.f, 73.f, true, -1, 1, HudShotLimit{true, 73.f});
    CHECK(ground.Summary().verdict == HudShotVerdict::Unknown);
    CHECK_FALSE(ground.Summary().isLimitUnknown);
    // An unknown limit is unknown even with the ground known (the limit is the tick before's).
    HudShotTracker known;
    known.Update(300, 10.f, 100.f, true, 1, 1, unknownLimit);
    CHECK(known.Summary().verdict == HudShotVerdict::Unknown);
}
