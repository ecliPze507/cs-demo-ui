#pragma once

#include <cstddef>
#include <cstdint>

// What the HUD panel draws, as plain data: no ImGui, no SDK, so it is unit-tested without CS2.

enum class HudShotVerdict : uint8_t;    // hud_game_shot.h
enum class HudSpeedAccuracy : uint8_t;  // hud_weapon.h
struct HudShotSummary;                  // hud_shots.h

struct HudRgba {
    uint8_t r, g, b, a;
};

// CS2's own HUD hues: the health green, an amber and the damage red. Green means accurate and nothing else; amber is
// "moving, inaccurate" whatever the speed; red is full speed, and the air.
constexpr HudRgba kHudGreen = {163, 227, 91, 255};
constexpr HudRgba kHudAmber = {242, 179, 61, 255};
constexpr HudRgba kHudRed = {239, 75, 63, 255};

// Amber up to kHudFullInaccuracyFraction, red above: the color of a speed above the accuracy threshold. Callers decide
// accurate or not with HudSpeedAccuracyFor, the one accuracy rule (hud_weapon.h).
HudRgba HudInaccurateColor(float fraction);

// Neutral color for weapons without a threshold (knife, grenades, C4, Zeus).
constexpr HudRgba kHudNeutralColor = {148, 163, 184, 255};
// A speed too close to the threshold to tell accurate or not (HudSpeedAccuracy::Borderline): a yellow between the
// accurate green and the moving amber.
constexpr HudRgba kHudBorderlineColor = {236, 214, 72, 255};
// The panel's white: its text, and a speed without a limit.
constexpr HudRgba kHudInk = {242, 242, 242, 255};

// What the panel's large word says. The panel and the logs both take it from here.
enum class HudLiveState : uint8_t {
    NoPlayer,
    NoLimit,  // a weapon without a threshold: "SPEED"
    InAir,
    Accurate,    // on the ground, under the threshold (HudSpeedAccuracyFor)
    Moving,      // on the ground, over it
    Unknown,     // a gun, but the ground state couldn't be read (measurement spec G5)
    Borderline,  // on the ground, too close to the threshold to tell (finding 33)
    Recovering,  // a shot's verdict only (Rule F, hud_game_shot.h): the live speed can't tell
};

// isOnGround: 1, 0, or -1 unknown.
HudLiveState HudLiveStateFor(bool hasPlayer, bool showsThreshold, int isOnGround, float speed, float threshold);
// The same for a gun with a limit, from the speed's accuracy.
HudLiveState HudGroundStateFor(int isOnGround, HudSpeedAccuracy accuracy);
// The state a shot's verdict is shown as, in the shot row and on the graph.
HudLiveState HudLiveStateOf(HudShotVerdict verdict);
// "no_player", "no_limit", "in_air", "accurate", "moving", "unknown", "borderline", "recovering", for the logs.
const char* HudLiveStateName(HudLiveState state);

// The panel's icons (hud_panel.cpp). Equal: at the limit (borderline).
enum class HudIcon : uint8_t { None, Check, Cross, Up, Dash, Equal };

// How the panel shows a state, live or a shot's: its word, the icon before it, its colour.
struct HudStateLook {
    const char* word;
    HudIcon icon;
    HudRgba color;
    const char* name;  // in the logs: "in_air"
};
const HudStateLook& HudLookOf(HudLiveState state);
inline const HudStateLook& HudLookOf(HudShotVerdict verdict) { return HudLookOf(HudLiveStateOf(verdict)); }
// The live speed's colour: moving turns red past full inaccuracy (fraction: of the max speed, HudBarFraction).
HudRgba HudLiveColor(HudLiveState state, float fraction);

// A speed or limit as the panel prints it: whole units, rounded to the nearest.
inline int HudShownUnits(float value) { return (int)(value + 0.5f); }

// The line under the word: "12 under limit", "just under limit", "may be inaccurate" (borderline), "just over limit",
// "3 over limit", or why there's no limit. N is the difference of the two numbers on screen (HudShownUnits), so the
// line adds up with them. It agrees with the word: an accurate speed is never "over", a moving one never "under".
// isLimitUnknown: the limit, not the ground state, is what's unknown (hud_fields.h).
void HudFormatLimitDistance(HudLiveState state, float speed, float threshold, bool isLimitUnknown, char* out,
                            size_t size);
// The shot row's line where a shot has no timing (HudFormatShotTiming): why, for one the game never read ("tick
// skipped, play slower") or that is neither accurate nor not (the live line's words); else a dash.
const char* HudShotNote(const HudShotSummary& shot);
// While a hit slows the player (hud_hits.h), the line under TAGGED: "slowed to 33%", the velocity modifier on the tick
// shown in whole percent, rounded to the nearest. False and empty once it reads 100%.
bool HudFormatSlowed(float modifier, char* out, size_t size);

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
