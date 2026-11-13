#pragma once

#include <cstdint>

#include "hud_weapon_types.h"

// Rules V, F and P (docs/shot-report.md) on CS2's FireBullets record (hud_fire_bullets.h), mirrored in
// tools/shotreport/firebullets.go.

enum class HudShotVerdict : uint8_t {
    Accurate,
    Moving,
    InAir,
    Unknown,     // spec G5
    Borderline,  // finding 33
    Recovering,  // Rule F
};

// Shared with tools/shotreport and tools/compare_reference.py (tools/test_rules_in_sync.py).
constexpr double kHudMoveTermMin = 0.000001;
constexpr double kHudFreshPenaltyShare = 0.1;
constexpr double kHudFreshPenaltySlack = 0.0000001;
// 4 s: longer than any CS2 penalty lasts.
constexpr int kHudFreshEventWindowTicks = 256;
// CS2's aim punch model (finding 41).
constexpr double kHudPunchStepSeconds = 0.0078125;
constexpr double kHudPunchDecayExponential = 8.0;
constexpr double kHudPunchDecayLinear = 18.0;
constexpr double kHudPunchVelocityDecay = 4.5;
constexpr double kHudPunchCutoffDegrees = 0.03125;
constexpr int kHudPunchStepsPerTick = 2;
// Every CS2 punch reads 0 by then.
constexpr int kHudPunchMaxSteps = 3000;
// CS2 fires at eye angles + 2 x punch.
constexpr double kHudPunchBulletScale = 2.0;
// CS2 writes a shot's recoil base time this long after its attack.
constexpr double kHudPunchBaseLeadTicks = 0.5;
constexpr int kHudPunchSolveSteps = 40;

// Dual Berettas: the record's mode is the hand, not a weapon mode.
constexpr uint16_t kHudEliteItemDefinitionIndex = 2;
int HudGameModeIndex(const HudWeaponSpeed* weapon, int modeIndex);
// Finding 51.
bool HudIsGameModeKnown(const HudWeaponSpeed* weapon, int weaponMode, int isScoped);
bool HudModeChangeLeavesPenalty(const HudWeaponSpeed& weapon, int k);

void HudPunchValue(const float angle[3], const float velocity[3], double steps, double out[3]);
// Roll turns the view, not the bullet.
double HudHitPunchOffset(const float angle[3], double ticksSinceBase);
// A hit punch only shrinks, so this bisects.
double HudHitPunchTicksUntil(const float angle[3], double degrees);
// CS2 steps the punch at 128 Hz whatever the demo's tick rate.
constexpr double kHudPunchTickMs = kHudPunchStepSeconds * kHudPunchStepsPerTick * 1000.0;
// CS2 writes a hit's punch on the damage tick with its base 2 ticks on: bullets get the whole kick from the tick after
// the damage, and it shrinks from the base (finding 59).
constexpr double kHudHitPunchHeldTicks = 1.0;
int HudHitPunchMs(const float angle[3]);
// CS2's inaccuracy and spread are tangents.
double HudConeDegrees(float inaccuracy, float spread);

struct HudFireRecord {
    float inaccuracy = 0.f;
    float spread = 0.f;
    float recoilIndex = 0.f;
    bool hasExtra = false;
    float inaccuracyMove = 0.f;
    float inaccuracyAir = 0.f;
    int mode = -1;
};

struct HudHitPunchState {
    float angle[3] = {};
    float ticksSinceBase = 0.f;
};

struct HudShotFacts {
    const HudWeaponSpeed* weapon = nullptr;
    int modeIndex = 0;
    int isOnGround = -1;
    int wasOnGround = -1;
    int isCrouched = -1;
    bool hasRecord = false;
    HudFireRecord record;
    bool hasPenaltyBefore = false;
    float penaltyBefore = 0.f;
    bool hasRecoilIndexBefore = false;
    float recoilIndexBefore = 0.f;
    int punchStates = 0;
    HudHitPunchState punch[2];
};

