#pragma once

#include <cstddef>
#include <cstdint>

#include "hud_recovery.h"
#include "hud_ticks.h"

// Shot feedback: was each shot of the spectated player fired at accurate speed, on the ground? Pure, so the unit tests
// use it.
//
// A shot is the active weapon's magazine (m_iClip1) going down. It's read when a network update ends, like the active
// weapon (HudCaptureSpectated), because TrueView's re-simulation at frame start can fire a shot a few ticks early and
// then take it back, which would count it twice.
//
// A shot fired on the tick a reload ends would take the magazine from empty to one short of full in one update: up,
// like a plain reload. The weapon's m_fLastShotTime changes with every shot, so a magazine going up while it changed
// counts as one shot. A guard: not seen in a demo yet (the miss that suggested it was a click on an empty magazine,
// docs/validation.md finding 15). A click on an empty magazine moves m_fLastShotTime too, but not the magazine, so it
// isn't a shot here either.

// The magazine dropping by more than this in one update isn't shots (no weapon fires that fast); it's a state jump.
// Over a longer update, one shot per kHudMinShotTicks more: the fastest guns fire every 4.5 ticks (MP9, P90).
constexpr int kHudMaxShotsPerUpdate = 5;
constexpr int kHudMinShotTicks = 4;
// TrueView's re-simulation goes back at most this far, and a queued shot this far ahead is from before a seek.
constexpr int kHudMaxShotUpdateTicks = 8;
// A magazine read this far apart is followed on, as the first-shot tally counts a stretch watched across frames up to
// this far apart (kHudMaxTickJump); further, or back, is a seek. At 4x an update spans up to 26 ticks (10 to 21 times
// in 100 s), and with 8 here the two shots of a burst in one went missing (Cache at 4x, 4 Nov 2026).
constexpr int kHudMaxShotGapTicks = 32;

// TrueView re-simulates the spectated player from their user commands, weapon included. On a demo whose commands
// arrive ahead of the state (FURIA vs NaVi, 4 Nov 2026), the predicted shot shows a tick before the demo sends it,
// then the next update puts back the state from before the shot, then the demo's own shot arrives: the magazine
// went down, up and down again, 3 shots for 1. So each weapon's newest last shot time counted is kept: a reading
// older than that is a rolled-back state and is skipped, and a magazine drop without a newer last shot time isn't a
// new shot.
constexpr int kHudCountedWeapons = 4;

// Turns the magazine count, seen at each network update, into shots.
class HudShotDetector {
   public:
    // pawnIndex and weapon identify whose magazine this is (weapon: the active weapon's entity handle). Returns the
    // shots fired since the previous update; 0 after a switch of player or weapon, a reload, or a jump in ticks.
    // hasLastShotTime false: the field isn't readable, the magazine alone counts.
    int Update(int demoTick, int pawnIndex, uint32_t weapon, int clip, bool hasLastShotTime = false,
               float lastShotTime = 0.f);
    // Starts the magazine over; the last shot times counted stay until another pawn or a jump in ticks.
    void Reset();
    // The weapon whose magazine it follows for this pawn, so a caller can read it once more when the player switches
    // (a shot on the tick of the switch went down in that magazine, hud_state.cpp).
    bool IsFollowing(int pawnIndex) const { return hasBaseline_ && pawnIndex == pawnIndex_; }
    uint32_t Weapon() const { return weapon_; }
    // The weapon's newest last shot time counted before the last Update, -1 none: the shot before that update's
    // (HudShotUpdate).
    float PreviousShotTime() const { return previousShotTime_; }

   private:
    bool hasBaseline_ = false;
    int tick_ = 0;
    int pawnIndex_ = 0;
    uint32_t weapon_ = 0;
    int clip_ = 0;
    bool hasLastShotTime_ = false;
    float lastShotTime_ = 0.f;
    float previousShotTime_ = -1.f;

    struct Counted {
        uint32_t weapon;
        float lastShotTime;
    };
    // The newest last shot time counted for the last weapons this pawn held, newest weapon last.
    Counted counted_[kHudCountedWeapons] = {};
    int countedCount_ = 0;
    int countedPawnIndex_ = 0;
    int countedTick_ = -1;
    Counted* FindCounted(uint32_t weapon);
    void NoteCounted(uint32_t weapon, float lastShotTime);
};

