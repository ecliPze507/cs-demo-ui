#pragma once

#include <cstdint>

#include "hud_weapon_types.h"

// Weapon max speed and the accuracy threshold. Pure logic over the generated table, unit-tested without CS2.

// Up to this fraction of the weapon's current max speed, movement adds no inaccuracy: CS:GO's value, and CS2's own
// per-shot log agrees, judged by the horizontal speed of the shot's tick (docs/validation.md, finding 32).
constexpr float kHudAccuracyThresholdFraction = 0.34f;
// Movement inaccuracy reaches its maximum at this fraction (end of the amber gradient).
constexpr float kHudFullInaccuracyFraction = 0.95f;
// Speeds up to this much over the threshold, in u/s, still count as accurate. Crouch-walking moves at exactly the
// threshold, and the speed the HUD reads can be off from the game's by up to about 0.05 u/s: the demo's m_vecVelocity
// was within 0.0205 of the game's, and the networked m_vecServerVelocity within 0.03 of that near the threshold. Any
// more costs accuracy in the game: 0.0022 u/s over, an M4A4 shot was twice as inaccurate as standing (finding 32).
// The slack was 0.002 of the max speed before (0.43 u/s for an AK-47), which called such shots accurate.
constexpr float kHudThresholdSlack = 0.05f;

// At or below the accuracy threshold (GetHudAccuracyThreshold), give or take the slack above.
inline bool HudIsAccurateSpeed(float speed, float threshold) { return speed <= threshold + kHudThresholdSlack; }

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
