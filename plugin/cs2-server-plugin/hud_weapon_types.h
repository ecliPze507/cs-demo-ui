#pragma once

#include <cstdint>

enum class HudWeaponCategory : uint8_t {
    Pistol,
    Smg,
    Rifle,
    Sniper,
    Shotgun,
    MachineGun,
    Knife,
    Grenade,
    C4,
    Taser,
    Other,
};

// Max speed of a weapon from the game's weapon data (m_flMaxSpeed), per weapon mode: 0 unscoped, 1 scoped.
struct HudWeaponSpeed {
    uint16_t itemDefinitionIndex;
    const char* className;
    float maxSpeedUnscoped;
    float maxSpeedScoped;
    HudWeaponCategory category;
};