// HudShotVerdict is in hud_game_shot.h, with the rules that judge a shot by the game's own record of it.

// The speed rule: isOnGround 1 on the ground, 0 in the air, -1 unknown.
HudShotVerdict HudShotVerdictFor(float speed, float threshold, int isOnGround);
// "accurate", "moving", "in_air", "unknown", "borderline", "recovering", for the logs.
const char* HudShotVerdictName(HudShotVerdict verdict);
// For the logs: "fb" when the game's record decided the verdict (Rule V), else "speed".
inline const char* HudVerdictSourceName(bool isFromRecord) { return isFromRecord ? "fb" : "speed"; }

// A burst is shots fired before the gun recovered from the one before (hud_recovery.h); the panel describes its first
// shot.
// A moving shot's timing waits this long for the player to become accurate (0.5 s at 64 ticks), then says
// "no stop within 0.5 s".
constexpr int kHudLateStopTicks = 32;
// Shots kept for the graph's markers: more than fit in its longest window (10 s, hud_panel_layout.h) with the
// fastest-firing weapon (about 17 shots a second).
constexpr int kHudShotMarkers = 192;
// Bursts whose first-shot verdict the panel's streak strip shows, newest last (hud_tally.h).
constexpr int kHudBurstHistory = 12;
// Bursts the shot tracker keeps before the latest, for the graph's hover: a burst takes at least the gun's shortest
// recovery or its cycle, whichever is longer. The Negev's crouched final recovery, 0.08 s (6 ticks), is the shortest,
// so the longest graph (10 s at 64 ticks) holds at most 107.
constexpr int kHudKeptBursts = 128;

struct HudShotMarker {
    int tick;
    float speed;
    HudShotVerdict verdict;
    int hitsEnemy = -1;  // it hurt an enemy: 1, 0, -1 unknown (HudShotGame::hitsEnemy)
};

// A shot, or a tick's shots, as judged: the verdict (RECOVERING included), whether the game's record decided it (Rule
// V, hud_game_shot.h: no AT LIMIT then), and Rules F and P's answers.
struct HudJudgedShot {
    int tick = -1;
    HudShotVerdict verdict = HudShotVerdict::Accurate;
    bool isFromRecord = false;
    // Recovering (Rule F): what put the fresh penalty on it, and how many ticks before the shot. "landed 47 ms before".
    HudFreshCause freshCause = HudFreshCause::None;
    int freshTicks = -1;
    // Rule P: the hit punch moved the bullet this far (degrees), out of the spread cone when isPunched.
    bool hasPunch = false;
    bool isPunched = false;
    float punchDegrees = 0.f;
    float coneDegrees = 0.f;
    // A punched shot's times after the hit, in punch-model ticks (HudShotGame): the shot, clean, gone.
    bool hasPunchTimes = false;
    float punchShotTicks = 0.f;
    float punchCleanTicks = 0.f;
    float punchGoneTicks = 0.f;
    int hitsEnemy = -1;  // it hurt an enemy: 1, 0, -1 unknown (HudShotGame::hitsEnemy)
};

// Rules V, F and P for the shots of one tick by one gun (hud_game_shot.h): Rule V's verdict (HudRecordVerdict), the
// clock takes the shots (HudRecoveryClock::Shot), and a burst's first shot accurate with a fresh penalty is RECOVERING.
// start: whether they start a burst.
HudJudgedShot HudJudgeBurstShot(HudRecoveryClock& clock, int tick, HudShotVerdict bySpeed, const HudWeaponSpeed* weapon,
                                int weaponMode, int shots, float tickInterval, const HudShotGame* game,
                                HudBurstStart* start);

