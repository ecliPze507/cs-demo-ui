#pragma once

#include <cstdint>

// What the HUD panel draws, as plain data: no ImGui, no SDK, so it is unit-tested without CS2.

struct HudRgba {
    uint8_t r, g, b, a;
};

enum class HudSpeedZone : uint8_t {
    Accurate,  // at or below 34% of the weapon's max speed (plus a hair, see hud_weapon.h): no movement inaccuracy
    Penalty,   // between 34% and 95%: inaccuracy grows (amber gradient)
    Full,      // above 95%: full movement inaccuracy
};

// Speed as a fraction of the weapon's current max speed, clamped to [0, 1]. 0 when the max speed is unknown.
float HudBarFraction(float speed, float maxSpeed);

HudSpeedZone HudZoneFor(float fraction);

// Green in the accurate zone, amber across the penalty zone, red at full inaccuracy.
HudRgba HudZoneColor(float fraction);

// Neutral color for weapons without a threshold (knife, grenades, C4, Zeus).
constexpr HudRgba kHudNeutralColor = {148, 163, 184, 255};

// "AK-47" for "weapon_ak47". Unknown classes get the class name without the "weapon_" prefix.
const char* HudWeaponDisplayName(const char* className);

// The speed of the last 128 demo ticks, keyed by tick so the graph stretches in slow motion and freezes on pause.
// A tick going back or jumping forward (a seek) clears it; a repeated tick replaces its sample.
constexpr int kHudHistoryTicks = 128;

struct HudHistorySample {
    int tick;
    float speed;
    float fraction;   // of the max speed at that tick, for the color
    bool hasZone;     // false for weapons without a threshold
    bool hasButtons;  // the key decoder had this player's buttons at that tick
    bool isOnGround;
    uint64_t buttons;  // InputBitMask_t, for the panel's key lanes
};

class HudSpeedHistory {
public:
    void Push(int tick, float speed, float fraction, bool hasZone, uint64_t buttons = 0, bool hasButtons = false,
              bool isOnGround = true);
    void Clear();

    bool IsEmpty() const { return newestTick_ < 0; }
    int NewestTick() const { return newestTick_; }
    // The sample at this tick, NULL when that tick has none (not seen, or older than the window).
    const HudHistorySample* At(int tick) const;

private:
    HudHistorySample samples_[kHudHistoryTicks] = {};
    bool isFilled_[kHudHistoryTicks] = {};
    int newestTick_ = -1;
};
