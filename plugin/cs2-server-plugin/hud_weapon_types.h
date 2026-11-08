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

// CS2's m_flRecoveryTime*: seconds for the firing penalty to fall to a tenth.
struct HudWeaponRecovery {
    float stand;
    float standFinal;
    float crouch;
    float crouchFinal;
    uint8_t transitionStartBullet;
    uint8_t transitionEndBullet;
};

// CS2's m_flInaccuracyStand, m_flInaccuracyCrouch and m_flInaccuracyFire, by weapon mode.
struct HudWeaponInaccuracy {
    float stand[2];
    float crouch[2];
    float fire[2];
};

// CS2's m_flMaxSpeed and m_flCycleTime by weapon mode, and m_bUnzoomsAfterShot. Without a second mode, m_weaponMode
// stays 0.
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
