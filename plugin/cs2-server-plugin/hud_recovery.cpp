#include "hud_recovery.h"

#include <algorithm>
#include <cmath>

#include "hud_ticks.h"
#include "hud_weapon.h"

static constexpr double kRecoilIndexDecayPerSecond = 4.605170185988091;  // ln 100: CS2's index falls 100x a second
static constexpr double kRecoveredProgress = 1.0 - 1e-9;

float HudRecoveryTimeFor(const HudWeaponRecovery& recovery, bool isCrouched, int recoilIndexFloor) {
    float plain = isCrouched ? recovery.crouch : recovery.stand;
    float final = isCrouched ? recovery.crouchFinal : recovery.standFinal;
    int start = recovery.transitionStartBullet;
    int end = recovery.transitionEndBullet;
    // As CS2's RemapValClamped: equal bullets switch to the final time at that bullet.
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
        return HudScaledTicks(kHudFallbackBurstGapTicks, tickInterval);
    }
    const HudWeaponRecovery& r = weapon->recovery;
    float longest = std::max(std::max(r.stand, r.standFinal), std::max(r.crouch, r.crouchFinal));
    return std::max(1, (int)std::ceil(longest / HudTickIntervalOrDefault(tickInterval) - 1e-6));
}

static int SlotOf(int tick) {
    return ((tick % kHudRecoveryStanceTicks) + kHudRecoveryStanceTicks) % kHudRecoveryStanceTicks;
}

void HudRecoveryClock::Note(int tick, const HudTickState& state) {
    Kept& kept = ticks_[SlotOf(tick)];
    kept.tick = tick;
    kept.state = state;
    if (kept.state.isCrouched != 0 && kept.state.isCrouched != 1) {
        kept.state.isCrouched = -1;
    }
    hasStance_ = true;
}

const HudTickState* HudRecoveryClock::StateAt(int tick) const {
    const Kept& kept = ticks_[SlotOf(tick)];
    return hasStance_ && kept.tick == tick ? &kept.state : nullptr;
}

int HudRecoveryClock::StanceAt(int tick) const {
    const HudTickState* state = StateAt(tick);
    return state != nullptr ? state->isCrouched : -1;
}

HudShotVerdict HudFreshVerdict(HudShotVerdict verdict, HudBurstStart start, const HudFreshPenalty& fresh) {
    if (verdict != HudShotVerdict::Accurate || start == HudBurstStart::Continues) {
        return verdict;
    }
    return fresh.isFresh ? HudShotVerdict::Recovering : fresh.isUnknown ? HudShotVerdict::Unknown : verdict;
}

