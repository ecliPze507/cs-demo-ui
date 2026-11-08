#include "hud_game_shot.h"

#include <cmath>
#include <limits>

#include "hud_recovery.h"
#include "hud_ticks.h"
#include "hud_weapon.h"

int HudGameModeIndex(const HudWeaponSpeed* weapon, int modeIndex) {
    if (weapon != nullptr && weapon->itemDefinitionIndex == kHudEliteItemDefinitionIndex) {
        return 0;
    }
    return modeIndex == 1 ? 1 : 0;
}

bool HudIsGameModeKnown(const HudWeaponSpeed* weapon, int weaponMode, int isScoped) {
    if (weapon == nullptr || !weapon->hasModes || weaponMode != -1) {
        return true;
    }
    return weapon->maxSpeedScoped != weapon->maxSpeedUnscoped && isScoped != -1;
}

bool HudModeChangeLeavesPenalty(const HudWeaponSpeed& weapon, int k) {
    int index = k == 1 ? 1 : 0;
    return weapon.hasModes && weapon.inaccuracy.stand[index] < weapon.inaccuracy.stand[1 - index];
}

// One half-tick step of a punch part: the angle decays exponentially, then linearly along its direction (to nothing
// when less is left), then moves by its velocity, which decays too.
static void PunchStep(double a[3], double v[3]) {
    double e = std::exp(-kHudPunchDecayExponential * kHudPunchStepSeconds);
    for (int i = 0; i < 3; i++) {
        a[i] *= e;
    }
    double length = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    double linear = kHudPunchDecayLinear * kHudPunchStepSeconds;
    double f = length > linear ? 1.0 - linear / length : 0.0;
    for (int i = 0; i < 3; i++) {
        a[i] *= f;
    }
    double ev = std::exp(-kHudPunchVelocityDecay * kHudPunchStepSeconds);
    for (int i = 0; i < 3; i++) {
        double next = v[i] * ev;
        a[i] += kHudPunchStepSeconds / 2.0 * (v[i] + next);
        v[i] = next;
    }
}

static bool IsZero(const double x[3]) { return x[0] == 0.0 && x[1] == 0.0 && x[2] == 0.0; }

void HudPunchValue(const float angle[3], const float velocity[3], double steps, double out[3]) {
    out[0] = out[1] = out[2] = 0.0;
    double n = steps < 0.0 ? 0.0 : steps;
    if (!(n <= kHudPunchMaxSteps)) {
        return;  // long gone (or not a number)
    }
    double a[3] = {angle[0], angle[1], angle[2]};
    double v[3] = {velocity[0], velocity[1], velocity[2]};
    int whole = (int)std::floor(n);
    for (int k = 0; k < whole && !(IsZero(a) && IsZero(v)); k++) {
        PunchStep(a, v);
    }
    double b[3] = {a[0], a[1], a[2]};
    double vb[3] = {v[0], v[1], v[2]};
    PunchStep(b, vb);
    double r = n - whole;
    double p[3];
    for (int i = 0; i < 3; i++) {
        p[i] = a[i] * (1.0 - r) + b[i] * r;
    }
    if (std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]) < kHudPunchCutoffDegrees) {
        return;
    }
    for (int i = 0; i < 3; i++) {
        out[i] = p[i];
    }
}

double HudHitPunchOffset(const float angle[3], double ticksSinceBase) {
    if (angle[0] == 0.f && angle[1] == 0.f && angle[2] == 0.f) {
        return 0.0;
    }
    const float still[3] = {};
    double p[3];
    HudPunchValue(angle, still, kHudPunchStepsPerTick * ticksSinceBase, p);
    return kHudPunchBulletScale * std::hypot(p[0], p[1]);
}

