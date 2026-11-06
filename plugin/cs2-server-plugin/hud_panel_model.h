#pragma once

#include <cstddef>
#include <cstdint>

#include "hud_weapon.h"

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

// The speed of the last 640 demo ticks (10 s at 64 ticks), keyed by tick so the graph stretches in slow motion and
// freezes on pause. The graph shows the newest 128 of them by default and up to all of them when stretched
// (hud_panel_layout.h). A tick going back or jumping forward (a seek) clears it; a repeated tick keeps its first
// frame's sample (HudSpeedHistory::Store).
// After a seek or a switch of player, hud_history_store.h fills it again with the ticks before the one shown.
constexpr int kHudHistoryTicks = 640;

struct HudHistorySample {
    int tick;
    float speed;
    float fraction;             // of the max speed at that tick, for the color
    bool hasZone;               // false for weapons without a threshold
    bool hasButtons;            // the key decoder had this player's buttons at that tick
    int8_t isOnGround;          // 1, 0, or -1 unknown
    uint64_t buttons;           // InputBitMask_t, for the panel's key lanes
    HudSpeedAccuracy accuracy;  // HudSpeedAccuracyFor at that tick, for the curve's color
    // False for a tick the game drew no frame on (measurement spec G13): only its keys are known, from the decoder.
    bool isDrawn;
    // The player was hit on this tick: the velocity modifier dropped, and with it the speed (hud_hits.h).
    bool isHit;
};

// A hit on the graph and the shot row: a pink red, apart from the red of full inaccuracy and the air.
constexpr HudRgba kHudHitColor = {255, 82, 140, 255};

class HudSpeedHistory {
   public:
    void Push(int tick, float speed, float fraction, bool hasZone, uint64_t buttons = 0, bool hasButtons = false,
              int isOnGround = 1, HudSpeedAccuracy accuracy = HudSpeedAccuracy::Moving, bool isHit = false);
    // A tick the game drew no frame on, before the next drawn one: its keys, no speed.
    void PushUndrawn(int tick, uint64_t buttons, bool hasButtons);
    // A sample as At returns it, from a replay (hud_history_store.h).
    void Put(const HudHistorySample& sample) { Store(sample); }
    void Clear();

    bool IsEmpty() const { return newestTick_ < 0; }
    int NewestTick() const { return newestTick_; }
    // The sample at this tick, NULL when that tick has none (not seen, or older than the window).
    const HudHistorySample* At(int tick) const;

   private:
    void Store(const HudHistorySample& sample);

    HudHistorySample samples_[kHudHistoryTicks] = {};
    bool isFilled_[kHudHistoryTicks] = {};
    int newestTick_ = -1;
};

// Slow motion: how far playback is from the previous demo tick to the current one, so the panel can glide between
// them instead of stepping once per tick. Like the game's own view, the panel then shows the blend of the two ticks,
// one tick behind the newest data.
//
// The clock counts demo time per frame (real time times the timescale, nothing while paused). When the tick moves
// on, whatever the count ran past the tick length carries over, so it stays in step with the game's tick changes.
// Above kHudSmoothMaxTimeScale, a frame lands on a new tick about every frame anyway: no blending, the fraction is 1
// and the panel draws exactly what it drew before.
constexpr float kHudSmoothMaxTimeScale = 0.5f;

class HudTickClock {
   public:
    // Once per frame. nowSeconds: a steady clock. Returns the fraction, 0 at the previous tick, 1 at this one.
    float Update(int tick, bool isPaused, float timeScale, double nowSeconds, float tickInterval);
    void Reset() { *this = HudTickClock(); }
    float Fraction() const { return fraction_; }

   private:
    bool hasTick_ = false;
    int tick_ = 0;
    double lastNow_ = 0.0;
    double demoSecondsInTick_ = 0.0;
    float fraction_ = 1.f;
};

inline float HudLerp(float from, float to, float fraction) { return from + (to - from) * fraction; }

// The speed the panel draws: the blend of the tick before and this one, fraction clamped to [0, 1] (HudTickClock).
// The number, word, distance and bar use it; the shot verdicts and timings stay on the tick.
inline float HudDrawnSpeed(float previousSpeed, float speed, float fraction) {
    return HudLerp(previousSpeed, speed, fraction < 0.f ? 0.f : fraction > 1.f ? 1.f : fraction);
}
