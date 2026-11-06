#pragma once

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

// Two quirks of CS2's own demo controls, reported by a tester of v1.0.0 (4 Nov 2026) and measured in m4/pausefix.

// While playing, the demo tick runs up to a few ticks ahead of the one drawn; a pause falls back to the drawn one, and
// the resume counts up through the ticks already read. With CS2's play button: 1 tick back at 1x, 2x, 0.25x and 0.5x,
// 3 to 4 at 4x, none at 0.1x; what the game shows doesn't go back with it (same position, speed and simulation time).
// Taken as a seek, it cleared the graph and the shot row whenever the demo was paused or resumed. A real seek goes
// through frames that skip (IDemoPlayer::IsSkipping), so a step back that doesn't skip, from a pause until the tick
// passes the newest one shown, is the same tick still. At most this far: as far as one update may jump ahead.
constexpr int kHudPauseStepBackTicks = 32;

// The tick each frame shows: the newest one read, through a pause's step back.
class HudPauseTick {
   public:
    // Once per frame, with the tick read.
    int Update(int tick, bool isPaused, bool isSkipping);
    void Reset() { *this = HudPauseTick(); }

   private:
    int lastTick_ = -1;
    bool canStepBack_ = false;  // from a paused frame until the tick moves past lastTick_
};

// CS2's play button resumes at 1x: its script sets the timescale to 1, then unpauses, in the same frame
// (panorama/scripts/hud/huddemocontroller, OnPlayClicked). So every pause lost the slow motion it was watched in.
// Pausing leaves the timescale alone, so the paused frames still read the speed from before. When a frame resumes at
// exactly 1x from a pause in slow motion (under 1x), this gives that speed to set back. Fast playback isn't kept: there
// a pause usually means the moment was found. A resume that keeps the speed (demo_resume, the plugin's own toolbar)
// or picks a slow speed on CS2's speed bar needs nothing. Picking 1x on the speed bar while paused looks the same as
// the play button from here, so it gets the slow motion back too; 1x picked again while playing stays.
class HudResumeSpeed {
   public:
    // Once per frame. Returns the timescale to set back, or 0 for nothing to do.
    float Update(bool isPaused, float timeScale, bool isSkipping);
    void Reset() { *this = HudResumeSpeed(); }

   private:
    bool hasFrame_ = false;
    bool wasPaused_ = false;
    float pausedTimeScale_ = 1.f;
};