double HudHitPunchTicksUntil(const float angle[3], double degrees) {
    double lo = 0.0;
    double hi = kHudPunchMaxSteps / (double)kHudPunchStepsPerTick;
    if (HudHitPunchOffset(angle, lo) <= degrees) {
        return 0.0;
    }
    for (int i = 0; i < kHudPunchSolveSteps; i++) {
        double mid = 0.5 * (lo + hi);
        if (HudHitPunchOffset(angle, mid) <= degrees) {
            hi = mid;
        } else {
            lo = mid;
        }
    }
    return hi;
}

int HudHitPunchMs(const float angle[3]) {
    return (int)std::lround(HudHitPunchTicksUntil(angle, 0.0) * kHudPunchTickMs);
}

double HudConeDegrees(float inaccuracy, float spread) {
    return std::atan((double)inaccuracy + (double)spread) * 180.0 / 3.14159265358979323846;
}

HudShotGame HudJudgeShot(const HudShotFacts& facts, float tickInterval) {
    HudShotGame game;
    game.hasRecord = facts.hasRecord;
    const HudWeaponSpeed* weapon = facts.weapon;
    int k = HudGameModeIndex(weapon, facts.hasRecord && facts.record.mode >= 0 ? facts.record.mode : facts.modeIndex);
    game.modeIndex = k;
    bool isCrouched = facts.isCrouched == 1;
    if (weapon != nullptr) {
        game.hasBase = true;
        game.base = weapon->inaccuracy.stand[k];
        game.fire = weapon->inaccuracy.fire[k];
        game.hasThreshold = facts.hasRecord && HudWeaponShowsThreshold(weapon->category);
        game.threshold = GetHudAccuracyThreshold(GetHudWeaponMaxSpeed(*weapon, k));
    }
    // Without a record (or when only the speed rule can tell), the penalty the shot used is the tick before's.
    game.hasPenalty = facts.hasPenaltyBefore;
    game.penalty = facts.penaltyBefore;

    const HudFireRecord& record = facts.record;
    if (facts.hasRecord && facts.punchStates > 0) {
        double offset = std::numeric_limits<double>::infinity();
        int taken = 0;
        for (int i = 0; i < facts.punchStates && i < 2; i++) {
            double o = HudHitPunchOffset(facts.punch[i].angle, facts.punch[i].ticksSinceBase);
            if (o < offset) {
                offset = o;
                taken = i;
            }
        }
        game.hasPunch = true;
        game.punchDegrees = (float)offset;
        double cone = HudConeDegrees(record.inaccuracy, record.spread);
        game.coneDegrees = (float)cone;
        game.isPunched = offset > 0.0 && offset > game.coneDegrees;
        if (game.isPunched) {
            const HudHitPunchState& state = facts.punch[taken];
            game.hasPunchTimes = true;
            game.punchShotTicks = state.ticksSinceBase;
            game.punchCleanTicks = (float)HudHitPunchTicksUntil(state.angle, cone);
            game.punchGoneTicks = (float)HudHitPunchTicksUntil(state.angle, 0.0);
        }
    }

    // With Extra, the penalty the shot used is the inaccuracy less its movement and air terms, in the air too: on a
    // take-off tick the tick before's isn't it.
    double inaccuracy = record.inaccuracy;
    if (facts.hasRecord && record.hasExtra && facts.isOnGround != -1) {
        game.hasPenalty = true;
        game.penalty = (float)(inaccuracy - record.inaccuracyMove - record.inaccuracyAir);
    }
    // Rule V. In the air whatever the record says.
    if (facts.isOnGround == 0) {
        game.isJudged = facts.hasRecord;
        game.verdict = HudShotVerdict::InAir;
        return game;
    }
    if (facts.isOnGround != 1 || !facts.hasRecord) {
        return game;
    }
    double term;
    if (record.hasExtra) {
        term = record.inaccuracyMove;
    } else if (facts.wasOnGround != 1 || !facts.hasPenaltyBefore) {
        // A landing tick: its penalty went in before the shot and can't be told from a movement term.
        return game;
    } else {
        double penalty = facts.penaltyBefore;
        double d = inaccuracy - penalty;
        if (d < 0.0) {
            // The shot tick's own recovery ran first (2.5% of shots): one tick of it, by the shot tick's stance and
            // the gun's recoil index of the tick before (the record's without it).
            if (weapon == nullptr) {
                return game;
            }
            double base = isCrouched ? weapon->inaccuracy.crouch[k] : weapon->inaccuracy.stand[k];
            double index = facts.hasRecoilIndexBefore ? facts.recoilIndexBefore : record.recoilIndex;
            double time = HudRecoveryTimeFor(weapon->recovery, isCrouched, (int)std::floor(index));
            double interval = HudTickIntervalOrDefault(tickInterval);
            if (time > 0.0) {
                penalty = base + (penalty - base) * std::pow(10.0, -interval / time);
            }
            d = inaccuracy - penalty;
        }
        term = d;
        game.penalty = (float)penalty;
    }
    game.isJudged = true;
    game.verdict = term > kHudMoveTermMin ? HudShotVerdict::Moving : HudShotVerdict::Accurate;
    return game;
}