// The first shot of the latest burst, for the panel's shot row.
struct HudShotSummary : HudJudgedShot {
    bool hasShot = false;
    float speed = 0.f;
    float threshold = 0.f;
    int burstShots = 0;
    // Accurate shot: ticks since the player became accurate (on the ground, under the threshold); -1 when that was
    // before tracking started.
    int ticksAccurateBefore = -1;
    // Accurate shot: the player became accurate on a tick they were hit (hud_hits.h), so the stop was the hit's, not
    // theirs: the speed went under the limit the moment the hit cut it. "tagged 219 ms before".
    bool isStopFromHit = false;
    // Moving or airborne shot: ticks until the player became accurate; kHudTimingPending until then, kHudKeptMoving
    // after kHudLateStopTicks. A borderline shot has none (kHudTimingUnknown).
    int ticksUntilAccurate = -1;
    // False when the game never read the shot's own tick (fast playback, measurement spec G15): the verdict comes from
    // the readings around it (HudShotVerdictBetween), the speed is the reading after it.
    bool isTickRead = true;
    // Unknown because its limit was (HudShotLimit::isUnknown), not its ground state: the row says "scope unknown" even
    // after a switch to a gun whose scope doesn't matter (in game, 5 Nov 2026: an AWP shot then a knife read "ground
    // state unknown").
    bool isLimitUnknown = false;
};

// A stop the hit made, not the player (hud_hits.h): the panel says "tagged".
inline bool HudIsTaggedStop(const HudShotSummary& shot) {
    return shot.isStopFromHit && shot.verdict == HudShotVerdict::Accurate;
}
// Whether a shot's timing is before it (accurate: the stop; recovering: the fresh penalty's cause) or after it (the
// stop that came too late).
inline bool HudIsTimingBefore(HudShotVerdict verdict) {
    return verdict == HudShotVerdict::Accurate || verdict == HudShotVerdict::Recovering;
}
// The ticks a shot's timing counts.
inline int HudTimingTicks(const HudShotSummary& shot) {
    return shot.verdict == HudShotVerdict::Accurate     ? shot.ticksAccurateBefore
           : shot.verdict == HudShotVerdict::Recovering ? shot.freshTicks
                                                        : shot.ticksUntilAccurate;
}
// How much later than the shot the aim punch stopped costing it, in ms (hasPunchTimes).
inline double HudPunchCleanInMs(const HudJudgedShot& shot) {
    return (shot.punchCleanTicks - shot.punchShotTicks) * kHudPunchTickMs;
}

// The limit a shot is judged by: the weapon's on the tick before the shot, as it was fired. A sniper rifle drops its
// scope on the tick it fires (judged unscoped, a scoped AWP shot at 50 u/s read accurate), and a player can switch
// to a grenade on that tick (the shot was dropped as "not a gun", 4 Nov 2026).
struct HudShotLimit {
    bool hasThreshold = false;
    float threshold = 0.f;
    // A scoped gun whose scope can't be read (hud_fields.h): no known limit, the shot is judged unknown.
    bool isUnknown = false;
};

// Fast playback and low frame rates (measurement spec G15): one network update can bring several ticks at once (at 4x,
// 3 to 8), and the HUD only sees the newest. The shot's own tick comes from the weapon's m_fLastShotTime, which holds
// the moment within the tick (sub-tick). The tick is the first whose state shows the shot, in the numbering of the
// simulation time: the time rounded up, as a shot within a tick shows from that tick on (its whole part judged 60 of 99
// shots at 4x on the tick before, 4 Nov 2026); a time exactly on a tick is that tick or the next (tickWithout). Rounded
// up, every one of 28,784 shots in 9 demos was on its tick, but for those on a tick.
// tickWithout: the tick of the newest reading whose state didn't show the shot yet, -1 unknown; it settles a time on
// a tick.
int HudShotTickFromTime(float lastShotTime, float tickInterval, int tickWithout = -1);

// Ticks in a uint64_t, bit i for one tick: an update's fire bits, and the movement keys between two readings.
constexpr int kHudTickBits = 64;

