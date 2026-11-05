#include "hud_recovery.h"

#include <algorithm>
#include <cmath>

// The recoil index falls to a hundredth a second once it decays.
static constexpr double kRecoilIndexDecayPerSecond = 4.605170185988091;  // 2 ln 10

static double IntervalOf(float tickInterval) { return tickInterval > 0.f ? tickInterval : 1.0 / 64.0; }

float HudRecoveryTimeFor(const HudWeaponRecovery& recovery, bool isCrouched, int recoilIndexFloor) {
    float plain = isCrouched ? recovery.crouch : recovery.stand;
    float final = isCrouched ? recovery.crouchFinal : recovery.standFinal;
    int start = recovery.transitionStartBullet;
    int end = recovery.transitionEndBullet;
    // RemapValClamped, as the game's: with the two bullets the same, the final time from that bullet on.
    float share;
    if (end <= start) {
        share = recoilIndexFloor >= end ? 1.f : 0.f;
    } else {
        share = std::clamp((float)(recoilIndexFloor - start) / (float)(end - start), 0.f, 1.f);
    }
    return plain + (final - plain) * share;
}

int HudRecoveryWindowTicks(const HudWeaponSpeed* weapon, float tickInterval) {
    if (weapon == nullptr) {
        return kHudFallbackBurstGapTicks;
    }
    const HudWeaponRecovery& r = weapon->recovery;
    float longest = std::max(std::max(r.stand, r.standFinal), std::max(r.crouch, r.crouchFinal));
    return std::max(1, (int)std::ceil(longest / IntervalOf(tickInterval) - 1e-6));
}

void HudRecoveryClock::Note(int tick, int isCrouched) {
    int slot = ((tick % kHudRecoveryStanceTicks) + kHudRecoveryStanceTicks) % kHudRecoveryStanceTicks;
    stanceTick_[slot] = tick;
    stance_[slot] = (int8_t)(isCrouched == 1 ? 1 : isCrouched == 0 ? 0 : -1);
    hasStance_ = true;
}

int HudRecoveryClock::StanceAt(int tick) const {
    int slot = ((tick % kHudRecoveryStanceTicks) + kHudRecoveryStanceTicks) % kHudRecoveryStanceTicks;
    return hasStance_ && stanceTick_[slot] == tick ? stance_[slot] : -1;
}

HudBurstStart HudRecoveryClock::Shot(int tick, const HudWeaponSpeed* weapon, int weaponMode, int shots,
                                     float tickInterval) {
    if (shots <= 0) {
        return HudBurstStart::Continues;
    }
    if (hasShot_ && tick <= lastShotTick_) {
        recoilIndex_ += (float)shots;
        return HudBurstStart::Continues;
    }

    double interval = IntervalOf(tickInterval);
    double decay = std::exp(-kRecoilIndexDecayPerSecond * interval);
    HudBurstStart start;
    // The recoil index right before these shots: the last shot's, decayed over the ticks since.
    double index = 0.0;
    if (!hasShot_) {
        start = HudBurstStart::Unknown;
    } else if (weapon != weapon_) {
        start = HudBurstStart::Starts;  // another gun: its own recovery, long done by the time it's drawn
    } else if (weapon == nullptr) {
        start = tick - lastShotTick_ > kHudFallbackBurstGapTicks ? HudBurstStart::Starts : HudBurstStart::Continues;
    } else {
        // It decays on the ticks more than a cycle and one after the shot (the first decaying tick was the cycle's
        // tick or the one after, by the shot's moment within its tick: 1,300 AK-47 shots).
        float cycle = weapon_->cycle[weaponMode_ == 1 ? 1 : 0];
        int delay = (int)std::floor(cycle / interval + 1.0);
        int gap = tick - lastShotTick_;
        double progress = 0.0;
        bool isRecovered = false;
        index = recoilIndex_;
        for (int g = 1; g <= gap; g++) {
            float time =
                HudRecoveryTimeFor(weapon_->recovery, StanceAt(lastShotTick_ + g) == 1, (int)std::floor(index));
            progress += time > 0.f ? interval / time : 1.0;
            if (g > delay) {
                index *= decay;
            }
            if (!isRecovered && progress >= 1.0 - 1e-9) {
                isRecovered = true;
            }
            if (isRecovered && g > delay) {
                // Only the index is left to follow: closed form for the rest.
                index *= std::pow(decay, gap - g);
                break;
            }
        }
        start = isRecovered ? HudBurstStart::Starts : HudBurstStart::Continues;
    }

    hasShot_ = true;
    lastShotTick_ = tick;
    weaponMode_ = weaponMode;
    recoilIndex_ = (float)((weapon == weapon_ ? index : 0.0) + shots);
    weapon_ = weapon;
    return start;
}
