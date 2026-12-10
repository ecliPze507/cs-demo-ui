#pragma once

#include <cstddef>
#include <cstdint>

enum class HudShotVerdict : uint8_t;
enum class HudSpeedAccuracy : uint8_t;
struct HudBurst;

struct HudRgba {
    uint8_t r, g, b, a;
};

constexpr HudRgba kHudGreen = {163, 227, 91, 255};
constexpr HudRgba kHudAmber = {242, 179, 61, 255};
constexpr HudRgba kHudRed = {239, 75, 63, 255};

HudRgba HudInaccurateColor(float fractionOfMaxSpeed);

constexpr HudRgba kHudNeutralColor = {148, 163, 184, 255};
constexpr HudRgba kHudBorderlineColor = {236, 214, 72, 255};
constexpr HudRgba kHudInk = {242, 242, 242, 255};

enum class HudLiveState : uint8_t {
    NoPlayer,
    NoLimit,
    InAir,
    Accurate,
    Moving,
    Unknown,
    Borderline,
    Recovering,
};

HudLiveState HudLiveStateFor(bool hasPlayer, bool showsThreshold, int isOnGround, float speed, float threshold);
HudLiveState HudGroundStateFor(int isOnGround, HudSpeedAccuracy accuracy);
HudLiveState HudLiveStateOf(HudShotVerdict verdict);
const char* HudLiveStateName(HudLiveState state);

enum class HudIcon : uint8_t { None, Check, Cross, Up, Dash, Equal };

struct HudStateLook {
    const char* word;
    HudIcon icon;
    HudRgba color;
    const char* name;
};
const HudStateLook& HudLookOf(HudLiveState state);
inline const HudStateLook& HudLookOf(HudShotVerdict verdict) { return HudLookOf(HudLiveStateOf(verdict)); }
HudRgba HudLiveColor(HudLiveState state, float fractionOfMaxSpeed);

inline int HudShownUnits(float value) { return (int)(value + 0.5f); }

void HudFormatLimitDistance(HudLiveState state, float speed, float threshold, bool isLimitUnknown, char* out,
                            size_t size);
const char* HudShotNote(const HudBurst& shot);

// The shot row's words: the timing, else the note, and the verdict's word where the row shows it.
struct HudShotWords {
    const char* word = "";
    char text[48] = "";
    bool hasTiming = false;
};
HudShotWords HudShotWordsOf(const HudBurst& shot, float tickInterval);
bool HudFormatSlowed(float modifier, char* out, size_t size);

const char* HudWeaponDisplayName(const char* className);

constexpr HudRgba kHudHitColor = {255, 82, 140, 255};

inline float HudLerp(float from, float to, float fraction) { return from + (to - from) * fraction; }

inline float HudDrawnSpeed(float previousSpeed, float speed, float fraction) {
    return HudLerp(previousSpeed, speed, fraction < 0.f ? 0.f : fraction > 1.f ? 1.f : fraction);
}