struct HudShotGame {
    bool hasRecord = false;
    bool isJudged = false;
    HudShotVerdict verdict = HudShotVerdict::Accurate;
    bool hasPenalty = false;
    float penalty = 0.f;
    bool hasBase = false;
    float base = 0.f;
    float fire = 0.f;
    int modeIndex = 0;
    // Of the record's mode (finding 49).
    bool hasThreshold = false;
    float threshold = 0.f;
    bool hasPunch = false;
    float punchDegrees = 0.f;
    float coneDegrees = 0.f;
    bool isPunched = false;
    bool hasPunchTimes = false;
    float punchShotTicks = 0.f;
    float punchCleanTicks = 0.f;
    float punchGoneTicks = 0.f;
    int hitsEnemy = -1;
};

HudShotGame HudJudgeShot(const HudShotFacts& facts, float tickInterval);

inline HudShotVerdict HudRecordVerdict(const HudShotGame* game, HudShotVerdict bySpeed) {
    return game != nullptr && game->isJudged ? game->verdict : bySpeed;
}

// Not the penalty after the shot: CS2 sets that to the unscoped floor after a scoped AWP or SSG 08 shot.
bool HudShotAdded(const HudShotGame& game, double* added);

enum class HudFreshCause : uint8_t {
    None,
    Landed,
    Drew,
    Scoped,
    Unknown,  // finding 51
};
// The shot report's words.
const char* HudFreshCauseName(HudFreshCause cause);
const char* HudFreshCauseVerb(HudFreshCause cause);

inline bool HudIsFreshExcess(double excess, double reference) {
    return excess > kHudFreshPenaltyShare * reference + kHudFreshPenaltySlack;
}

struct HudGameTick {
    int tick = -2147483647 - 1;
    int8_t isOnGround = -1;
    int8_t isCrouched = -1;
    uint16_t itemDef = 0;
    int8_t modeIndex = -1;
    bool hasPenalty = false;
    float penalty = 0.f;
    bool hasRecoilIndex = false;
    float recoilIndex = 0.f;
    bool hasSpeed = false;
    float speed = 0.f;
    bool hasPunch = false;
    float punchAngle[3] = {};
    int32_t punchBaseTick = 0;
    int32_t recoilBaseTick = 0;
    float recoilBaseInterp = 0.f;
};

constexpr int kHudGameTicks = 64;

class HudGameTicks {
   public:
    void Note(const HudGameTick& state);
    const HudGameTick* At(int tick) const;
    void Clear();

   private:
    HudGameTick ticks_[kHudGameTicks];
};

// CS2 starts a hit's punch this many ticks before its mark (hud_hits.h), likeliest first; the history file too
// (docs/history.md, version 9).
inline constexpr int kHudHitPunchBefore[] = {2, 1};
constexpr int kHudHitPunchMaxReadGapTicks = 4;

// The impact mark goes on the tick after the damage: that many ticks before the speed cut. The kick's tick is the
// damage tick; without a kick the damage is 2 ticks before the cut (finding 59).
int HudHitImpactBack(int kickBefore);

// CS2's punch base tick is on the pawn's own clock: only its change tells. kickBefore: how many ticks before the hit
// the kick was, 0 without one.
int HudHitPunchMsAt(const HudGameTicks& ticks, int hitTick, int* kickBefore = nullptr);

void HudFactsFromTicks(const HudGameTicks& ticks, int shotTick, const HudWeaponSpeed* weapon, HudShotFacts* facts);
// CS2 holds punch base ticks in half ticks up to 1.41.9.5, whole ticks from 1.41.9.6 (finding 52); a shot's recoil
// base sits on its tick.
int HudPunchBaseUnit(const HudGameTick* shot);
// TrueView moves the recoil base off its tick (finding 42).
constexpr int kHudPunchBaseSlackTicks = 2;
bool HudPunchStatesAt(const HudGameTick* before, const HudGameTick* after, double attack, int baseUnit,
                      HudShotFacts* facts);
