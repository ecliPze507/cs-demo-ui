#pragma once

#include <cstddef>
#include <cstdint>

// What the HUD panel draws, as plain data: no ImGui, no SDK, so it is unit-tested without CS2.

struct HudRgba {
    uint8_t r, g, b, a;
};

enum class HudSpeedZone : uint8_t {
    Accurate,  // at or below 34% of the weapon's max speed: no movement inaccuracy
    Penalty,   // between 34% and 95%: inaccuracy grows (amber gradient)
    Full,      // above 95%: full movement inaccuracy
};

// Speed as a fraction of the weapon's current max speed, clamped to [0, 1]. 0 when the max speed is unknown.
float HudBarFraction(float speed, float maxSpeed);

HudSpeedZone HudZoneFor(float fraction);

// Green in the accurate zone, amber across the penalty zone, red at full inaccuracy.
HudRgba HudZoneColor(float fraction);

// Amber up to kHudFullInaccuracyFraction, red above: the color of a speed above the accuracy threshold. Callers decide
// accurate or not with HudSpeedAccuracyFor, the one accuracy rule (hud_weapon.h).
HudRgba HudInaccurateColor(float fraction);

// Neutral color for weapons without a threshold (knife, grenades, C4, Zeus).
constexpr HudRgba kHudNeutralColor = {148, 163, 184, 255};
// A speed too close to the threshold to tell accurate or not (HudSpeedAccuracy::Borderline): a yellow between the
// accurate green and the moving amber.
constexpr HudRgba kHudBorderlineColor = {236, 214, 72, 255};

// What the panel's large word says. The panel and the logs both take it from here.
enum class HudLiveState : uint8_t {
    NoPlayer,
    NoLimit,  // a weapon without a threshold: "SPEED"
    InAir,
    Accurate,    // on the ground, under the threshold (HudSpeedAccuracyFor)
    Moving,      // on the ground, over it
    Unknown,     // a gun, but the ground state couldn't be read (measurement spec G5)
    Borderline,  // on the ground, too close to the threshold to tell (finding 33)
};

// isOnGround: 1, 0, or -1 unknown.
HudLiveState HudLiveStateFor(bool hasPlayer, bool showsThreshold, int isOnGround, float speed, float threshold);
// "no_player", "no_limit", "in_air", "accurate", "moving", "unknown", "borderline", for the logs.
const char* HudLiveStateName(HudLiveState state);

// A speed or limit as the panel prints it: whole units, rounded to the nearest.
inline int HudShownUnits(float value) { return (int)(value + 0.5f); }

// The line under the word: "12 under limit", "just under limit", "may be inaccurate" (borderline), "just over limit",
// "3 over limit", or why there's no limit. N is the difference of the two numbers on screen (HudShownUnits), so the
// line adds up with them. It agrees with the word: an accurate speed is never "over", a moving one never "under".
// isLimitUnknown: the limit, not the ground state, is what's unknown (hud_fields.h).
void HudFormatLimitDistance(HudLiveState state, float speed, float threshold, bool isLimitUnknown, char* out,
                            size_t size);

// "AK-47" for "weapon_ak47". Unknown classes get the class name without the "weapon_" prefix.
const char* HudWeaponDisplayName(const char* className);

// A hit on the graph and the shot row: a pink red, apart from the red of full inaccuracy and the air.
constexpr HudRgba kHudHitColor = {255, 82, 140, 255};

inline float HudLerp(float from, float to, float fraction) { return from + (to - from) * fraction; }

// The speed the panel draws: the blend of the tick before and this one, fraction clamped to [0, 1] (HudTickClock).
// The number, word, distance and bar use it; the shot verdicts and timings stay on the tick.
inline float HudDrawnSpeed(float previousSpeed, float speed, float fraction) {
    return HudLerp(previousSpeed, speed, fraction < 0.f ? 0.f : fraction > 1.f ? 1.f : fraction);
}
