#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "hud_history_file.h"
#include "hud_shot_index.h"

constexpr float kHudFightGapSeconds = 2.f;
constexpr float kHudFightMaxSeconds = 10.f;
constexpr float kHudFightLastShotSeconds = 1.f;
constexpr float kHudKillLeadSeconds = 2.f;
constexpr float kHudKillAfterSeconds = 1.f;
constexpr float kHudKillNoShotLeadSeconds = 3.f;

int HudFightStartTick(const std::vector<int>& shotTicks, int killTick, float tickInterval);

HudLanding HudKillLandingFor(int fightStartTick, int killTick, float tickInterval);

bool HudIsReviewedKill(const HudFileKill& kill);
bool HudIsGunKill(const HudFileKill& kill);

bool HudPlayerShotTicks(const HudHistoryFile& file, std::vector<std::vector<int>>* out);

// A bullet kills on the tick it's fired, or the one after.
constexpr int kHudKillShotTicks = 1;

// The shot that killed: the killer's last one by the kill's tick.
struct HudKillShot {
    int fileTick = -1;
    float speed = 0.f;
    bool hasThreshold = false;
    float threshold = 0.f;
};
HudKillShot HudKillShotOf(const HudHistoryFile& file, const HudFileKill& kill, const std::vector<int>& killerShotTicks);

// The player's speed at a time between two of the file's ticks.
bool HudFileSpeedAt(const HudHistoryFile& file, int player, float tick, float* speed);

// A player's screen draws the others as they were their latency before the player's own tick (finding 69).
inline float HudSeenTick(int ownTick, float latencyTicks) { return (float)ownTick - latencyTicks; }

struct HudKillStop {
    HudFileKill kill;
    int number = 0;
    int fightStartFileTick = -1;
    HudLanding landing;
    int killer = -1;
    int victim = 0;
    HudKillShot shot;
};

std::vector<HudKillStop> HudKillStops(const HudHistoryFile& file, const std::vector<std::vector<int>>& shotTicks);

int HudNextKill(const std::vector<int>& killTicks, int tick, int landed);
int HudPreviousKill(const std::vector<int>& killTicks, int tick, int landed);
int HudKillPosition(const std::vector<int>& killTicks, int tick, int landed);
bool HudKeepsLandedKill(const HudLanding& landing, int tick, bool isLanding);

void HudFormatRoundClock(const HudFileKill& kill, char* out, size_t size);
// The parser names the M4A1-S "M4A1".
std::string HudKillWeaponName(const HudFileKill& kill);
std::string HudKillNotes(const HudFileKill& kill);

void HudFormatKillLine(const HudFileKill& kill, char* left, size_t leftSize, char* right, size_t rightSize);

struct HudKillReview {
    HudKillStop stop;
    bool hasKillerShot = false;
    HudIndexedBurst killerFirst;
    int killerBursts = 0;
    int killerShots = 0;
    bool hasVictimShot = false;
    bool didVictimShootFirst = false;
    HudIndexedBurst victimFirst;
};

std::vector<HudKillReview> HudReviewKills(const HudHistoryFile& file, const std::vector<HudKillStop>& stops,
                                          const std::vector<std::vector<HudIndexedBurst>>& bursts);

struct HudFileReview {
    std::vector<std::vector<HudIndexedBurst>> bursts;
    bool hasKills = false;
    std::vector<HudKillStop> killStops;
};
bool HudReviewFile(const HudHistoryFile& file, HudFileReview* review, std::string* error);

constexpr float kHudDuelSeconds = 2.f;
bool HudIsDuelGun(uint16_t itemDef);
// A bad shot in a duel: the burst, and the kill that ended the duel, as indexes into the lists given.
struct HudDuelBadShot {
    int burst = 0;
    int kill = 0;
};
std::vector<HudDuelBadShot> HudDuelBadShots(const std::vector<HudIndexedBurst>& bursts,
                                            const std::vector<HudFileKill>& kills, int player, float tickInterval);
std::vector<int> HudDuelBadShotTicks(const std::vector<HudIndexedBurst>& bursts, const std::vector<HudFileKill>& kills,
                                     int player, float tickInterval);
