#include "hud_playback.h"

#include "hud_ticks.h"

int HudPauseTick::Update(int tick, bool isPaused, bool isSkipping) {
    if (isSkipping || lastTick_ < 0) {
        canStepBack_ = false;
        lastTick_ = tick;
        return tick;
    }

    if (isPaused) {
        canStepBack_ = true;
    }
    int back = lastTick_ - tick;
    if (canStepBack_ && back >= 1 && back <= kHudPauseStepBackTicks) {
        return lastTick_;
    }

    // Past the newest tick shown, or a seek: the pause is over.
    if (back != 0) {
        canStepBack_ = isPaused;
    }
    lastTick_ = tick;
    return tick;
}

float HudResumeSpeed::Update(bool isPaused, float timeScale, bool isSkipping) {
    float keep = 0.f;
    bool isResumedAtNormalSpeed = hasFrame_ && wasPaused_ && !isPaused && !isSkipping && timeScale == 1.f;
    if (isResumedAtNormalSpeed && pausedTimeScale_ > 0.f && pausedTimeScale_ < 1.f) {
        keep = pausedTimeScale_;
    }

    if (isPaused) {
        pausedTimeScale_ = timeScale;
    }
    hasFrame_ = true;
    wasPaused_ = isPaused;
    return keep;
}

float HudTickClock::Update(int tick, bool isPaused, float timeScale, double nowSeconds, float tickInterval) {
    double interval = HudTickIntervalOrDefault(tickInterval);
    double elapsed = hasTick_ ? nowSeconds - lastNow_ : 0.0;
    // A hitch (loading, alt-tab) isn't playback.
    if (elapsed < 0.0 || elapsed > 0.25) {
        elapsed = 0.0;
    }
    double demoSeconds = isPaused ? 0.0 : elapsed * timeScale;
    lastNow_ = nowSeconds;

    bool isSmoothing = timeScale > 0.f && timeScale <= kHudSmoothMaxTimeScale;
    if (!hasTick_ || tick != tick_) {
        bool isNextTick = hasTick_ && tick == tick_ + 1;
        // The count past the tick length carries over, but never more than this frame's time: the game changed tick
        // during this frame, so an excess beyond it means the clock ran ahead (after a seek, say), not that the tick
        // started earlier. A seek or a skipped tick starts on the tick.
        double carried = demoSecondsInTick_ + demoSeconds - interval;
        demoSecondsInTick_ = !isNextTick     ? interval
                             : carried > 0.0 ? (carried < demoSeconds ? carried : demoSeconds)
                                             : 0.0;
        hasTick_ = true;
        tick_ = tick;
    } else {
        demoSecondsInTick_ += demoSeconds;
    }

    // At full speed the clock stays at the tick, so slowing down mid-tick doesn't step back to the previous one.
    if (!isSmoothing) {
        demoSecondsInTick_ = interval;
    }
    float fraction = (float)(demoSecondsInTick_ / interval);
    fraction_ = !isSmoothing ? 1.f : fraction < 0.f ? 0.f : fraction > 1.f ? 1.f : fraction;
    return fraction_;
}
