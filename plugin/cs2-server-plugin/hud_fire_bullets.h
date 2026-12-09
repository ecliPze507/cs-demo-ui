#pragma once

#include <climits>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "hud_game_shot.h"

// CS2's FireBullets temp entity (CMsgTEFireBullets, cs_gameevents.proto): one per trigger pull, none for knives,
// grenades or the Zeus. Read from the wire format: the plugin has no classes generated from cs_gameevents.proto, and
// the bytes don't depend on the engine's object layout.

struct HudFireBullets {
    uint32_t player = 0xFFFFFF;
    int32_t tick = 0;  // 0 on some older HLTV demos
    uint32_t itemDef = 0;
    uint32_t mode = 0;
    HudFireRecord values;
    float aimPunch[3] = {};
    int32_t attackTick = 0;
    float attackFrac = 0.f;
};

int HudFireBulletsEntityIndex(uint32_t player);

bool HudDecodeFireBullets(const uint8_t* data, size_t size, HudFireBullets* out);

constexpr int kHudFireBulletsKept = 512;
// Record-only shots: a dying shooter's last (CS2 drops the gun in the same update) and a Glock burst's later bullets
// (m_fLastShotTime moves on the first only). A record comes just before the update with its shot's tick.
constexpr int kHudRecordOnlyDelayTicks = 8;
// A record's tick is its shot's or the one before. A Glock burst's next bullet is 3 ticks on, out of reach.
constexpr int kHudRecordClaimBefore = 2;
constexpr int kHudRecordClaimAfter = 1;
constexpr int kHudDetectedShotsKept = 256;

class HudFireBulletsStore {
   public:
    void Add(const HudFireBullets& record);
    const HudFireBullets* Find(int entityIndex, uint16_t itemDef, int tick, int slack) const;
    void Clear();
    int Count() const { return count_; }

    void NoteDetected(int entityIndex, int firstTick, int lastTick);
    void SetWatchedFrom(int tick) { watchedFrom_ = tick; }
    int WatchedFrom() const { return watchedFrom_; }
    void TakeRecordOnlyShots(int newestTick, std::vector<HudFireBullets>* out);

   private:
    bool IsClaimed(const HudFireBullets& record) const;

    HudFireBullets records_[kHudFireBulletsKept];
    bool isTaken_[kHudFireBulletsKept] = {};
    int next_ = 0;
    int count_ = 0;
    struct Detected {
        int entityIndex;
        int first;
        int last;
    };
    Detected detected_[kHudDetectedShotsKept] = {};
    int detectedNext_ = 0;
    int detectedCount_ = 0;
    int watchedFrom_ = INT_MAX;
};

// A shot shows on its record's tick + 1. CS2 clears a dead pawn's flags on its death tick: a dying shooter's come
// from the tick before.
int HudRecordOnlyFacts(const HudGameTicks& ticks, const HudFireBullets& record, const HudWeaponSpeed* weapon,
                       bool isShooterDying, HudShotFacts* facts, float* speed);

// The ticks the network updates read, the newest of each update; a stalled frame skips the ones between.
class HudReadTicks {
   public:
    void Note(int tick);
    bool Has(int tick) const;
    void Clear();

   private:
    int ticks_[kHudGameTicks] = {};
    bool isSet_[kHudGameTicks] = {};
};

// A shooter dead now died on the shot's tick only if that tick was read: after a stall that skipped it, the death may
// have come later, and the tick before isn't the shot's (finding 67).
bool HudIsShotOnDeathTick(const HudReadTicks& read, int shotTick, bool isShooterAlive);

// The record's tick is the shot time's whole tick.
int HudFireBulletsTickOf(float lastShotTime, float tickInterval);
