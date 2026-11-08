#pragma once

#include <cstdint>

#include "hud_weapon_types.h"

// Shots judged by the game's own record of each one: the server's FireBullets temp entity (CMsgTEFireBullets), which
// every CS2 demo carries per trigger pull (hud_fire_bullets.h). It holds the inaccuracy and spread the bullet was fired
// with; matchmaking demos add "Extra", the game's own movement and air terms. Three rules, the same as the shot
// report's (tools/shotreport/firebullets.go; the proof in docs/validation.md):
//   - Rule V, the verdict: on the ground, a shot is moving when the game's movement term is over kHudMoveTermMin:
//     Extra's, else the inaccuracy less the weapon's m_fAccuracyPenalty of the tick before (on matchmaking shots
//     without a term that is bit for bit the inaccuracy, 10,501 of 10,501). No AT LIMIT for a shot with a record. A
//     landing tick without Extra, and a shot without a record, keep the speed rule (hud_weapon.h).
//   - Rule F, fresh penalties: a burst's first shot accurate by Rule V is RECOVERING when its penalty is still over a
//     tenth of what the shot before added and a landing, a re-draw or a mode change (scope) came since then
//     (HudRecoveryClock::Shot in hud_recovery.h, which knows the ticks before). No clock on the event: a re-draw's
//     penalty outlasts one recovery time, and 182 landings 1 to 3 recovery times old were still over the line (spec
//     revision 2, 5 Nov 2026); the penalty's own test decides. With the gun's mode unreadable, see
//     HudRecoveryClock::Fresh (finding 51).
//   - Rule P, the punch mark: the hit punch (the aim punch of being shot) moved the bullet further than the gun's
//     spread cone. It doesn't change the verdict.
// Pure, for the unit tests.

enum class HudShotVerdict : uint8_t {
    Accurate,    // on the ground, under the weapon's accuracy threshold (HudSpeedAccuracyFor), or no movement term
    Moving,      // on the ground, over it, or a movement term
    InAir,       // airborne: inaccurate whatever the speed
    Unknown,     // the ground state couldn't be read: neither accurate nor not (measurement spec G5)
    Borderline,  // on the ground, too close to the threshold to tell (finding 33): neither accurate nor not
    Recovering,  // accurate by Rule V, but a burst's first shot with a fresh penalty still recovering (Rule F)
};

// The rules' constants, the shot report's too: tools/test_rules_in_sync.py compares them with
// tools/shotreport/firebullets.go (weapons.go for the Dual Berettas' index) and tools/compare_reference.py.
//
// Rule V: a movement term over this is one. Without Extra the term is worked out from the penalty; on matchmaking
// shots without a term its model error is at most 1.9e-9, and the smallest real term is 4.5e-5.
constexpr double kHudMoveTermMin = 0.000001;
// Rule F: fresh when the penalty left above the gun's standing floor, X, is over this share of what the shot before
// added (the burst rule's own tenth, hud_recovery.h)...
constexpr double kHudFreshPenaltyShare = 0.1;
// ... by more than this, for float rounding.
constexpr double kHudFreshPenaltySlack = 0.0000001;
// Events are looked for this far back at most (4 s: no penalty lasts that long), and only since the shot before of
// the same gun.
constexpr int kHudFreshEventWindowTicks = 256;
// Rule P: the aim punch is stepped every half tick, this many seconds...
constexpr double kHudPunchStepSeconds = 0.0078125;
// ... and each part (own recoil, hit punch) decays by this exponential rate a second...
constexpr double kHudPunchDecayExponential = 8.0;
// ... then by this many degrees a second along its direction (to 0 when less is left)...
constexpr double kHudPunchDecayLinear = 18.0;
// ... and the own recoil's velocity by this exponential rate a second (the hit punch has none).
constexpr double kHudPunchVelocityDecay = 4.5;
// A part whose length (pitch, yaw and roll) is under this many degrees reads 0.
constexpr double kHudPunchCutoffDegrees = 0.03125;
// Steps a tick (the demo files' punch base ticks count half ticks too), and after this many every punch the game
// deals is gone.
constexpr int kHudPunchStepsPerTick = 2;
constexpr int kHudPunchMaxSteps = 3000;
// The bullet moves by this many times the networked punch (FireBullets angles = eye + 2 x punch, 1,828 of 1,832).
constexpr double kHudPunchBulletScale = 2.0;
// A shot writes its own recoil's new base time this many ticks after its attack (14,945 of 14,945 shots).
constexpr double kHudPunchBaseLeadTicks = 0.5;
// Rule P's times (HudHitPunchTicksUntil) are found by halving the span a punch can last this many times: to under a
// millionth of a tick.
constexpr int kHudPunchSolveSteps = 40;

