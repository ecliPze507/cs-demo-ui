#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "hud_history_file.h"
#include "hud_shot_index.h"

// Stepping through every kill in the demo, and the kill sheet (kill review, 6 Nov 2026). A video maker reviews whole
// demos kill by kill, everyone's, to count how often a kill came from an inaccurate shot: he scrubbed CS2's timeline to
// each one, switched the camera to the killer and went back a few seconds. The panel's ◁ ▷ can step through the kills
// instead of the bad shots (hud_steps): each jump plays the fight from 2 s before the killer's first shot, on the
// killer, and pauses just after the kill. The menu writes a sheet with one row per kill, numbered the same, with the
// panel's verdicts filled in (shared/kill_sheet.h). Both read the history file's kill table (version 6).
// Pure, for the unit tests.

// A fight is the killer's shots that end in the kill: no gap between two of them over kHudFightGapSeconds, none more
// than kHudFightMaxSeconds before the kill, and the last within kHudFightLastShotSeconds of it (a kill by a gun lands
// on its shot's tick). A kill with a grenade, a knife or fire, or with no such shot, has no fight: its landing starts
// kHudKillNoShotLeadSeconds before the kill.
constexpr float kHudFightGapSeconds = 2.f;
constexpr float kHudFightMaxSeconds = 10.f;
constexpr float kHudFightLastShotSeconds = 1.f;
// A jump plays from this long before the fight's first shot, the replay buttons' 2 s, which the video maker called
// "such a time saver", and pauses this long after the kill.
constexpr float kHudKillLeadSeconds = 2.f;
constexpr float kHudKillAfterSeconds = 1.f;
constexpr float kHudKillNoShotLeadSeconds = 3.f;

// shotTicks: one player's shot ticks, sorted (several on one tick allowed). The first shot of the fight that ends in a
// kill on killTick, -1 when there's none.
int HudFightStartTick(const std::vector<int>& shotTicks, int killTick, float tickInterval);

// Where a jump to a kill lands: playback from kHudKillLeadSeconds before the fight's first shot (fightStartTick, -1
// none: kHudKillNoShotLeadSeconds before the kill), paused kHudKillAfterSeconds after the kill. Never before tick 0.
HudLanding HudKillLandingFor(int fightStartTick, int killTick, float tickInterval);

// The kills ◁ ▷ step through and the sheet lists: in the match (not warmup), by a player, not their own death.
bool HudIsReviewedKill(const HudFileKill& kill);
// A kill with a gun, whose fight is the killer's shots: the item definition's category, else the game's name for the
// weapon when the item is unknown (a pistol or rifle kill always has its item).
bool HudIsGunKill(const HudFileKill& kill);

// Every player's shot ticks, sorted, by the player table's row: from the shot table, or from the records' shot counts
// in a file without one. False when the file can't be read.
bool HudPlayerShotTicks(const HudHistoryFile& file, std::vector<std::vector<int>>* out);

// A kill ◁ ▷ can land on, in the file's ticks.
struct HudKillStop {
    int index = 0;   // into the file's kill table
    int number = 0;  // 1 for the first reviewed kill: the counter's and the sheet's number
    int killTick = 0;
    int fightStartTick = -1;
    HudLanding landing;
    int killer = -1;  // player table rows
    int victim = 0;
};

// The reviewed kills (HudIsReviewedKill), in the kill table's order, with their fights and landings.
std::vector<HudKillStop> HudKillStops(const HudHistoryFile& file, const std::vector<std::vector<int>>& shotTicks);

// Stepping by position in killTicks (the stops' kill ticks in demo ticks, sorted; two kills can share a tick). From the
// stop just landed on (landed >= 0, an index into killTicks); else from the tick on screen: ▷ to the first kill after
// it, ◁ to the last at or before it (the one just seen included). -1 when there's none that way.
int HudNextKill(const std::vector<int>& killTicks, int tick, int landed);
int HudPreviousKill(const std::vector<int>& killTicks, int tick, int landed);
// The counter's "14" in "14/183": the stop landed on, else how many kills are at or before the tick.
int HudKillPosition(const std::vector<int>& killTicks, int tick, int landed);
// Whether the stop landed on stays the counter's at this tick: from a second before its lead-in to 3 s after its pause,
// and all the while the landing is on its way (as HudKeepsLandedShot).
bool HudKeepsLandedKill(const HudLanding& landing, int tick, bool isLanding);

// CS2's round clock at the kill, the time left: "1:37"; "bomb" once the bomb is down (the clock shows the bomb then);
// empty when unknown.
void HudFormatRoundClock(const HudFileKill& kill, char* out, size_t size);
// The kill's weapon as the game names it, "M4A1-S" for the silenced M4 (the parser's "M4A1").
std::string HudKillWeaponName(const HudFileKill& kill);
// What sets the kill apart, for the panel's kill line and the sheet: "HS", "wallbang", "through smoke", "no scope",
// "blind", "team kill", joined by " · ". Empty for none.
std::string HudKillNotes(const HudFileKill& kill);

// The panel's kill line while a kill is landed on, either side of the names (drawn with an arrow between them):
// "R7 1:37" and "M4A4 · HS".
void HudFormatKillLine(const HudFileKill& kill, char* left, size_t leftSize, char* right, size_t rightSize);

// One row of the kill sheet: the kill, and what the panel's rules say about both players' shots in the fight.
struct HudKillReview {
    HudKillStop stop;
    HudFileKill kill;
    // The killer's bursts in the fight, from its first shot to the kill: the first one's verdict and timing, and how
    // many bursts and shots.
    bool hasKillerShot = false;
    HudIndexedBurst killerFirst;
    int killerBursts = 0;
    int killerShots = 0;
    // The victim's bursts from kHudFightGapSeconds before the killer's first shot (or the kill without a fight) to the
    // kill: whether they shot at all, and first.
    bool hasVictimShot = false;
    bool didVictimShootFirst = false;
    HudIndexedBurst victimFirst;
};

// The sheet's rows, one per HudKillStops entry. bursts[row]: the player's bursts (HudIndexBursts).
std::vector<HudKillReview> HudReviewKills(const HudHistoryFile& file, const std::vector<HudKillStop>& stops,
                                          const std::vector<std::vector<HudIndexedBurst>>& bursts);

// The whole file by the panel's rules, for ◁ ▷ and the kill sheet: every player's bursts, and the kills to step
// through when the file has a kill table.
struct HudFileReview {
    std::vector<std::vector<HudIndexedBurst>> bursts;  // by player row
    bool hasKills = false;
    std::vector<HudKillStop> killStops;
};
// False, with why, when the file can't be read; false without why once isCancelled is set.
bool HudReviewFile(const HudHistoryFile& file, HudFileReview* review, std::string* error,
                   const std::atomic<bool>* isCancelled = nullptr);

// A burst's first shot in the panel's words, lower case for the sheet: "accurate", "moving", "in air", "recovering",
// "at limit", "unknown".
const char* HudVerdictName(HudShotVerdict verdict);
