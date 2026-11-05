#include "hud_hits.h"

#include "hud_velocity.h"

float HudHitDetector::LineAt(int stateTick, float tickInterval) const {
    if (lineModifier_ >= 1.f) {
        return 1.f;  // not slowed: the line is flat, before and after
    }
    float value = lineModifier_ + kHudModifierRecoveryPerSecond * tickInterval * (float)(stateTick - lineTick_);
    return value > 1.f ? 1.f : value;
}

void HudHitDetector::Anchor(int stateTick, float modifier) {
    hasLine_ = true;
    lineTick_ = stateTick;
    lineModifier_ = modifier;
}

const HudHitDetector::Reading* HudHitDetector::Before(int stateTick) const {
    const Reading* best = nullptr;
    for (int i = 0; i < readingCount_; i++) {
        if (readings_[i].tick < stateTick && (best == nullptr || readings_[i].tick > best->tick)) {
            best = &readings_[i];
        }
    }
    return best;
}

void HudHitDetector::Keep(int stateTick, float modifier) {
    for (int i = 0; i < readingCount_; i++) {
        if (readings_[i].tick == stateTick) {
            readings_[i].modifier = modifier;  // the newer reading of a state wins
            return;
        }
    }
    if (readingCount_ < kHudHitReadings) {
        readings_[readingCount_++] = {stateTick, modifier};
        return;
    }
    int oldest = 0;
    for (int i = 1; i < readingCount_; i++) {
        if (readings_[i].tick < readings_[oldest].tick) {
            oldest = i;
        }
    }
    readings_[oldest] = {stateTick, modifier};
}

void HudHitDetector::ForgetAfter(int stateTick) {
    int kept = 0;
    for (int i = 0; i < readingCount_; i++) {
        if (readings_[i].tick <= stateTick) {
            readings_[kept++] = readings_[i];
        }
    }
    readingCount_ = kept;
}

bool HudHitDetector::Update(int tick, int pawnIndex, bool isAlive, bool hasModifier, float modifier, int stateTick,
                            float tickInterval) {
    if (!isAlive || !hasModifier || pawnIndex <= 0) {
        Reset();
        return false;
    }
    bool isNewTick = tick != tick_;
    if (pawnIndex != pawnIndex_ ||
        (tick_ != -1 && isNewTick && (tick < tick_ || tick - tick_ > kHudMaxTickJump))) {
        Reset();
        isNewTick = true;
    }
    pawnIndex_ = pawnIndex;
    float interval = tickInterval > 0.f ? tickInterval : 1.f / 64.f;

    bool isStateTick = stateTick >= 0;
    int readingTick = isStateTick ? stateTick : tick;
    bool isDetected = false;
    if (!hasLine_ || isStateTick != isLineInStateTicks_) {
        // First reading, or the ticks changed numbering: a new line, no hit.
        readingCount_ = 0;
        Anchor(readingTick, modifier);
        isLineInStateTicks_ = isStateTick;
    } else {
        float expected = LineAt(readingTick, interval);
        if (modifier < expected - kHudHitMinDrop) {
            // Under the line. A hit only if lower than the state before it too: after some hits the modifier holds
            // still for a few ticks instead of recovering (MM_1 100986, FACEIT 2 87486), which is no new cut.
            const Reading* before = Before(readingTick);
            isDetected = before == nullptr || modifier < before->modifier - kHudHitMinDrop;
            Anchor(readingTick, modifier);
            if (isDetected) {
                ForgetAfter(readingTick);  // readings of later states were made without this hit
            }
        } else if (modifier <= expected + kHudHitMinDrop && readingTick > lineTick_) {
            Anchor(readingTick, modifier);  // on the line, newer: carry it forward
        }
        // Above the line: a state from before the newest hit (TrueView going back), skipped.
    }
    Keep(readingTick, modifier);

    if (isNewTick) {
        isHit_ = isDetected || isPending_;
        isPending_ = false;
        tick_ = tick;
    } else if (isDetected) {
        isPending_ = true;
    }
    return isHit_;  // a later frame of the tick gives the tick's answer
}