// The Dual Berettas (weapon_elite): their record's mode is the hand, so their mode index is always 0.
constexpr uint16_t kHudEliteItemDefinitionIndex = 2;
// The mode index the rules take: modeIndex, 0 or 1 (0 for the Dual Berettas).
int HudGameModeIndex(const HudWeaponSpeed* weapon, int modeIndex);
// Whether that index can be told from what was read (weaponMode, isScoped: -1 unread): a gun without a second mode
// (hasModes) is always in mode 0; else m_weaponMode, or the scope flag for a gun with a scoped speed. Unknown, Rule F
// can't see a mode change (finding 51).
bool HudIsGameModeKnown(const HudWeaponSpeed* weapon, int weaponMode, int isScoped);
// A mode change into mode k can leave the penalty over the gun's new floor: the gun has a second mode and k's standing
// floor is the lower one (a scope-in). Into the other mode, or between alike floors (a silencer), it can't (finding
// 51).
bool HudModeChangeLeavesPenalty(const HudWeaponSpeed& weapon, int k);

// A punch part n half-tick steps after its base time (n < 0: still its base angle), linear between steps, 0 when its
// length is under kHudPunchCutoffDegrees. angle and velocity: pitch, yaw, roll, in degrees (a second for velocity).
void HudPunchValue(const float angle[3], const float velocity[3], double steps, double out[3]);
// How far a hit punch (base angle, no velocity) moved a bullet fired ticksSinceBase ticks after its base time, in
// degrees: twice the punch, pitch and yaw only (roll turns the view, not the bullet).
double HudHitPunchOffset(const float angle[3], double ticksSinceBase);
// How many ticks after its base time a hit punch's offset (HudHitPunchOffset) is down to degrees or less: 0 when it
// already is. The offset only shrinks (the punch keeps its direction as it decays), so the first such time is found by
// halving. degrees 0: when the punch reads 0.
double HudHitPunchTicksUntil(const float angle[3], double degrees);
// Ticks of the punch model in milliseconds: it steps twice a 64-tick tick whatever the demo's tick rate.
constexpr double kHudPunchTickMs = kHudPunchStepSeconds * kHudPunchStepsPerTick * 1000.0;
// How long a hit punch moves the bullets: whole ms from its base time until it reads 0 (HudHitPunchTicksUntil, 0
// degrees). The graph writes it over the hit ("+26 ms", Jeff's change requests, 8 Nov 2026). 0 for no punch.
int HudHitPunchMs(const float angle[3]);
// The spread cone's half angle in degrees: inaccuracy and spread are tangents.
double HudConeDegrees(float inaccuracy, float spread);

// The parts of a shot's FireBullets record the rules use.
struct HudFireRecord {
    float inaccuracy = 0.f;
    float spread = 0.f;
    float recoilIndex = 0.f;
    bool hasExtra = false;
    float inaccuracyMove = 0.f;
    float inaccuracyAir = 0.f;
    int mode = -1;  // the weapon mode it was fired in, 0 or 1 (the hand for the Dual Berettas); -1 not known
};

// The pawn's hit punch on one tick (m_pAimPunchServices.m_unpredictableBaseAngle), and the shot's attack time less
// its base time (m_unpredictableBaseTick / 2), in ticks.
struct HudHitPunchState {
    float angle[3] = {};
    float ticksSinceBase = 0.f;
};

