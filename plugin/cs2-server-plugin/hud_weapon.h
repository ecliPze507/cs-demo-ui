#pragma once

#include <cstdint>

#include "hud_weapon_types.h"

// Weapon max speed and the accuracy threshold. Pure logic over the generated table, unit-tested without CS2.

// Below this fraction of the weapon's current max speed, movement adds no inaccuracy (CS:GO's weapon_csbase.cpp;
// Valve never published the CS2 value, test T6/R8).
constexpr float kHudAccuracyThresholdFraction = 0.34f;
// Movement inaccuracy reaches its maximum at this fraction (end of the amber gradient).
constexpr float kHudFullInaccuracyFraction = 0.95f;
// Crouch-walking moves at exactly the threshold (34% of the max speed, for all five weapons seen in the M4 logs). The
// networked speed lands a few thousandths either side of it, and the game's movement inaccuracy only starts growing
// there, so speeds up to this fraction of the max speed above the threshold still count as accurate (0.45 u/s at 225).
constexpr float kHudThresholdSlackFraction = 0.002f;

// At or below the accuracy threshold (GetHudAccuracyThreshold), give or take the slack above.
inline bool HudIsAccurateSpeed(float speed, float threshold) {
    return speed <= threshold * (1.f + kHudThresholdSlackFraction / kHudAccuracyThresholdFraction);
}

// The weapon with this item definition index, NULL when the table doesn't have it.
const HudWeaponSpeed* FindHudWeapon(uint16_t itemDefinitionIndex);

// Fallback when the item definition index can't be read: the weapon entity's designer name, e.g. "weapon_ak47".
const HudWeaponSpeed* FindHudWeaponByClassName(const char* className);

// True for the weapons whose accuracy depends on movement speed, the ones the HUD draws the threshold for.
bool HudWeaponShowsThreshold(HudWeaponCategory category);

const char* HudWeaponCategoryName(HudWeaponCategory category);

struct HudWeaponModeInput {
    bool hasWeaponMode = false;
    int weaponMode = 0;  // m_weaponMode: 0 primary, 1 secondary (scoped, or the revolver's alternate fire)
    bool hasIsScoped = false;
    bool isScoped = false;  // the pawn's m_bIsScoped
};

// Index into the weapon's max speeds: m_weaponMode when it says secondary, else the pawn's scope flag when the weapon
// has a different scoped speed (test T4: the mode may not be filled during playback).
int SelectHudWeaponModeIndex(const HudWeaponSpeed& weapon, const HudWeaponModeInput& input);

float GetHudWeaponMaxSpeed(const HudWeaponSpeed& weapon, int modeIndex);

inline float GetHudAccuracyThreshold(float maxSpeed) {
    return kHudAccuracyThresholdFraction * maxSpeed;
}