bool HudShotAdded(const HudShotGame& game, double* added) {
    if (!game.hasBase || !game.hasPenalty) {
        return false;
    }
    *added = (double)game.penalty + (double)game.fire - (double)game.base;
    return true;
}

const char* HudFreshCauseName(HudFreshCause cause) {
    switch (cause) {
        case HudFreshCause::Landed:
            return "landing";
        case HudFreshCause::Drew:
            return "drew";
        case HudFreshCause::Scoped:
            return "scoped";
        case HudFreshCause::Unknown:
            return "unknown";
        default:
            return "";
    }
}

const char* HudFreshCauseVerb(HudFreshCause cause) {
    switch (cause) {
        case HudFreshCause::Landed:
            return "landed";
        case HudFreshCause::Drew:
            return "drew";
        case HudFreshCause::Scoped:
            return "scoped";
        default:
            return "";
    }
}

static int SlotOf(int tick) { return ((tick % kHudGameTicks) + kHudGameTicks) % kHudGameTicks; }

void HudGameTicks::Note(const HudGameTick& state) { ticks_[SlotOf(state.tick)] = state; }

const HudGameTick* HudGameTicks::At(int tick) const {
    const HudGameTick& state = ticks_[SlotOf(tick)];
    return state.tick == tick ? &state : nullptr;
}

void HudGameTicks::Clear() {
    for (HudGameTick& state : ticks_) {
        state = HudGameTick();
    }
}

int HudHitPunchMsAt(const HudGameTicks& ticks, int hitTick) {
    constexpr int kPlaces = (int)(sizeof(kHudHitPunchBefore) / sizeof(kHudHitPunchBefore[0]));
    const HudGameTick* kicks[kPlaces] = {};
    bool isCovered[kPlaces] = {};
    const HudGameTick* previous = nullptr;
    for (int tick = hitTick - kHudHitPunchBefore[0] - kHudHitPunchTicks; tick <= hitTick; tick++) {
        const HudGameTick* state = ticks.At(tick);
        if (state == nullptr || !state->hasPunch) {
            continue;
        }
        // A change from the tick read before: the punch started after that tick, up to this one.
        bool isKick =
            previous != nullptr && state->punchBaseTick != previous->punchBaseTick && state->punchBaseTick != 0;
        for (int i = 0; i < kPlaces && previous != nullptr; i++) {
            int kickTick = hitTick - kHudHitPunchBefore[i];
            if (previous->tick < kickTick && kickTick <= tick) {
                isCovered[i] = true;
                kicks[i] = isKick ? state : kicks[i];
            }
        }
        previous = state;
    }
    bool isAllCovered = true;
    for (int i = 0; i < kPlaces; i++) {
        if (kicks[i] != nullptr) {
            return HudHitPunchMs(kicks[i]->punchAngle);
        }
        isAllCovered = isAllCovered && isCovered[i];
    }
    return isAllCovered ? 0 : -1;
}