// Everything known about one shot apart from what came before it.
struct HudShotFacts {
    const HudWeaponSpeed* weapon = nullptr;  // the gun that fired, nullptr not in the table
    // k: its mode index (SelectHudWeaponModeIndex): the record's mode when it has one (spec revision 3), else the
    // tick before's.
    int modeIndex = 0;
    int isOnGround = -1;     // on the shot tick: 1, 0, -1 unknown
    int wasOnGround = -1;    // on the tick before
    int isCrouched = -1;     // FL_DUCKING on the shot tick; unknown counts as standing
    bool hasRecord = false;  // a FireBullets record was found for it
    HudFireRecord record;
    bool hasPenaltyBefore = false;  // P1: the gun's m_fAccuracyPenalty on the tick before
    float penaltyBefore = 0.f;
    // The gun's networked m_flRecoilIndex on the tick before: what the shot tick's own recovery is timed by when it
    // ran before the shot (the record's index is the decayed one on exactly those shots: 280 of 281 matchmaking shots
    // match Extra by it, 277 by the record's). Unknown: the record's.
    bool hasRecoilIndexBefore = false;
    float recoilIndexBefore = 0.f;
    // The hit punch: the tick before's, and the shot tick's when it differs (a hit in the shot's own tick).
    int punchStates = 0;
    HudHitPunchState punch[2];
};

// Rule V's and Rule P's answer for one shot, and what Rule F needs of it.
struct HudShotGame {
    bool hasRecord = false;  // a record was found
    // The record decided the verdict (verdict below: Accurate, Moving or InAir); else the speed rule does ("speed").
    bool isJudged = false;
    HudShotVerdict verdict = HudShotVerdict::Accurate;
    bool hasPenalty = false;  // P: the penalty the shot used (P1 without a record)
    float penalty = 0.f;
    // The gun is known: its standing floor in mode k (Rule F's X is measured from it whatever the stance: crouching
    // never makes a shot unrecovered, spec revision 3), and what a shot in that mode adds.
    bool hasBase = false;
    float base = 0.f;
    float fire = 0.f;
    int modeIndex = 0;  // k as the rules took it
    // With a record and the gun known: the accuracy threshold of the record's mode, the one the game fired in. The
    // speed rule takes it when the record can't decide (finding 49); else the tick before's.
    bool hasThreshold = false;
    float threshold = 0.f;
    bool hasPunch = false;  // Rule P could be worked out (a record and the punch fields)
    float punchDegrees = 0.f;
    float coneDegrees = 0.f;
    bool isPunched = false;  // the hit punch moved the bullet out of the cone
    // A punched shot's times, in ticks after the hit (the hit punch's base time): the shot; when the offset came
    // within the cone ("clean": a shot then, with the same inaccuracy, wasn't punched); when the punch read 0 ("gone").
    // The panel's strip and "clean in 60 ms" (clean less shot). Of the punch state Rule P took.
    bool hasPunchTimes = false;
    float punchShotTicks = 0.f;
    float punchCleanTicks = 0.f;
    float punchGoneTicks = 0.f;
    // The shot hurt an enemy (the history file's, HudFileShot::hitsEnemy), whatever its verdict: the graph marks it.
    // 1, 0, -1 unknown (no file lined up, or an older one).
    int hitsEnemy = -1;
};

HudShotGame HudJudgeShot(const HudShotFacts& facts, float tickInterval);

// Rule V: the record's verdict when it decided, else the speed rule's. game may be null (no record looked for).
inline HudShotVerdict HudRecordVerdict(const HudShotGame* game, HudShotVerdict bySpeed) {
    return game != nullptr && game->isJudged ? game->verdict : bySpeed;
}

// What a shot left above its gun's standing floor, the next shot's reference in Rule F (E_ref) when it's the same gun
// (spec revision 4): the penalty it used plus what a shot in its mode adds, less that mode's standing floor. Not its
// penalty after it: after every scoped AWP and SSG 08 shot the game sets that exactly to the unscoped floor (they
// unscope as they fire), and that read ~0 and flagged 223 shots falsely. False when not known.
bool HudShotAdded(const HudShotGame& game, double* added);

// What put a fresh penalty on a burst's first shot (Rule F).
enum class HudFreshCause : uint8_t {
    None,
    Landed,   // landed from a jump or fall: its penalty
    Drew,     // the gun was drawn: its deploy penalty
    Scoped,   // the gun's mode changed (scoped in or out)
    Unknown,  // fresh, but a mode change Rule F can't see may be the latest event (finding 51)
};
// For the logs: "", "landing", "drew", "scoped", "unknown" (the shot report's words).
const char* HudFreshCauseName(HudFreshCause cause);
// For the shot row: "landed", "drew", "scoped".
const char* HudFreshCauseVerb(HudFreshCause cause);

