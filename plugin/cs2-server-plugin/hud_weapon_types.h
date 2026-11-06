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

// The gun's inaccuracy from the game's weapon data, per weapon mode (0 primary, 1 secondary): the floor its firing
// penalty (m_fAccuracyPenalty) falls to standing and crouched (m_flInaccuracyStand, m_flInaccuracyCrouch), and what
// one shot adds to it (m_flInaccuracyFire). Used to tell whether the gun had recovered when a burst began
// (hud_game_shot.h).
struct HudWeaponInaccuracy {
    float stand[2];
    float crouch[2];
    float fire[2];
};

// A weapon from the game's weapon data: max speed (m_flMaxSpeed) per weapon mode, 0 unscoped, 1 scoped; recovery;
// cycle (m_flCycleTime), the seconds between shots, per weapon mode; inaccuracy; whether it has a second mode (zoom
// levels, a burst mode, a detachable silencer, the R8's alt fire; without one m_weaponMode stays 0); and whether it
// leaves its scope as it fires (m_bUnzoomsAfterShot: the AWP and the SSG 08).
struct HudWeaponSpeed {
    uint16_t itemDefinitionIndex;
    const char* className;
    float maxSpeedUnscoped;
    float maxSpeedScoped;
    HudWeaponCategory category;
    HudWeaponRecovery recovery;
    float cycle[2];
    HudWeaponInaccuracy inaccuracy;
    bool hasModes;
    bool unzoomsAfterShot;
};
