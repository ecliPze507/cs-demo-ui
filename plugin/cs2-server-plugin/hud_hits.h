#pragma once

#include "hud_ticks.h"

// A hit drops CS2's m_flVelocityModifier, which then recovers to 1 (finding 37). TrueView hands over states ahead and
// back: each reading goes by its own state's tick, against the recovery line.

constexpr float kHudHitMinDrop = 0.001f;
#ifndef HUD_CSGO
constexpr float kHudModifierRecoveryPerSecond = 0.4f;
#else
// CS:GO's recovers faster: 1/256 a tick on a 128-tick demo.
constexpr float kHudModifierRecoveryPerSecond = 0.5f;
#endif

// More than TrueView runs ahead.
constexpr int kHudHitReadings = 16;

class HudHitDetector {
   public:
    // A later frame of a tick can hold the next tick's network state: a hit first seen there goes on the next tick.
    bool Update(int tick, int pawnIndex, bool isAlive, bool hasModifier, float modifier, int stateTick = -1,
                float tickInterval = kHudDefaultTickInterval);
    // TrueView's readings run ahead of the tick shown (finding 53).
    float ModifierAt(int tick, int shownStateTick, float tickInterval = kHudDefaultTickInterval) const;
    void Reset() { *this = HudHitDetector(); }

   private:
    struct Reading {
        int tick;
        float modifier;
    };

    float LineAt(int stateTick, float tickInterval) const;
    void Anchor(int stateTick, float modifier);
    const Reading* Before(int stateTick) const;
    void Keep(int stateTick, float modifier);
    void ForgetAfter(int stateTick);
    void Accept(int stateTick, float modifier, bool isHit);

    Reading readings_[kHudHitReadings] = {};
    int readingCount_ = 0;
    struct Accepted {
        int tick;
        float modifier;
        bool isHit;
    };
    Accepted accepted_[kHudHitReadings] = {};
    int acceptedCount_ = 0;

    int pawnIndex_ = 0;
    int tick_ = -1;
    bool isHit_ = false;
    bool isPending_ = false;
    bool hasLine_ = false;
    bool isLineInStateTicks_ = false;
    int lineTick_ = 0;
    float lineModifier_ = 1.f;
};
