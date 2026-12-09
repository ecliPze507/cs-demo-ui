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

struct HudKillStop {
    int index = 0;
    int number = 0;
    int killFileTick = 0;
    int fightStartFileTick = -1;
    HudLanding landing;
    int killer = -1;
    int victim = 0;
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
    HudFileKill kill;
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

// The bad shots ◁ ▷ step through, from Jeff (8 Dec 2026): only in a duel, the 2 s up to a kill or death of the
// shooter, and only with a gun one counter-strafes for, a rifle or the Deagle. Spam through a smoke is left out.
constexpr float kHudDuelSeconds = 2.f;
bool HudIsDuelGun(uint16_t itemDef);
std::vector<int> HudDuelBadShotTicks(const std::vector<HudIndexedBurst>& bursts, const std::vector<HudFileKill>& kills,
                                     int player, float tickInterval);
