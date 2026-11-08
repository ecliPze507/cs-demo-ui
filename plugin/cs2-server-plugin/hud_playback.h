#pragma once

// The game's view blends the two newest ticks; in slow motion the panel does too.
constexpr float kHudSmoothMaxTimeScale = 0.5f;

class HudTickClock {
   public:
    float Update(int tick, bool isPaused, float timeScale, double nowSeconds, float tickInterval);
    float Fraction() const { return fraction_; }

   private:
    bool hasTick_ = false;
    int tick_ = 0;
    double lastNow_ = 0.0;
    double demoSecondsInTick_ = 0.0;
    float fraction_ = 1.f;
};

// CS2's pause steps the demo tick back a few ticks, the view staying put. A real seek skips frames
// (IDemoPlayer::IsSkipping).
constexpr int kHudPauseStepBackTicks = 32;

class HudPauseTick {
   public:
    int Update(int tick, bool isPaused, bool isSkipping);
    void Reset() { *this = HudPauseTick(); }

   private:
    int lastTick_ = -1;
    bool canStepBack_ = false;
};

// CS2's play button sets the timescale to 1, then unpauses, in one frame (huddemocontroller's OnPlayClicked). A pause
// keeps the timescale.
class HudResumeSpeed {
   public:
    float Update(bool isPaused, float timeScale, bool isSkipping);
    void Reset() { *this = HudResumeSpeed(); }

   private:
    bool hasFrame_ = false;
    bool wasPaused_ = false;
    float pausedTimeScale_ = 1.f;
};