// Rule F. A mode change goes unseen on ticks with the mode unread or not read at all (finding 51). A gun that unscopes
// as it fires, fired scoped, has scoped in since its shot before or its draw.
HudFreshPenalty HudRecoveryClock::Fresh(int tick, const HudWeaponSpeed* weapon, const HudShotGame& game,
                                        float tickInterval) const {
    HudFreshPenalty result;
    if (weapon == nullptr || !game.hasPenalty || !game.hasBase) {
        return result;
    }
    result.isTested = true;
    result.excess = (double)game.penalty - (double)game.base;
    bool isSameGun = hasShot_ && weapon_ == weapon;
    result.reference = isSameGun && hasLastAdded_ ? lastAdded_ : game.fire;
    if (!HudIsFreshExcess(result.excess, result.reference)) {
        return result;
    }

    int from = tick - HudScaledTicks(kHudFreshEventWindowTicks, tickInterval);
    if (isSameGun && lastShotTick_ + 1 > from) {
        from = lastShotTick_ + 1;
    }
    // CS2 unscopes a sniper on the tick it fires: take the mode it fired in.
    HudTickState shotState;
    if (const HudTickState* kept = StateAt(tick)) {
        shotState = *kept;
    }
    shotState.heldItemDef = weapon->itemDefinitionIndex;
    shotState.heldModeIndex = (int8_t)game.modeIndex;
    auto stateOf = [&](int t) { return t == tick ? &shotState : StateAt(t); };
    bool mayHideModeChange = HudModeChangeLeavesPenalty(*weapon, game.modeIndex);
    bool isModeUnseen = false;
    bool isUnread = false;
    for (int g = tick; g >= from;) {
        const HudTickState* state = stateOf(g);
        int b = g - 1;
        const HudTickState* before = stateOf(b);
        while (before == nullptr && b > g - snapshotTicks_) {
            before = stateOf(--b);
        }
        isModeUnseen = isModeUnseen || (isUnread && state != nullptr);
        if (state == nullptr || before == nullptr) {
            isUnread = true;
            g--;
        } else {
            bool isHeld = state->heldItemDef != 0 && before->heldItemDef != 0;
            bool isGun = state->heldItemDef == weapon->itemDefinitionIndex;
            bool isModeKnown = state->heldModeIndex >= 0 && before->heldModeIndex >= 0;
            HudFreshCause cause = HudFreshCause::None;
            if (isHeld && isGun && before->heldItemDef != weapon->itemDefinitionIndex) {
                cause = HudFreshCause::Drew;
            } else if (isHeld && isGun && isModeKnown && state->heldModeIndex != before->heldModeIndex) {
                cause = HudFreshCause::Scoped;
            } else if (state->isOnGround == 1 && before->isOnGround == 0) {
                cause = HudFreshCause::Landed;
            }
            if (cause != HudFreshCause::None) {
                bool isHidden = isModeUnseen && mayHideModeChange;
                result.isFresh = true;
                result.cause = isHidden ? HudFreshCause::Unknown : cause;
                result.ticks = isHidden ? -1 : tick - g;
                return result;
            }
            isModeUnseen = isModeUnseen || (isHeld && isGun && !isModeKnown);
            g = b;
        }
    }
    if (isModeUnseen && mayHideModeChange) {
        if (weapon->unzoomsAfterShot && game.modeIndex == 1) {
            result.isFresh = true;
            result.cause = HudFreshCause::Unknown;
        } else {
            result.isUnknown = true;
        }
    }
    return result;
}

HudBurstStart HudRecoveryClock::Shot(int tick, const HudWeaponSpeed* weapon, int weaponMode, int shots,
                                     float tickInterval, const HudShotGame* game, HudFreshPenalty* fresh) {
    if (fresh != nullptr) {
        *fresh = HudFreshPenalty();
    }
    if (shots <= 0) {
        return HudBurstStart::Continues;
    }
    if (hasShot_ && tick <= lastShotTick_) {
        recoilIndex_ += (float)shots;
        return HudBurstStart::Continues;
    }
    if (game != nullptr && fresh != nullptr) {
        *fresh = Fresh(tick, weapon, *game, tickInterval);
    }

    double interval = HudTickIntervalOrDefault(tickInterval);
    double decay = std::exp(-kRecoilIndexDecayPerSecond * interval);
    HudBurstStart start;
    double index = 0.0;
    if (!hasShot_) {
        start = HudBurstStart::Unknown;
    } else if (weapon != weapon_) {
        start = HudBurstStart::Starts;
    } else if (weapon == nullptr) {
        start = tick - lastShotTick_ > HudScaledTicks(kHudFallbackBurstGapTicks, tickInterval)
                    ? HudBurstStart::Starts
                    : HudBurstStart::Continues;
    } else {
        // CS2 decays the index from a tick after the cycle.
        float cycle = weapon_->cycle[HudFireMode(weaponMode_)];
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
            if (!isRecovered && progress >= kRecoveredProgress) {
                isRecovered = true;
            }
            if (isRecovered && g > delay) {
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
    hasLastAdded_ = game != nullptr && HudShotAdded(*game, &lastAdded_);
    return start;
}
