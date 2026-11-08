#pragma once

#include <cstdint>

#include "hud_weapon.h"

// The speed of the last 640 demo ticks (10 s at 64 ticks), keyed by tick so the graph stretches in slow motion and
// freezes on pause. The graph shows the newest 128 of them by default and up to all of them when stretched
// (hud_panel_layout.h). A tick going back or jumping forward (a seek) clears it; a repeated tick keeps its first
// frame's sample (HudSpeedHistory::Store).
// After a seek or a switch of player, hud_history_store.h fills it again with the ticks before the one shown.
constexpr int kHudHistoryTicks = 640;

// Speed as a fraction of the weapon's current max speed, clamped to [0, 1]. 0 when the max speed is unknown.
float HudBarFraction(float speed, float maxSpeed);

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
    // A hit's aim punch: ms from the hit until it reads 0 (HudHitPunchMs), 0 for a hit without one (an arm, a leg, a
    // helmeted head), -1 unknown or no hit. The graph writes it over the hit's mark.
    int16_t hitPunchMs = -1;
};

class HudSpeedHistory {
   public:
    void Push(int tick, float speed, float fraction, bool hasZone, uint64_t buttons = 0, bool hasButtons = false,
              int isOnGround = 1, HudSpeedAccuracy accuracy = HudSpeedAccuracy::Moving, bool isHit = false,
              int hitPunchMs = -1);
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
