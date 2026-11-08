#pragma once

#include <cstdint>

#include "hud_weapon_types.h"

// CS2 adds no movement inaccuracy up to this share of max speed (findings 32, 33).
constexpr float kHudAccuracyThresholdFraction = 0.34f;
constexpr float kHudFullInaccuracyFraction = 0.95f;
// How far the speed read can be from CS2's (finding 32).
constexpr float kHudThresholdSlack = 0.05f;

enum class HudSpeedAccuracy : uint8_t {
    Accurate,
    Borderline,
    Moving,
};

inline HudSpeedAccuracy HudSpeedAccuracyFor(float speed, float threshold) {
    if (speed > threshold + kHudThresholdSlack) {
        return HudSpeedAccuracy::Moving;
    }
    return speed >= threshold - kHudThresholdSlack ? HudSpeedAccuracy::Borderline : HudSpeedAccuracy::Accurate;
}

const HudWeaponSpeed* FindHudWeapon(uint16_t itemDefinitionIndex);

const HudWeaponSpeed* FindHudWeaponByClassName(const char* className);

bool HudWeaponShowsThreshold(HudWeaponCategory category);

const char* HudWeaponCategoryName(HudWeaponCategory category);

struct HudWeaponModeInput {
    bool hasWeaponMode = false;
    int weaponMode = 0;
    bool hasIsScoped = false;
    bool isScoped = false;
};

// CS2 may leave m_weaponMode unfilled in playback: the scope flag stands in.
int SelectHudWeaponModeIndex(const HudWeaponSpeed& weapon, const HudWeaponModeInput& input);

float GetHudWeaponMaxSpeed(const HudWeaponSpeed& weapon, int modeIndex);

inline float GetHudAccuracyThreshold(float maxSpeed) { return kHudAccuracyThresholdFraction * maxSpeed; }

struct HudWeaponLimit {
    int modeIndex = 0;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool showsThreshold = false;
};
HudWeaponLimit HudWeaponLimitOf(const HudWeaponSpeed* weapon, int weaponMode, int isScoped);
inline int HudFireMode(int weaponMode) { return weaponMode == 1 ? 1 : 0; }
