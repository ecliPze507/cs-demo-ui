#pragma once

#include <cstddef>
#include <cstdint>

#include "hud_recovery.h"
#include "hud_ticks.h"

constexpr int kHudMaxShotsPerUpdate = 5;
constexpr int kHudMinShotTicks = 4;
// TrueView runs a player up to this far ahead (finding 8).
constexpr int kHudMaxShotUpdateTicks = 8;
constexpr int kHudMaxShotGapTicks = kHudMaxTickJump;

constexpr int kHudCountedWeapons = 4;

class HudShotDetector {
   public:
    int Update(int demoTick, int pawnIndex, uint32_t weapon, int clip, bool hasLastShotTime = false,
               float lastShotTime = 0.f);
    void Reset();
    bool IsFollowing(int pawnIndex) const { return hasBaseline_ && pawnIndex == pawnIndex_; }
    uint32_t Weapon() const { return weapon_; }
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
    Counted counted_[kHudCountedWeapons] = {};
    int countedCount_ = 0;
    int countedPawnIndex_ = 0;
    int countedTick_ = -1;
    Counted* FindCounted(uint32_t weapon);
    void NoteCounted(uint32_t weapon, float lastShotTime);
};

HudShotVerdict HudShotVerdictFor(float speed, float threshold, int isOnGround);
const char* HudShotVerdictName(HudShotVerdict verdict);
inline const char* HudVerdictSourceName(bool isFromRecord) { return isFromRecord ? "fb" : "speed"; }

// 0.5 s at 64 ticks (HudScaledTicks).
constexpr int kHudLateStopTicks = 32;
constexpr int kHudShotMarkers = 192;
constexpr int kHudStreakBursts = 12;
constexpr int kHudKeptBursts = 128;

struct HudShotMarker {
    int tick;
    float speed;
    HudShotVerdict verdict;
    int hitsEnemy = -1;
};

struct HudJudgedShot {
    int tick = -1;
    HudShotVerdict verdict = HudShotVerdict::Accurate;
    bool isFromRecord = false;
    HudFreshCause freshCause = HudFreshCause::None;
    int freshTicks = -1;
    bool hasPunch = false;
    bool isPunched = false;
    float punchDegrees = 0.f;
    float coneDegrees = 0.f;
    bool hasPunchTimes = false;
    float punchShotTicks = 0.f;
    float punchCleanTicks = 0.f;
    float punchGoneTicks = 0.f;
    int hitsEnemy = -1;
};

HudJudgedShot HudJudgeBurstShot(HudRecoveryClock& clock, int tick, HudShotVerdict bySpeed, const HudWeaponSpeed* weapon,
                                int weaponMode, int shots, float tickInterval, const HudShotGame* game,
                                HudBurstStart* start);

struct HudShotSummary : HudJudgedShot {
    bool hasShot = false;
    float speed = 0.f;
    float threshold = 0.f;
    int burstShots = 0;
    int ticksAccurateBefore = -1;
    bool isStopFromHit = false;
    int ticksUntilAccurate = -1;
    bool isTickRead = true;
    bool isLimitUnknown = false;
};

inline bool HudIsTaggedStop(const HudShotSummary& shot) {
    return shot.isStopFromHit && shot.verdict == HudShotVerdict::Accurate;
}
inline bool HudIsTimingBefore(HudShotVerdict verdict) {
    return verdict == HudShotVerdict::Accurate || verdict == HudShotVerdict::Recovering;
}
inline int HudTimingTicks(const HudShotSummary& shot) {
    return shot.verdict == HudShotVerdict::Accurate     ? shot.ticksAccurateBefore
           : shot.verdict == HudShotVerdict::Recovering ? shot.freshTicks
                                                        : shot.ticksUntilAccurate;
}
inline double HudPunchCleanInMs(const HudJudgedShot& shot) {
    return (shot.punchCleanTicks - shot.punchShotTicks) * kHudPunchTickMs;
}

// The tick before the shot's: CS2 unscopes a sniper rifle on the tick it fires, and a switch can land on it
// (finding 17).
struct HudShotLimit {
    bool hasThreshold = false;
    float threshold = 0.f;
    bool isUnknown = false;
};

int HudShotTickFromTime(float lastShotTime, float tickInterval, int tickWithout = -1);

constexpr int kHudTickBits = 64;

struct HudShotUpdate {
    int shots = 0;
    float newestTime = 0.f;
    float cycle = -1.f;
    float previousTime = -1.f;
    int tickWithout = -1;
    int fireFrom = 0;
    uint64_t fireHeld = 0;
    uint64_t fireKnown = 0;
};

constexpr float kHudMinShotCycle = 0.04f;
constexpr float kHudMaxShotCycle = 2.f;
constexpr double kHudShotCycleGrid = 0.0005;
float HudShotCycle(float lastShotTime, int nextAttackTick, float nextAttackRatio, float tickInterval);

struct HudShotSpan {
    int likeliest;
    int first;
    int last;
};

