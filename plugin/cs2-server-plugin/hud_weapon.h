#pragma once

#include <cstdint>

#include "hud_weapon_types.h"

// Weapon max speed and the accuracy threshold. Pure logic over the generated table, unit-tested without CS2.

// Up to this fraction of the weapon's current max speed, movement adds no inaccuracy: CS:GO's value, and CS2's own
// per-shot log agrees, judged by the horizontal speed of the shot's tick in float (docs/validation.md, findings 32
// and 33).
constexpr float kHudAccuracyThresholdFraction = 0.34f;
// Movement inaccuracy reaches its maximum at this fraction (end of the amber gradient).
constexpr float kHudFullInaccuracyFraction = 0.95f;
// How far, in u/s, the speed the HUD reads can be from the game's: the demo's m_vecVelocity was within 0.0205 of the
// game's, and the networked m_vecServerVelocity within 0.03 of that near the threshold (finding 32). Within this of the
// threshold either way, the HUD can't tell which side the game's speed was on, and the side decides: one float step
// over (0.000008 u/s) costs an AK-47 56% more inaccuracy (finding 33). Crouch-walking at full speed is right there:
// the game's speed lands exactly on the threshold for some guns and a step over for others.
constexpr float kHudThresholdSlack = 0.05f;

enum class HudSpeedAccuracy : uint8_t {
    Accurate,    // under the threshold by more than the slack: no movement inaccuracy
    Borderline,  // within the slack of it: may or may not be inaccurate
    Moving,      // over it by more than the slack: inaccurate
};

// The speed against the accuracy threshold (GetHudAccuracyThreshold), give or take the slack.
inline HudSpeedAccuracy HudSpeedAccuracyFor(float speed, float threshold) {
    if (speed > threshold + kHudThresholdSlack) {
        return HudSpeedAccuracy::Moving;
    }
    return speed >= threshold - kHudThresholdSlack ? HudSpeedAccuracy::Borderline : HudSpeedAccuracy::Accurate;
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

inline float GetHudAccuracyThreshold(float maxSpeed) { return kHudAccuracyThresholdFraction * maxSpeed; }

// A gun's limit in the mode the demo's fields give: m_weaponMode and the pawn's m_bIsScoped, -1 each when not read.
// weapon NULL: no limit.
struct HudWeaponLimit {
    int modeIndex = 0;  // SelectHudWeaponModeIndex
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool showsThreshold = false;  // HudWeaponShowsThreshold
};
HudWeaponLimit HudWeaponLimitOf(const HudWeaponSpeed* weapon, int weaponMode, int isScoped);
// The fire cycle (HudWeaponSpeed::cycle) of a m_weaponMode as read: 1 secondary, else 0 (primary, or not read).
inline int HudFireMode(int weaponMode) { return weaponMode == 1 ? 1 : 0; }
