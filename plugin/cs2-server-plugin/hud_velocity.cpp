#include "hud_velocity.h"

#include <cmath>

const char* HudSpeedSourceName(HudSpeedSource source) {
    switch (source) {
        case HudSpeedSource::Networked:
            return "networked";
        case HudSpeedSource::Delta:
            return "delta";
        case HudSpeedSource::Zero:
            return "zero";
        default:
            return "none";
    }
}

static bool IsAxisSane(float value) {
    return std::isfinite(value) && std::fabs(value) <= kHudMaxAxisSpeed;
}

void HudVelocityTracker::Reset() {
    result_ = HudVelocityResult();
    hasLastStep_ = false;
    hasLastTick_ = false;
    pawnIndex_ = -1;
    hasInterpolationFrame_ = false;
    sampleCount_ = 0;
    deltaSpeed_ = -1.f;
    networkedState_ = NetworkedState::Unknown;
    emptyFieldSnapshots_ = 0;
}

const HudVelocityTracker::Sample& HudVelocityTracker::SampleAt(int age) const {
    return samples_[(newest_ - age + kHudDeltaWindow) % kHudDeltaWindow];
}

bool HudVelocityTracker::IsRollback(const HudVelocityInput& input) const {
    for (int age = 1; age < sampleCount_; age++) {
        const Sample& sample = SampleAt(age);
        if (input.x == sample.x && input.y == sample.y && input.z == sample.z) {
            return true;
        }
    }
    return false;
}

void HudVelocityTracker::ResetHistory(const HudVelocityInput& input) {
    if (input.pawnIndex != pawnIndex_) {
        // What was learned about the networked field holds for one pawn only (a POV demo fills it for the recording
        // player alone).
        networkedState_ = NetworkedState::Unknown;
        emptyFieldSnapshots_ = 0;
    }

    pawnIndex_ = input.pawnIndex;
    newest_ = 0;
    samples_[0] = {input.tick, input.x, input.y, input.z};
    sampleCount_ = 1;
    deltaSpeed_ = -1.f;
    hasLastStep_ = false;
}