HudShotSpan HudShotSpanOf(const HudShotUpdate& update, int index, float tickInterval);

struct HudStateSample {
    bool isValid = false;
    int tick = 0;
    float speed = 0.f;
    int isOnGround = -1;
    HudShotLimit limit;
    int isCrouched = -1;
};

constexpr int kHudStateHistory = 4;

class HudStateHistory {
   public:
    void Push(const HudStateSample& sample);
    void Clear() { count_ = 0; }
    const HudStateSample* Newest() const { return count_ > 0 ? &samples_[count_ - 1] : nullptr; }
    bool Around(int shotTick, HudStateSample* before, HudStateSample* after) const;
    bool IsTickByTick() const;

   private:
    HudStateSample samples_[kHudStateHistory] = {};
    int count_ = 0;
};

// CS2's ground acceleration, 5.5 x 250 u/s / 64 = 21.5 u/s, only while a movement key is held.
constexpr float kHudMaxSpeedRisePerTick = 22.f;

HudShotVerdict HudShotVerdictBetween(const HudStateSample& before, const HudStateSample& after, int shotTick,
                                     uint64_t movementTicks);

constexpr int kHudTimingPending = -1;
constexpr int kHudKeptMoving = -2;
constexpr int kHudTimingUnknown = -3;

struct HudRecoveryInput {
    uint16_t itemDef = 0;
    int8_t weaponMode = 0;
    int8_t isCrouched = -1;
    uint16_t heldItemDef = 0;
    int8_t heldModeIndex = -1;
};

inline HudRecoveryInput HudShotRecovery(const HudRecoveryInput* before, const HudRecoveryInput& tick) {
    HudRecoveryInput recovery = before != nullptr && before->itemDef != 0 ? *before : tick;
    recovery.isCrouched = tick.isCrouched;
    recovery.heldItemDef = tick.heldItemDef;
    recovery.heldModeIndex = tick.heldModeIndex;
    return recovery;
}

enum class HudTrackerCallKind : uint8_t { Gap, Update, AddShot };

struct HudTrackerCall {
    HudTrackerCallKind kind = HudTrackerCallKind::Update;
    int tick = 0;
    float speed = 0.f;
    float threshold = 0.f;
    bool hasThreshold = false;
    int8_t isOnGround = -1;
    int shots = 0;
    HudShotLimit shotLimit;
    bool isHit = false;
    HudShotVerdict verdict = HudShotVerdict::Accurate;
    bool isTickRead = true;
    HudRecoveryInput recovery;
    bool hasGame = false;
    HudShotGame game;
};

class HudShotTracker {
   public:
    void Update(int tick, float speed, float threshold, bool hasThreshold, int isOnGround, int shots);
    void Update(int tick, float speed, float threshold, bool hasThreshold, int isOnGround, int shots,
                HudShotLimit shotLimit, bool isHit = false, HudRecoveryInput recovery = {},
                const HudShotGame* game = nullptr);
    void AddShot(int tick, float speed, float threshold, HudShotVerdict verdict, int shots, bool isTickRead,
                 uint16_t itemDef = 0, int weaponMode = 0, const HudShotGame* game = nullptr);
    void SetTickInterval(float tickInterval) { tickInterval_ = tickInterval; }
    void SetSnapshotTicks(int ticks) { recovery_.SetSnapshotTicks(ticks); }
    void MarkGap();
    void Clear();
    void Apply(const HudTrackerCall& call);

    const HudShotSummary& Summary() const { return summary_; }
    HudBurstStart LastShotStart() const { return lastShotStart_; }
    const HudJudgedShot& LastAdded() const { return lastAdded_; }
    int MarkerCount() const { return markerCount_; }
    const HudShotMarker& Marker(int i) const;
    const HudShotSummary* BurstAt(int tick) const;

   private:
    HudShotMarker markers_[kHudShotMarkers] = {};
    int markerStart_ = 0;
    int markerCount_ = 0;
    HudShotSummary summary_;
    HudShotSummary bursts_[kHudKeptBursts] = {};
    int burstStart_ = 0;
    int burstCount_ = 0;
    int lastShotTick_ = -1;
    int lastTick_ = -1;
    float tickInterval_ = kHudDefaultTickInterval;
    HudRecoveryClock recovery_;
    HudBurstStart lastShotStart_ = HudBurstStart::Unknown;
    HudJudgedShot lastAdded_;
    int accurateSinceTick_ = -1;
    bool isAccurateSinceKnown_ = false;
    bool isAccurateSinceHit_ = false;
    bool isPreviousTickUnknown_ = false;
    void AddShots(int tick, float speed, float threshold, HudShotVerdict verdict, int shots, bool isTickRead,
                  bool isLimitUnknown, uint16_t itemDef, int weaponMode, const HudShotGame* game);
};

constexpr int kHudLandedSlackTicks = 2;
const HudShotSummary* HudLandedBurst(const HudShotTracker& tracker, int landedShotTick);

void HudFormatShotTiming(const HudShotSummary& summary, float tickInterval, char* out, size_t size);