// Several shots in one network update (fast playback): the weapon keeps only the newest one's time, and the earlier
// ones went on its tick (2 in 1,100 shots at 4x, a tick or more early or late, 4 Nov 2026). Each earlier one is placed
// from the weapon's fire interval (cycle: its next attack time minus its last shot time, exact for every gun on MM_1,
// 2,885 shots): no shot comes sooner than a cycle after the one before, so shot i is at most (later shots) cycles
// before the newest, and at least (i + 1) cycles after the shot counted before the update. In a spray the two meet:
// exact. Fire held from the earliest tick on, through the newest shot's, is a spray too: an automatic gun fires the
// moment it can, so the shots are a cycle apart (a semi-automatic one can't fire twice with the key held). Else a
// press of the fire key on just one of the ticks it can be on is the shot.
struct HudShotUpdate {
    int shots = 0;
    float newestTime = 0.f;     // the weapon's last shot time
    float cycle = -1.f;         // <= 0: unknown, e.g. burst fire, whose next attack waits for the burst's end
    float previousTime = -1.f;  // the last shot time counted before this update, < 0 unknown
    int tickWithout = -1;       // the newest reading without this update's shots, -1 unknown (HudShotTickFromTime)
    // Fire held on tick fireFrom + i (simulation time's numbering): bit i of fireHeld, known where fireKnown has it.
    int fireFrom = 0;
    uint64_t fireHeld = 0;
    uint64_t fireKnown = 0;
};

// The weapon's cycle from its next attack (m_nNextPrimaryAttackTick and its ratio, the moment within the tick) and
// last shot time; -1 outside kHudMinShotCycle..kHudMaxShotCycle (a switch or reload moved the next attack, or a field
// misread).
constexpr float kHudMinShotCycle = 0.04f;  // the fastest gun: 0.07 s (MP9, P90)
constexpr float kHudMaxShotCycle = 2.f;    // the slowest: 1.455 s (AWP)
constexpr double kHudShotCycleGrid = 0.0005;
float HudShotCycle(float lastShotTime, int nextAttackTick, float nextAttackRatio, float tickInterval);

// The ticks one shot of an update can be on: first to last, and the tick to file it on (the likeliest).
struct HudShotSpan {
    int tick;
    int first;
    int last;
};

// Shot index of the update's (0 the oldest, shots - 1 the newest, on the last shot time's own tick).
HudShotSpan HudShotSpanOf(const HudShotUpdate& update, int index, float tickInterval);

// One player's state as a network update left it: the tick of its simulation time, its speed, ground state and limit.
struct HudStateSample {
    bool isValid = false;
    int tick = 0;
    float speed = 0.f;
    int isOnGround = -1;
    HudShotLimit limit;
    int isCrouched = -1;  // the pawn's FL_DUCKING, for the burst rule (hud_recovery.h)
};

// One player's last few readings, newest last. A shot's magazine can show an update after the reading of its own tick
// (at 4x, 119 of 476 shots), so the readings around it may be older than the latest two.
constexpr int kHudStateHistory = 4;

class HudStateHistory {
   public:
    // A reading on the newest tick again replaces it; one a few ticks back (TrueView) is skipped, one further back (a
    // seek) starts over; invalid ones are skipped.
    void Push(const HudStateSample& sample);
    void Clear() { count_ = 0; }
    const HudStateSample* Newest() const { return count_ > 0 ? &samples_[count_ - 1] : nullptr; }
    // The readings around a shot on shotTick: the newest before it and the oldest at or after it. False when the ones
    // kept don't hold it.
    bool Around(int shotTick, HudStateSample* before, HudStateSample* after) const;
    // The newest reading is one tick after the one before: the game reads tick by tick, as at 1x and 64 fps and up.
    // Then the frame's own tick and reading judge the shot, as before G15: they matched the reference on every shot,
    // while the last shot time's tick is one before them there (and exact only when updates skip ticks).
    bool IsTickByTick() const;

   private:
    HudStateSample samples_[kHudStateHistory] = {};
    int count_ = 0;
};

// The most the speed can rise in one tick on the ground: the game's acceleration, 5.5 x 250 u/s / 64 = 21.5 u/s.
// MM_1: 3 of 276,507 ticks rose faster (a landing or a push). It only rises while a movement key is held.
constexpr float kHudMaxSpeedRisePerTick = 22.f;

