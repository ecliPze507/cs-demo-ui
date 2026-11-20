#include "hud_weapon.h"

#include <cstring>

// The CS:GO plugin (csgo-plugin) builds this file with CS:GO's table.
#ifdef HUD_CSGO
#include "hud_weapon_speeds_csgo.generated.h"
#else
#include "hud_weapon_speeds.generated.h"
#endif

const HudWeaponSpeed* FindHudWeaponByClassName(const char* className) {
    if (className == nullptr) {
        return nullptr;
    }

    for (const HudWeaponSpeed& weapon : kHudWeaponSpeeds) {
        if (strcmp(weapon.className, className) == 0) {
            return &weapon;
        }
    }

    return nullptr;
}

const HudWeaponSpeed* FindHudWeapon(uint16_t itemDefinitionIndex) {
    int low = 0;
    int high = (int)(sizeof(kHudWeaponSpeeds) / sizeof(kHudWeaponSpeeds[0])) - 1;
    while (low <= high) {
        int middle = (low + high) / 2;
        uint16_t index = kHudWeaponSpeeds[middle].itemDefinitionIndex;
        if (index == itemDefinitionIndex) {
            return &kHudWeaponSpeeds[middle];
        }
        if (index < itemDefinitionIndex) {
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }

    return nullptr;
}

bool HudWeaponShowsThreshold(HudWeaponCategory category) {
    switch (category) {
        case HudWeaponCategory::Pistol:
        case HudWeaponCategory::Smg:
        case HudWeaponCategory::Rifle:
        case HudWeaponCategory::Sniper:
        case HudWeaponCategory::Shotgun:
        case HudWeaponCategory::MachineGun:
            return true;
        default:
            return false;
    }
}

const char* HudWeaponCategoryName(HudWeaponCategory category) {
    switch (category) {
        case HudWeaponCategory::Pistol:
            return "pistol";
        case HudWeaponCategory::Smg:
            return "smg";
        case HudWeaponCategory::Rifle:
            return "rifle";
        case HudWeaponCategory::Sniper:
            return "sniper";
        case HudWeaponCategory::Shotgun:
            return "shotgun";
        case HudWeaponCategory::MachineGun:
            return "machinegun";
        case HudWeaponCategory::Knife:
            return "knife";
        case HudWeaponCategory::Grenade:
            return "grenade";
        case HudWeaponCategory::C4:
            return "c4";
        case HudWeaponCategory::Taser:
            return "taser";
        default:
            return "other";
    }
}

int SelectHudWeaponModeIndex(const HudWeaponSpeed& weapon, const HudWeaponModeInput& input) {
    if (input.hasWeaponMode && input.weaponMode == 1) {
        return 1;
    }

    bool hasScopedSpeed = weapon.maxSpeedScoped != weapon.maxSpeedUnscoped;
    if (hasScopedSpeed && input.hasIsScoped && input.isScoped) {
        return 1;
    }

    return 0;
}

float GetHudWeaponMaxSpeed(const HudWeaponSpeed& weapon, int modeIndex) {
    return modeIndex == 1 ? weapon.maxSpeedScoped : weapon.maxSpeedUnscoped;
}

HudWeaponLimit HudWeaponLimitOf(const HudWeaponSpeed* weapon, int weaponMode, int isScoped) {
    HudWeaponLimit limit;
    if (weapon == nullptr) {
        return limit;
    }
    HudWeaponModeInput input;
    input.hasWeaponMode = weaponMode != -1;
    input.weaponMode = weaponMode;
    input.hasIsScoped = isScoped != -1;
    input.isScoped = isScoped == 1;
    limit.modeIndex = SelectHudWeaponModeIndex(*weapon, input);
    limit.maxSpeed = GetHudWeaponMaxSpeed(*weapon, limit.modeIndex);
    limit.threshold = GetHudAccuracyThreshold(limit.maxSpeed);
    limit.showsThreshold = HudWeaponShowsThreshold(weapon->category);
    return limit;
}