int HudPunchBaseUnit(const HudGameTick* shot) {
    // Up to 3 x the slack, a tick's two windows overlap.
    if (shot == nullptr || !shot->hasPunch || shot->recoilBaseTick <= 0 || shot->tick <= 3 * kHudPunchBaseSlackTicks) {
        return 0;
    }
    const int units[] = {1, kHudPunchStepsPerTick};
    for (int unit : units) {
        long long off = (long long)shot->recoilBaseTick - (long long)unit * shot->tick;
        if (off >= -(long long)unit * kHudPunchBaseSlackTicks && off <= (long long)unit * kHudPunchBaseSlackTicks) {
            return unit;
        }
    }
    return 0;
}

// The hit punch states of a shot: before's, and after's when it differs, against the attack time from after's own
// recoil base (kHudPunchBaseLeadTicks). False when the attack time isn't known.
static bool HudPunchStatesFrom(const HudGameTick* before, const HudGameTick& after, HudShotFacts* facts) {
    facts->punchStates = 0;
    int unit = HudPunchBaseUnit(&after);
    if (unit == 0) {
        return false;
    }
    double attack = after.recoilBaseTick / (double)unit + after.recoilBaseInterp - kHudPunchBaseLeadTicks;
    return HudPunchStatesAt(before, &after, attack, unit, facts);
}

bool HudPunchStatesAt(const HudGameTick* before, const HudGameTick* after, double attack, int baseUnit,
                      HudShotFacts* facts) {
    facts->punchStates = 0;
    if (baseUnit <= 0) {
        return false;
    }
    auto add = [&](const HudGameTick& state) {
        HudHitPunchState& punch = facts->punch[facts->punchStates++];
        for (int i = 0; i < 3; i++) {
            punch.angle[i] = state.punchAngle[i];
        }
        punch.ticksSinceBase = (float)(attack - state.punchBaseTick / (double)baseUnit);
    };
    bool hasBefore = before != nullptr && before->hasPunch;
    if (hasBefore) {
        add(*before);
    }
    bool hasAfter = after != nullptr && after->hasPunch;
    bool differs =
        hasAfter &&
        (!hasBefore || before->punchBaseTick != after->punchBaseTick || before->punchAngle[0] != after->punchAngle[0] ||
         before->punchAngle[1] != after->punchAngle[1] || before->punchAngle[2] != after->punchAngle[2]);
    if (differs) {
        add(*after);
    }
    return facts->punchStates > 0;
}

void HudFactsFromTicks(const HudGameTicks& ticks, int shotTick, const HudWeaponSpeed* weapon, HudShotFacts* facts) {
    facts->weapon = weapon;
    const HudGameTick* after = ticks.At(shotTick);
    const HudGameTick* before = ticks.At(shotTick - 1);
    uint16_t gun = weapon != nullptr ? weapon->itemDefinitionIndex : 0;
    // The gun's own fields: a tick that held another weapon has that one's (a switch on the tick before or after).
    auto holdsGun = [&](const HudGameTick* state) { return state != nullptr && (gun == 0 || state->itemDef == gun); };
    facts->modeIndex = holdsGun(before) && before->modeIndex >= 0 ? before->modeIndex
                       : holdsGun(after) && after->modeIndex >= 0 ? after->modeIndex
                                                                  : 0;
    facts->isOnGround = after != nullptr ? after->isOnGround : -1;
    facts->wasOnGround = before != nullptr ? before->isOnGround : -1;
    facts->isCrouched = after != nullptr ? after->isCrouched : -1;
    facts->hasPenaltyBefore = holdsGun(before) && before->hasPenalty;
    facts->penaltyBefore = facts->hasPenaltyBefore ? before->penalty : 0.f;
    facts->hasRecoilIndexBefore = holdsGun(before) && before->hasRecoilIndex;
    facts->recoilIndexBefore = facts->hasRecoilIndexBefore ? before->recoilIndex : 0.f;
    facts->punchStates = 0;
    if (after != nullptr) {
        HudPunchStatesFrom(before, *after, facts);
    }
}
