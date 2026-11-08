#pragma once

#include <cstddef>

struct HudFieldsFound {
    bool weaponServices = true;
    bool activeWeapon = true;
    bool clip = true;
    bool isScoped = true;
    bool weaponMode = true;
    bool velocityModifier = true;
    bool groundEntity = true;
    bool serverVelocity = true;
};

struct HudFieldStatus {
    bool hasWeapon = true;
    bool hasShots = true;
    bool hasScope = true;
    bool hasHits = true;
    bool hasGround = true;
    bool hasNetworkedSpeed = true;

    bool IsComplete() const { return hasWeapon && hasShots && hasScope && hasHits && hasGround && hasNetworkedSpeed; }
};

HudFieldStatus HudFieldStatusFor(const HudFieldsFound& found);

void HudFormatFieldsOff(const HudFieldStatus& status, bool speedEstimated, char* out, size_t size);

void HudFormatFieldsLog(const HudFieldStatus& status, char* out, size_t size);

inline bool HudIsLimitUnknown(const HudFieldStatus& status, bool weaponHasScopedSpeed) {
    return !status.hasScope && weaponHasScopedSpeed;
}

bool HudIsFieldHiddenIn(const char* list, const char* className, const char* fieldName);
