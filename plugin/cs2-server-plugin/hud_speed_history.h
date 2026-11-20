#pragma once

#include <cstdint>

#include "hud_ticks.h"
#include "hud_weapon.h"

// 10 s at the highest tick rate.
#ifndef HUD_CSGO
constexpr int kHudHistoryTicks = 640;
#else
constexpr int kHudHistoryTicks = 1280;
#endif
static_assert(kHudHistoryTicks == 10 * kHudMaxTickRate);

float HudBarFraction(float speed, float maxSpeed);

struct HudHistorySample {
    int tick;
    float speed;
    float fraction;
    bool hasZone;
    bool hasButtons;
    int8_t isOnGround;
    uint64_t buttons;
    HudSpeedAccuracy accuracy;
    bool isDrawn;
    bool isHit;
    int16_t hitPunchMs = -1;
    // The impact mark's tick is this many before a hit's (hud_game_shot.h, HudHitImpactBack).
    int8_t hitImpactBack = 1;
};

class HudSpeedHistory {
   public:
    void Push(int tick, float speed, float fraction, bool hasZone, uint64_t buttons = 0, bool hasButtons = false,
              int isOnGround = 1, HudSpeedAccuracy accuracy = HudSpeedAccuracy::Moving, bool isHit = false,
              int hitPunchMs = -1, int hitImpactBack = 1);
    void PushUndrawn(int tick, uint64_t buttons, bool hasButtons);
    void Put(const HudHistorySample& sample) { Store(sample); }
    void Clear();

    bool IsEmpty() const { return newestTick_ < 0; }
    int NewestTick() const { return newestTick_; }
    const HudHistorySample* At(int tick) const;

   private:
    void Store(const HudHistorySample& sample);

    HudHistorySample samples_[kHudHistoryTicks] = {};
    bool isFilled_[kHudHistoryTicks] = {};
    int newestTick_ = -1;
};
