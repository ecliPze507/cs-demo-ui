#pragma once

#include <cstddef>

// What the HUD can't read after a CS2 update, so the panel says so instead of showing a wrong value. Every HUD field
// is optional (hud_schema_fields.h): one the game renames turns off the values it feeds, not the panel. Before this,
// they went quietly: a missing velocity modifier made every tagged shot read "stopped", a missing scope flag and mode
// judged a scoped AWP by its unscoped limit, a missing magazine left the row at "no shot yet" (UX pass, 5 Nov 2026).
// Pure, for the unit tests.

// Which of the fields a feature needs were found in the game's schema.
struct HudFieldsFound {
    bool weaponServices = true;  // CBasePlayerPawn::m_pWeaponServices
    bool activeWeapon = true;    // CPlayer_WeaponServices::m_hActiveWeapon
    bool clip = true;            // CBasePlayerWeapon::m_iClip1
    bool isScoped = true;        // CCSPlayerPawn::m_bIsScoped
    bool weaponMode = true;      // CCSWeaponBase::m_weaponMode
    bool velocityModifier = true;
    bool groundEntity = true;
    bool serverVelocity = true;  // CBaseEntity::m_vecServerVelocity and its m_vecX, m_vecY
};

// What the panel can show.
struct HudFieldStatus {
    bool hasWeapon = true;          // which gun, so its limit
    bool hasShots = true;           // shots, from the magazine
    bool hasScope = true;           // scoped or not: the limit of a gun with a scoped speed
    bool hasHits = true;            // hits, so "tagged"
    bool hasGround = true;          // on the ground or in the air
    bool hasNetworkedSpeed = true;  // the demo's speed; else from position changes (3% off at worst, test T2)

    bool IsComplete() const { return hasWeapon && hasShots && hasScope && hasHits && hasGround && hasNetworkedSpeed; }
};

HudFieldStatus HudFieldStatusFor(const HudFieldsFound& found);

// The panel header's note, e.g. "hits off", "off: shots, hits"; empty when nothing is off. speedEstimated: this frame's
// speed can only come from position changes (the field is missing, or HUD_DEV_FORCE_DELTA).
void HudFormatFieldsOff(const HudFieldStatus& status, bool speedEstimated, char* out, size_t size);

// The log's line after "HUD fields: ", for the launcher: "all read", or e.g. "off: hits, shots". One word per feature,
// in a fixed order: weapon, shots, scope, hits, ground, speed.
void HudFormatFieldsLog(const HudFieldStatus& status, char* out, size_t size);

// The limit can't be known: the weapon has a scoped speed and neither the pawn's scope flag nor the weapon's mode can
// be read. Its shots and state are then judged unknown, as with an unknown ground state (measurement spec G5).
inline bool HudIsLimitUnknown(const HudFieldStatus& status, bool weaponHasScopedSpeed) {
    return !status.hasScope && weaponHasScopedSpeed;
}

// Test runs: HUD_DEV_HIDE_FIELD="m_flVelocityModifier,CCSPlayerPawn::m_bIsScoped" makes the schema lookup miss these
// fields, as a CS2 update that renamed them would. "Class::field", or a field name alone for every class that has it.
// Set by the test bench only; schema.cpp applies it where it looks fields up. list: the variable's value.
bool HudIsFieldHiddenIn(const char* list, const char* className, const char* fieldName);
// The same, for the environment of the game process.
bool HudIsFieldHidden(const char* className, const char* fieldName);