// The verdict of a shot on shotTick, from the readings before it and at or after it, when the HUD never saw that tick.
// movementTicks: bit i set when a movement key was held, or may have been, on tick before.tick + 1 + i. Accurate only
// when the speed before can't have risen past the limit by the shot; moving only when the speed after can't have
// risen from under it since; the limit is the one of either reading (the shot's was one of them). "Past" and "under"
// leave out the borderline band (HudSpeedAccuracyFor). Anything else, or a jump or landing in between, is Unknown.
// On MM_1's 2,756 shots, with readings 2 to 9 ticks apart: never wrong, unknown for 10% at 2 ticks, 43% at 7.
HudShotVerdict HudShotVerdictBetween(const HudStateSample& before, const HudStateSample& after, int shotTick,
                                     uint64_t movementTicks);

constexpr int kHudTimingPending = -1;
constexpr int kHudKeptMoving = -2;
// The ground state was unknown at the shot, or before the player became accurate: no timing to give.
constexpr int kHudTimingUnknown = -3;

// What a tick's shots are put in bursts by (hud_recovery.h): the gun that fired, its mode, and the player's stance on
// the tick.
struct HudRecoveryInput {
    uint16_t itemDef = 0;    // the gun's item definition index; 0, or one not in the table: the fallback rule
    int8_t weaponMode = 0;   // m_weaponMode, for the gun's cycle
    int8_t isCrouched = -1;  // the pawn's FL_DUCKING: 1, 0, -1 unknown (counted as standing)
    // The weapon held on the tick itself and its mode index, for Rule F's events (HudTickState): -1 not known.
    uint16_t heldItemDef = 0;
    int8_t heldModeIndex = -1;
};

// A tick's shots fired the gun of the tick before, which a switch on the tick itself doesn't change: that one's gun
// (this tick's when it has none), with this tick's stance and held weapon.
inline HudRecoveryInput HudShotRecovery(const HudRecoveryInput* before, const HudRecoveryInput& tick) {
    HudRecoveryInput recovery = before != nullptr && before->itemDef != 0 ? *before : tick;
    recovery.isCrouched = tick.isCrouched;
    recovery.heldItemDef = tick.heldItemDef;
    recovery.heldModeIndex = tick.heldModeIndex;
    return recovery;
}

// One call to the shot tracker (HudShotTracker::Apply): kept, it can be made again (the graph after a seek,
// hud_history_store.h).
enum class HudTrackerCallKind : uint8_t { Gap, Update, AddShot };

struct HudTrackerCall {
    HudTrackerCallKind kind = HudTrackerCallKind::Update;
    int tick = 0;  // Update: the tick; AddShot: the shot's own tick
    float speed = 0.f;
    float threshold = 0.f;
    bool hasThreshold = false;  // Update
    int8_t isOnGround = -1;     // Update
    int shots = 0;
    HudShotLimit shotLimit;                             // Update
    bool isHit = false;                                 // Update: the player was hit on this tick (hud_hits.h)
    HudShotVerdict verdict = HudShotVerdict::Accurate;  // AddShot
    bool isTickRead = true;                             // AddShot
    HudRecoveryInput recovery;                          // the burst rule's gun (both) and stance (Update)
    // The shots' answer from the game's own record (hud_game_shot.h), both; none for shots without one.
    bool hasGame = false;
    HudShotGame game;
};

// Follows the spectated player tick by tick: the markers for the graph and the summary for the shot row.
class HudShotTracker {
   public:
    // Once per demo tick shown, in order. shots: shots seen since the previous call (HudShotDetector). hasThreshold
    // false (knife, grenade, Zeus, unknown weapon) ignores the shots: there's no accurate speed to compare with. A
    // repeated tick adds its shots to that tick. isOnGround: 1, 0 or -1 unknown; an unknown tick is never accurate,
    // and the next accurate stretch's start counts as unknown.
    void Update(int tick, float speed, float threshold, bool hasThreshold, int isOnGround, int shots);
    // The same, with the shots judged by shotLimit instead of this tick's threshold. isHit: the player was hit on this
    // tick (HudHitDetector); an accurate stretch that starts on it is the hit's (HudShotSummary::isStopFromHit).
    // recovery: the gun and stance for the burst rule; without it (itemDef 0) shots 250 ms apart are a new burst.
    // game: the shots' Rule V and P answer (hud_game_shot.h); its verdict, when the record decided it, replaces the
    // speed rule's, and a burst's first shot gets Rule F (RECOVERING).
    void Update(int tick, float speed, float threshold, bool hasThreshold, int isOnGround, int shots,
                HudShotLimit shotLimit, bool isHit = false, HudRecoveryInput recovery = {},
                const HudShotGame* game = nullptr);
    // A shot whose tick and verdict were worked out from the readings around it (HudShotVerdictBetween). isTickRead
    // false: the game never read its tick, so its timing isn't known; speed is the reading after it. itemDef and
    // weaponMode: the gun that fired (HudRecoveryInput).
    void AddShot(int tick, float speed, float threshold, HudShotVerdict verdict, int shots, bool isTickRead,
                 uint16_t itemDef = 0, int weaponMode = 0, const HudShotGame* game = nullptr);
    // The tick length the burst rule counts recovery in (the demo's); 1/64 s until set.
    void SetTickInterval(float tickInterval) { tickInterval_ = tickInterval; }
    // The game skipped ticks since the last Update: an accurate stretch's start, and a stop after a shot, are no
    // longer known to the tick.
    void MarkGap();
    // A seek or a new player: forgets everything.
    void Clear();
    void Apply(const HudTrackerCall& call);

