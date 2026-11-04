#include "hud_playback.h"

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
