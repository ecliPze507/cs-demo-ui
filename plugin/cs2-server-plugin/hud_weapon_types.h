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

// How fast a gun recovers from firing, from the game's weapon data (m_flRecoveryTime*): the seconds its firing
// inaccuracy takes to fall to a tenth, standing and crouched. Late in a spray each moves to its final time, linearly
// between two bullets of it (hud_recovery.h).
struct HudWeaponRecovery {
    float stand;
    float standFinal;
    float crouch;
    float crouchFinal;
    uint8_t transitionStartBullet;
    uint8_t transitionEndBullet;
};

// A weapon from the game's weapon data: max speed (m_flMaxSpeed) per weapon mode, 0 unscoped, 1 scoped; recovery; and
// cycle (m_flCycleTime), the seconds between shots, per weapon mode.
struct HudWeaponSpeed {
    uint16_t itemDefinitionIndex;
    const char* className;
    float maxSpeedUnscoped;
    float maxSpeedScoped;
    HudWeaponCategory category;
    HudWeaponRecovery recovery;
    float cycle[2];
};