    const HudShotSummary& Summary() const { return summary_; }
    // Whether the last shots added started a burst, as the burst rule had it (Unknown: the first since Clear).
    HudBurstStart LastShotStart() const { return lastShotStart_; }
    const HudJudgedShot& LastAdded() const { return lastAdded_; }
    int MarkerCount() const { return markerCount_; }
    // 0 is the oldest kept marker.
    const HudShotMarker& Marker(int i) const;
    // The burst a shot on this tick belongs to: the latest one, or one of the kHudKeptBursts before it, as it stood
    // when the next began. NULL when it's older than those, or before any.
    const HudShotSummary* BurstAt(int tick) const;

   private:
    HudShotMarker markers_[kHudShotMarkers] = {};
    int markerStart_ = 0;
    int markerCount_ = 0;
    HudShotSummary summary_;
    // The bursts before the latest, oldest first: hovering an older shot on the graph shows its burst (UX pass).
    HudShotSummary bursts_[kHudKeptBursts] = {};
    int burstStart_ = 0;
    int burstCount_ = 0;
    int lastShotTick_ = -1;
    int lastTick_ = -1;
    float tickInterval_ = kHudDefaultTickInterval;
    HudRecoveryClock recovery_;  // the burst rule
    HudBurstStart lastShotStart_ = HudBurstStart::Unknown;
    HudJudgedShot lastAdded_;
    // The first tick of the current accurate stretch; -1 while not accurate. isAccurateSinceKnown is false when the
    // stretch began before tracking did.
    int accurateSinceTick_ = -1;
    bool isAccurateSinceKnown_ = false;
    bool isAccurateSinceHit_ = false;  // the stretch began on a tick the player was hit
    bool wasGroundUnknown_ = false;    // the previous tick's ground state wasn't known, or ticks were skipped
    void AddShots(int tick, float speed, float threshold, HudShotVerdict verdict, int shots, bool isTickRead,
                  bool isLimitUnknown, uint16_t itemDef, int weaponMode, const HudShotGame* game);
};

// The burst a jump to the shot on this tick landed on (◁ ▷ or a marker click, hud_shot_index.h), for the shot row while
// paused there: the player may have fired again in the 0.5 s up to the pause (a rifle's next tap), which makes another
// burst the latest (in game, 5 Nov 2026). Within kHudLandedSlackTicks of it, as the jump's tick can be a tick late
// above 1x (HudShownLead); NULL when the tracker has no burst there (a shot it never saw), so the row stays on the
// latest.
constexpr int kHudLandedSlackTicks = 2;
const HudShotSummary* HudLandedBurst(const HudShotTracker& tracker, int landedShotTick);

// The shot row's timing text, e.g. "stopped 47 ms before", "tagged 47 ms before" (the stop was a hit's), "31 ms too
// early", "no stop within 0.5 s"; recovering, what put the fresh penalty on it: "landed 47 ms before", "drew 31 ms
// before", "scoped just before". Empty while it isn't known yet, or when it can't be (accurate since before tracking
// started).
void HudFormatShotTiming(const HudShotSummary& summary, float tickInterval, char* out, size_t size);
