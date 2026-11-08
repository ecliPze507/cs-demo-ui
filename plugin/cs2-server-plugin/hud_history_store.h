#pragma once

#include <cstdint>
#include <vector>

#include "hud_history_file.h"
#include "hud_shots.h"
#include "hud_speed_history.h"

// The graph after a seek or a switch of player. Without this, a seek starts the graph and the shot row empty, as a new
// stretch of watching. Now they're rebuilt from the ticks before the one shown:
// - from the history file (hud_history_file.h), once it has been lined up with the live ticks (HudAlignHistoryFile):
//   the demo's own value on every tick, so a seek forward, or to a part never watched, has its graph too. It's taken
//   over what was watched: right after a seek the game drops frames for a moment, and those ticks show late or not at
//   all (docs/history.md);
// - else from what the panel took live, kept across seeks for the last kHudRetainedTicks ticks (HudRetention), so a
//   seek back shows exactly what was on screen there.
// The ticks are replayed through the graph and the shot tracker in order, the same calls a live frame makes, so the
// shot markers, the last burst and its timing come back as watching would have left them. Pure, for the unit tests.

// The file's row of the player with this key (HudPlayerKey), -1 none.
int HudFindFilePlayer(const HudHistoryFile& file, uint64_t key);

// The calls one tick can hold. A tick has one Update with an effect (later ones on the same tick without shots change
// nothing), a gap before it, and the shots of skipped ticks after it (fast playback).
constexpr int kHudTickCalls = 4;

// One tick of one player's graph and shot tracker.
struct HudTickRecord {
    int tick = -1;  // the demo tick, the graph's numbering
    uint64_t player = 0;
    int pawnIndex = 0;
    uint32_t pass = 0;  // live: which stretch of watching (HudRetention::Live)
    bool isFromFile = false;
    bool hasSample = false;
    HudHistorySample sample = {};  // as the graph holds it after the tick's last frame
    int callCount = 0;
    HudTrackerCall calls[kHudTickCalls];
    bool isCallsCut = false;  // a call didn't fit: the replay misses it
    // Live: the graph's speed was the networked one, at this playback speed (0 while fast-forwarding through a seek),
    // and the server tick of the state on screen (-1 unknown). For lining up the file (HudAlignHistoryFile).
    bool isNetworked = false;
    float timeScale = 0.f;
    int shownTick = -1;
    // The tick's own limit: the next tick's shots are judged by it (HudShotLimit).
    HudShotLimit limit;
    // And its own gun and stance: the next tick's shots go in bursts by that gun (a switch on the shot's tick: 15 of
    // 9,630 bursts in the corpus split mid-spray without it).
    HudRecoveryInput gun;
};

// Adds a call to the record, leaving out the ones that change nothing: an Update without shots on a tick already
// updated, an AddShot without shots, a gap right after a gap.
void HudRecordCall(HudTickRecord* record, const HudTrackerCall& call);

void HudReplayRecord(const HudTickRecord& record, HudSpeedHistory* history, HudShotTracker* tracker);

// 32 s at 64 ticks: a seek back of up to 22 s still has a full 10 s graph before it.
constexpr int kHudRetainedTicks = 2048;

// What the panel took live, one record per tick (the newest player shown on it), kept across seeks.
class HudRetention {
   public:
    HudRetention();
    // The record of this tick for this pass: the kept one when it's this pass's, else a fresh one in its place.
    HudTickRecord& Live(int tick, uint64_t player, int pawnIndex, uint32_t pass);
    const HudTickRecord* Find(int tick, uint64_t player) const;
    void Clear();
    int Capacity() const { return (int)slots_.size(); }
    const HudTickRecord& Slot(int i) const { return slots_[(size_t)i]; }

   private:
    std::vector<HudTickRecord> slots_;
};

// The record a live frame would have made from the file's state of a tick: speed, limit, colours, verdicts by the
// HUD's own rules. previousLimit and previousGun: the tick before's, for the shots (nullptr: none, the tick's own).
// game: the shots' answer from the file's shot table (HudJudgeFileShot), nullptr without one. hitPunchMs: the tick's
// hit's aim punch time (HudFileHitPunchMs).
HudTickRecord HudRecordFromFile(const HudFileRecord& file, int demoTick, uint64_t player,
                                const HudShotLimit* previousLimit, const HudRecoveryInput* previousGun = nullptr,
                                const HudShotGame* game = nullptr, int hitPunchMs = -1);

// The aim punch time over a hit the file marks on fileTick, for its player's row: the kick table's (version 9) as the
// live ticks are looked up (kHudHitPunchBefore), 0 when it has none there. -1 without a hit or without the table.
int HudFileHitPunchMs(const HudHistoryFile& file, int row, int fileTick, bool isHit);

// Rule V and P for a shot of the file's shot table (version 5): its record, and the shooter's ground, stance and mode
// from the records of its tick and the tick before (before: nullptr when the file has none). A shot on the tick its
// shooter died takes the tick before's ground and stance (and HudBurstIndexer its speed): the death clears the pawn's
// flags in the same tick (MM_1 tick 18087: m_fFlags 0x20010082, not on the ground), after the shot.
HudShotGame HudJudgeFileShot(const HudFileShot& shot, const HudFileRecord& record, const HudFileRecord* before,
                             float tickInterval);