const HudVelocityResult& HudVelocityTracker::Update(const HudVelocityInput& input) {
    // Rule 4: paused, or several frames within one tick.
    if (hasLastTick_ && input.tick == lastTick_ && input.pawnIndex == pawnIndex_) {
        return result_;
    }

    bool tickWentBack = hasLastTick_ && input.tick < lastTick_;
    bool tickJumped = hasLastTick_ && input.tick - lastTick_ > kHudMaxTickJump;
    bool interpolationFrameChanged = hasInterpolationFrame_ && input.hasInterpolationFrame &&
                                     input.interpolationFrame != interpolationFrame_;
    hasLastTick_ = true;
    lastTick_ = input.tick;
    hasInterpolationFrame_ = input.hasInterpolationFrame;
    interpolationFrame_ = input.interpolationFrame;

    if (!input.isAlive) {
        ResetHistory(input);
        result_ = HudVelocityResult();
        result_.source = HudSpeedSource::Zero;
        return result_;
    }

    bool wasReset = false;
    if (sampleCount_ == 0 || input.pawnIndex != pawnIndex_ || tickWentBack || tickJumped ||
        interpolationFrameChanged) {
        ResetHistory(input);
        wasReset = true;
    }

    // Rule 2: speed from the position changes over the window.
    bool hasNewDelta = false;
    if (!wasReset) {
        const Sample& newest = SampleAt(0);
        bool moved = input.x != newest.x || input.y != newest.y || input.z != newest.z;
        if (moved && IsRollback(input)) {
            // Prediction rolled back to a position already in the window: hold, as on a frame without a snapshot.
        } else if (moved) {
            float stepSeconds = (input.tick - newest.tick) * tickInterval_;
            float stepVx = (input.x - newest.x) / stepSeconds;
            float stepVy = (input.y - newest.y) / stepSeconds;
            float stepVz = (input.z - newest.z) / stepSeconds;
            bool isReversal = hasLastStep_ &&
                              lastStepVx_ * lastStepVx_ + lastStepVy_ * lastStepVy_ >
                                  kHudReversalMinSpeed * kHudReversalMinSpeed &&
                              stepVx * lastStepVx_ + stepVy * lastStepVy_ < 0.f;
            if (!IsAxisSane(stepVx) || !IsAxisSane(stepVy) || !IsAxisSane(stepVz)) {
                // Rule 3: a teleport the interpolation frame didn't flag.
                ResetHistory(input);
                wasReset = true;
            } else if (isReversal && !wasLastSkipped_) {
                // Faster than kHudReversalMinSpeed nothing turns back within a tick: a prediction correction. Hold, once:
                // a correction is one sample, so a second backward step in a row is real movement.
                wasLastSkipped_ = true;
            } else {
                wasLastSkipped_ = false;
                hasLastStep_ = true;
                lastStepVx_ = stepVx;
                lastStepVy_ = stepVy;
                newest_ = (newest_ + 1) % kHudDeltaWindow;
                samples_[newest_] = {input.tick, input.x, input.y, input.z};
                if (sampleCount_ < kHudDeltaWindow) {
                    sampleCount_++;
                }

                // The most recent position change at least kHudDeltaMinTicks back, else the oldest one kept.
                int age = 1;
                while (age < sampleCount_ - 1 && input.tick - SampleAt(age).tick < kHudDeltaMinTicks) {
                    age++;
                }
                const Sample& oldest = SampleAt(age);
                float seconds = (input.tick - oldest.tick) * tickInterval_;
                float dx = input.x - oldest.x;
                float dy = input.y - oldest.y;
                deltaSpeed_ = std::sqrt(dx * dx + dy * dy) / seconds;
                hasNewDelta = true;
            }
        } else if (input.tick - newest.tick > kHudStationaryTicks) {
            deltaSpeed_ = 0.f;
            // Restart the window from here so the next movement isn't averaged with the stop.
            samples_[0] = {input.tick, input.x, input.y, input.z};
            newest_ = 0;
            sampleCount_ = 1;
            hasLastStep_ = false;
        }
    }

    // Rule 1: the networked velocity, once seen filled for this pawn.
    float networkedSpeed = -1.f;
    bool isNetworkedSane = input.hasNetworkedVelocity && IsAxisSane(input.networkedX) &&
                           IsAxisSane(input.networkedY) && IsAxisSane(input.networkedZ);
    if (isNetworkedSane) {
        networkedSpeed = std::sqrt(input.networkedX * input.networkedX + input.networkedY * input.networkedY);
        if (networkedSpeed > 1.f) {
            networkedState_ = NetworkedState::Trusted;
            emptyFieldSnapshots_ = 0;
        } else if (hasNewDelta && deltaSpeed_ > kHudEmptyFieldMinDeltaSpeed && networkedState_ != NetworkedState::Empty) {
            if (++emptyFieldSnapshots_ >= kHudEmptyFieldSnapshots) {
                networkedState_ = NetworkedState::Empty;
            }
        }
    }

    result_.networkedSpeed = networkedSpeed;
    result_.deltaSpeed = wasReset ? -1.f : deltaSpeed_;
    result_.isNetworkedTrusted = networkedState_ == NetworkedState::Trusted;
    if (isNetworkedSane && networkedState_ == NetworkedState::Trusted) {
        result_.speed = networkedSpeed;
        result_.source = HudSpeedSource::Networked;
    } else if (!wasReset && deltaSpeed_ >= 0.f) {
        result_.speed = deltaSpeed_;
        result_.source = HudSpeedSource::Delta;
    } else {
        result_.speed = 0.f;
        result_.source = HudSpeedSource::Zero;
    }

    return result_;
}