// Rule F's test on the penalty: X over kHudFreshPenaltyShare of the reference (what the shot before added) and the
// slack.
inline bool HudIsFreshExcess(double excess, double reference) {
    return excess > kHudFreshPenaltyShare * reference + kHudFreshPenaltySlack;
}

// One player's state on one tick, as the network update left it (simulation time's numbering): the shot facts' ticks.
struct HudGameTick {
    int tick = -2147483647 - 1;  // none
    int8_t isOnGround = -1;
    int8_t isCrouched = -1;
    uint16_t itemDef = 0;     // the active weapon's item definition index (the table's), 0 none or unknown
    int8_t modeIndex = -1;    // its mode index, -1 unknown
    bool hasPenalty = false;  // its m_fAccuracyPenalty
    float penalty = 0.f;
    bool hasRecoilIndex = false;  // and its m_flRecoilIndex
    float recoilIndex = 0.f;
    bool hasSpeed = false;  // the networked horizontal speed, for the speed rule
    float speed = 0.f;
    // The aim punch fields (m_pAimPunchServices): the hit punch's base angle and base tick, and the own recoil's base
    // tick and its interpolation amount, which a shot writes half a tick after its attack. The base ticks are in the
    // game's unit (HudPunchBaseUnit).
    bool hasPunch = false;
    float punchAngle[3] = {};
    int32_t punchBaseTick = 0;
    int32_t recoilBaseTick = 0;
    float recoilBaseInterp = 0.f;
};

// The last kHudGameTicks ticks of one player, by tick: a shot is judged a few ticks after it was read (when the frame
// shows its tick, or at fast playback a few readings later).
constexpr int kHudGameTicks = 64;

class HudGameTicks {
   public:
    // The same tick again replaces it.
    void Note(const HudGameTick& state);
    const HudGameTick* At(int tick) const;
    void Clear();

   private:
    HudGameTick ticks_[kHudGameTicks];
};

// Where a hit's punch starts, in ticks before its mark (the velocity modifier's drop, hud_hits.h), the usual first: 2
// ticks before on 743 of 751 hits, 1 before on 4, and no arm, leg or helmeted head hit has one (docs/history.md,
// version 9). The history file's kicks and the live ticks are looked up the same way.
inline constexpr int kHudHitPunchBefore[] = {2, 1};
// How many ticks before the first of those the tick read before it may be: a change seen over a longer gap could be
// another hit's.
constexpr int kHudHitPunchTicks = 4;

// The aim punch of a hit marked at hitTick, from the player's ticks: the hit punch's base tick changed (to a value
// other than 0) between two ticks read around one of kHudHitPunchBefore's ticks, in their order (the base's value is on
// the pawn's own clock, so only its change tells). Its ms (HudHitPunchMs); 0 when the ticks read cover both and show no
// change (an arm, a leg or a helmeted head: no punch); -1 when they don't.
int HudHitPunchMsAt(const HudGameTicks& ticks, int hitTick);

// The facts of a shot on shotTick (simulation numbering) by this gun from the ticks kept: k, ground, stance, the
// penalties and the punch. The record's part is the caller's.
void HudFactsFromTicks(const HudGameTicks& ticks, int shotTick, const HudWeaponSpeed* weapon, HudShotFacts* facts);
// The unit of the punch base ticks the game holds: half ticks up to CS2 1.41.9.5, as in the demo files, whole ticks
// in 1.41.9.6 (finding 52). A shot writes its own recoil's base on its tick, so that base against the shot's tick
// tells: kHudPunchStepsPerTick (half ticks), 1 (ticks), or 0 when it matches neither or there is no shot tick.
int HudPunchBaseUnit(const HudGameTick* shot);
// How far the shot's own recoil base may read from its tick, in ticks: with TrueView up to 1.5 (finding 42).
constexpr int kHudPunchBaseSlackTicks = 2;
// The hit punch states of a shot against a given attack time (ticks), e.g. Extra's attack_tick_count +
// attack_tick_frac, with the base ticks in baseUnit (HudPunchBaseUnit); either tick may be missing (nullptr). False
// without any state, or without a unit.
bool HudPunchStatesAt(const HudGameTick* before, const HudGameTick* after, double attack, int baseUnit,
                      HudShotFacts* facts);