// The file's speed of a tick, as the speed tracker works it out from the networked velocity.
float HudFileSpeed(const HudFileRecord& file);

// How the file lines up with what the game shows: file tick = shown tick + shownOffset. The shown tick is the server
// tick of the state on screen (the simulation time's), which runs a steady number of ticks ahead of the demo's tick
// counter at 1x, but trails or leads it by 1 to 3 ticks on a quarter of the frames at 4x (docs/validation.md): lined up
// by the demo tick, 4x matched 111 of 276 ticks at best, by the shown tick every one.
struct HudAlignment {
    bool isLinedUp = false;
    int shownOffset = 0;
    int compared = 0;    // live ticks moving on the networked speed, compared
    int matched = 0;     // their speed within kHudAlignTolerance of the file's at the offset
    int exact = 0;       // equal, bit for bit
    int secondBest = 0;  // matches at the next best offset
};

constexpr int kHudAlignMaxOffset = 8;
constexpr int kHudAlignMinTicks = 64;
constexpr float kHudAlignMinShare = 0.95f;
// The game decodes the networked velocity about a millionth larger than the parser the file comes from: 0.0003 u/s at
// most (docs/history.md).
constexpr float kHudAlignTolerance = 0.01f;
constexpr float kHudAlignMinSpeed = 5.f;
constexpr int kHudLeadMinTicks = 16;
constexpr int kHudLeadMinSeen = 3;

// The offset at which the kept live ticks' speeds match the file's, at any playback speed. Lined up when one offset
// matches at least kHudAlignMinShare of them and no other comes close: a file from another demo matches at none.
HudAlignment HudAlignHistoryFile(const HudRetention& retention, const HudHistoryFile& file);

// The shown tick less the demo tick at this playback speed, from the live ticks kept at it: the largest seen at least
// kHudLeadMinSeen times, since the state shown only ever lags it. One less at 4x than at 1x. False with fewer than
// kHudLeadMinTicks of them.
bool HudShownLead(const HudRetention& retention, float timeScale, int* lead);
// How far back a restore replays: twice the longest graph, so the shot tracker has seen what led up to its shots.
constexpr int kHudReplayTicks = 1280;

struct HudRestoreRequest {
    int tick = 0;         // the frame's demo tick: the graph is filled up to tick - 1
    uint64_t player = 0;  // HudPlayerKey
    int pawnIndex = 0;
    int ticks = kHudReplayTicks;
    const HudRetention* retention = nullptr;
    const HudHistoryFile* file = nullptr;  // nullptr: none, or not lined up
    int fileOffset = 0;                    // file tick = demo tick + fileOffset
};

struct HudRestoreResult {
    int liveTicks = 0;
    int fileTicks = 0;
    int firstTick = -1;
    int shots = 0;  // shot tracker markers after the replay
    bool hasLast = false;
    HudTickRecord last;  // tick - 1's record, when there is one
};

// Clears the graph and the tracker, then replays the ticks before request.tick into them: back from tick - 1, each
// tick's from the file when it has the player there, else the live record kept for this player and pawn, until the
// pawn changes, the player is dead or there's neither.
HudRestoreResult HudRestoreGraph(const HudRestoreRequest& request, HudSpeedHistory* history, HudShotTracker* tracker);

// A jump further than this starts the graph over.
constexpr int kHudFollowMaxStep = 64;
// Matchmaking demos lack a player on a tick now and then, 1 to 6 ticks at a time (84 to 3,349 gaps a match in four;
// none in the pro and FACEIT demos but a disconnect). A gap up to this long carries the tick before's state on; a
// longer one ends the life.
constexpr int kHudFollowMaxGap = 8;

// The panel on the player's clock (hud_player_clock.h). TrueView draws the spectated player a few ticks past the
// snapshot on screen, ticks the game has no readings of yet, so the graph and the shot tracker come from the history
// file up to the player's tick: each tick's state made into a record and replayed as HudRestoreGraph does.
class HudFileFollower {
   public:
    // Brings the graph and the tracker up to this tick (the graph's numbering: file tick = tick + fileOffset), the
    // file's ticks in order. Starts over for another player, an earlier tick, another offset or a jump past
    // kHudFollowMaxStep. Stays on the last tick of the player's life in the file: the file has a death before TrueView
    // draws it. Over a gap in the file (kHudFollowMaxGap), the tick before's state, without its shots and hit. False
    // when the file doesn't have the player alive on the tick or the stretch before it.
    bool Follow(const HudHistoryFile& file, int fileOffset, uint64_t player, int tick);
    void Clear();

    int Tick() const { return tick_; }  // the newest tick fed, -1 none
    const HudSpeedHistory& History() const { return history_; }
    const HudShotTracker& Tracker() const { return tracker_; }
    const HudFileRecord& State() const { return state_; }    // the file's state on Tick()
    const HudTickRecord& Record() const { return record_; }  // and its record: speed, limit, gun

   private:
    HudSpeedHistory history_;
    HudShotTracker tracker_;
    uint64_t player_ = 0;
    int fileOffset_ = 0;
    int tick_ = -1;
    int filePawn_ = -1;
    bool isStopped_ = false;  // the next tick in the file is another life
    int gapTicks_ = 0;        // the ticks of the gap Tick() is in, 0 none
    HudFileRecord state_;
    HudTickRecord record_;
    std::vector<HudFileRecord> read_;
};
