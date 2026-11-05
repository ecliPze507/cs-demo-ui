#pragma once

#include <climits>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "hud_game_shot.h"
#include "hud_history_file.h"

// The game's own record of each gun shot: the server's FireBullets temp entity, CMsgTEFireBullets (message id 452,
// GE_FireBulletsId in deps/s2sdk/game/shared/cs/cs_gameevents.proto). One per trigger pull, a shotgun's too; knives,
// grenades and the Zeus send none (48,850 records in 17 corpus demos). net_messages.cpp hands the message over as its
// protobuf bytes, serialized by the engine's own object, and this reads the fields the rules use (hud_game_shot.h)
// straight from the wire format: the plugin has no generated classes for cs_gameevents.proto, and like the others
// (CopyEngineMessage) the bytes don't depend on the engine's object layout. Pure, for the unit tests.

// The message as the rules and the join need it.
struct HudFireBullets {
    uint32_t player = 0xFFFFFF;  // the shooter's pawn handle (entity index in its low 14 bits)
    int32_t tick = 0;            // the server tick: the shot time's whole tick (0 on some older HLTV demos)
    uint32_t itemDef = 0;        // item_def_index
    uint32_t mode = 0;           // the weapon mode fired; the hand for the Dual Berettas (also values.mode)
    HudFireRecord values;        // inaccuracy, spread, recoil index, mode, Extra's terms
    // Extra (matchmaking demos): the aim punch at the shot (pitch, yaw, roll) and the attack's moment.
    float aimPunch[3] = {};
    int32_t attackTick = 0;
    float attackFrac = 0.f;
    // never used: player_inair and player_scoped are 0 on every record (docs/validation.md).
};

// The pawn's entity index from the record's handle; -1 for the invalid handle.
int HudFireBulletsEntityIndex(uint32_t player);

// Reads the protobuf bytes of a CMsgTEFireBullets. False when they aren't a whole message (a field cut short, a wire
// type protobuf doesn't have); fields it doesn't know are skipped, so fields Valve adds don't matter.
bool HudDecodeFireBullets(const uint8_t* data, size_t size, HudFireBullets* out);

// The records of the last few seconds, every player's: a shot is joined to its record when the frame that shows it,
// or the network update that showed it, judges it. Records arrive in the packet of the shot's tick, ahead of its entity
// update; at fast playback several updates' worth at once. Keyed by pawn, gun and server tick, so a seek that plays a
// stretch again puts the same record in the same place, and TrueView, which predicts shots without records, adds none.
constexpr int kHudFireBulletsKept = 512;
// Shots the magazine never shows, which only their record has (hud_state.cpp adds them): one fired on the tick its
// shooter died (the weapon is dropped in the same update; 105 in the corpus) and a Glock burst's second and third
// bullets (m_fLastShotTime moves on the first only; 14). A record is one of those once the newest tick read is this far
// past it with no shot the magazine showed claiming it (NoteDetected): every magazine shot is seen at the network
// update that brings its tick, the record a moment before it.
constexpr int kHudRecordOnlyDelayTicks = 8;
// A shot the magazine showed on ticks first..last (simulation numbering) claims the records of its pawn on first - 2 ..
// last + 1: a record's tick is the shot time's whole tick, the shot's own tick or the one before. A Glock burst's next
// bullet is 3 ticks on, out of reach.
constexpr int kHudRecordClaimBefore = 2;
constexpr int kHudRecordClaimAfter = 1;
constexpr int kHudDetectedShotsKept = 256;

class HudFireBulletsStore {
   public:
    void Add(const HudFireBullets& record);
    // The record of a shot by this pawn's gun (itemDef 0: any) whose tick is within slack of tick, the nearest; nullptr
    // when there's none.
    const HudFireBullets* Find(int entityIndex, uint16_t itemDef, int tick, int slack) const;
    void Clear();
    int Count() const { return count_; }

    // A shot the magazine showed, on one of ticks first..last: its record isn't a record-only shot.
    void NoteDetected(int entityIndex, int firstTick, int lastTick);
    // Records from this tick on are of a stretch watched: after a seek or fast-forward, from the first network update
    // played (INT_MAX: none until then). Records before it are never handed out.
    void SetWatchedFrom(int tick) { watchedFrom_ = tick; }
    int WatchedFrom() const { return watchedFrom_; }
    // The records no shot the magazine showed claims, once newestTick is kHudRecordOnlyDelayTicks past them, oldest
    // first. Each is handed out once, until a seek plays its stretch again (Add puts the record back).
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

// The facts of a shot only its record has (kHudRecordOnlyDelayTicks), from the shooter's ticks kept (HudGameTicks): on
// the record's tick + 1 (the shot time's whole tick is the one before the tick a shot shows on, but for times exactly
// on a tick, 3% of shots). A shot on the tick its shooter died takes the tick before's ground, stance and speed: the
// dead pawn's flags are cleared on that tick. speed: the shooter's for the speed rule, -1 unknown. Returns the shot's
// tick.
int HudRecordOnlyFacts(const HudGameTicks& ticks, const HudFireBullets& record, const HudWeaponSpeed* weapon,
                       bool isShooterDying, HudShotFacts* facts, float* speed);

// Where a live shot's facts came from (HudJudgeLiveShot), for the logs.
enum class HudFactsSource : uint8_t {
    Live,   // the shooter's ticks kept at the network updates (HudGameTicks)
    Extra,  // those, with the punch's attack time from the record's Extra
    File,   // the history file's shot table (version 5), written from the demo
};
// "live", "extra", "file".
const char* HudFactsSourceName(HudFactsSource source);

// One shot judged live: the shooter's ticks kept, the shot's tick (simulation numbering), its gun and record, and the
// history file's entry when the file is lined up (file tick = shotTick + fileOffset).
struct HudLiveShot {
    const HudGameTicks* ticks = nullptr;
    int shotTick = -1;
    const HudWeaponSpeed* weapon = nullptr;
    const HudFireBullets* record = nullptr;  // nullptr: none found
    bool isRecordOnly = false;               // only its record has it: on the record's tick + 1 (HudRecordOnlyFacts)
    bool isShooterDying = false;             // a record-only shot on the tick its shooter died
    const HudHistoryFile* file = nullptr;    // nullptr: none, not lined up, or without a shot table
    int fileRow = -1;
    int fileOffset = 0;
};

// Rules V and P for a live shot, from the best facts there are: (a) the history file's entry for it (its penalties,
// recoil index, record values and both punch states with their times, written from the demo, and the records of its
// tick and the one before: exactly what the shot index judges, HudJudgeFileShot); (b) else the ticks kept, with the
// punch's attack time from Extra's attack_tick_count + attack_tick_frac when the record has Extra: under TrueView the
// spectated player's networked m_predictableBaseTick can be whole half ticks off the demo's (in game, 5 Nov 2026:
// 1.0 and 1.5 ticks early); (c) else the ticks kept as they are. speed: the shooter's on the shot tick (the tick before
// for a death-tick shot), -1 unknown, and isOnGround, for the speed rule when the record doesn't decide.
struct HudLiveJudgement {
    HudShotGame game;
    HudFactsSource source = HudFactsSource::Live;
    float speed = -1.f;
    int isOnGround = -1;
};
HudLiveJudgement HudJudgeLiveShot(const HudLiveShot& shot, float tickInterval);

// The server tick of a shot's record from the weapon's m_fLastShotTime: its whole tick (43,499 of 43,501 records; the
// 2 others a tick off, times exactly on a tick late in a match), exact since the tick interval is a power of two.
int HudFireBulletsTickOf(float lastShotTime, float tickInterval);
