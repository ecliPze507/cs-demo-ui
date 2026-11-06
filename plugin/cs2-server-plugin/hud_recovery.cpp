#include "hud_recovery.h"

#include <algorithm>
#include <cmath>

#include "hud_ticks.h"
#include "hud_weapon.h"

// The recoil index falls to a hundredth a second once it decays.
static constexpr double kRecoilIndexDecayPerSecond = 4.605170185988091;  // 2 ln 10
// The ticks' shares of their recovery times have added up to one, give or take float rounding.
static constexpr double kRecoveredProgress = 1.0 - 1e-9;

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

// Rule F (hud_game_shot.h): X, the penalty the shot used above its gun's standing floor, against what the shot before
// added (HudShotAdded, when it was the same gun; else what one shot in this mode adds), and the latest event since the
// shot before of the same gun and within kHudFreshEventWindowTicks, compared with a state of the tick before it. No
// clock on the event: the penalty's own test decides (spec revisions 2 and 3). On one tick a draw comes before a mode
// change, and both before a landing. A crouch or a stance change is no cause, nor is a shot before a tick short of its
// own recovery.
//
// A mode change can't be seen on ticks that held the gun with its mode unreadable, nor across ticks not read after one
// that was (fast playback reads one tick in a few; finding 51). It matters only for a gun with a second mode and a shot
// in the mode with the lower floor (HudModeChangeLeavesPenalty): then no cause is given, and with no event seen the
// shot is UNKNOWN, unless the gun leaves its scope as it fires and fired scoped, which means it scoped in since its
// shot before or its draw.
HudFreshPenalty HudRecoveryClock::Fresh(int tick, const HudWeaponSpeed* weapon, const HudShotGame& game) const {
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

    int from = tick - kHudFreshEventWindowTicks;
    if (isSameGun && lastShotTick_ + 1 > from) {
        from = lastShotTick_ + 1;
    }
    // The shot's own tick: its gun, in the mode it fired in (a sniper drops its scope on that tick, 380 of 380 scoped
    // AWP and SSG 08 shots in 7 corpus demos read mode 1 on the tick before and 0 on the shot's).
    HudTickState shotState;
    if (const HudTickState* kept = StateAt(tick)) {
        shotState = *kept;
    }
    shotState.heldItemDef = weapon->itemDefinitionIndex;
    shotState.heldModeIndex = (int8_t)game.modeIndex;
    auto stateOf = [&](int t) { return t == tick ? &shotState : StateAt(t); };
    bool mayHideModeChange = HudModeChangeLeavesPenalty(*weapon, game.modeIndex);
    bool isModeUnseen = false;  // after the event found: the gun held with its mode unknown, or ticks not read
    bool isUnread = false;      // a tick not read since the shot
    for (int g = tick; g >= from; g--) {
        const HudTickState* state = stateOf(g);
        const HudTickState* before = stateOf(g - 1);
        isModeUnseen = isModeUnseen || (isUnread && state != nullptr);
        if (state == nullptr || before == nullptr) {
            isUnread = true;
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
        *fresh = Fresh(tick, weapon, *game);
    }

    double interval = HudTickIntervalOrDefault(tickInterval);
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
    hasLastAdded_ = game != nullptr && HudShotAdded(*game, &lastAdded_);
    return start;
}
