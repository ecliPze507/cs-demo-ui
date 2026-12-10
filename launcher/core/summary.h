#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "events.h"
#include "hud_history_file.h"
#include "hud_shot_index.h"

struct DemoSummary {
    int firstShots = 0;
    int accurate = 0;
    int tagged = 0;
    int tooEarly = 0;
    int keptMoving = 0;
    int movingOther = 0;
    int inAir = 0;
    int recovering = 0;
    int atLimit = 0;
    int unknown = 0;
    int medianTooEarlyMs = -1;
    int holding = 0;
    int gliding = 0;
    int counterStrafing = 0;
    int medianCounterStrafingMs = -1;
};

DemoSummary SummarizeBursts(const std::vector<HudIndexedBurst>& bursts, float tickInterval);

// The player's bad shots in duels, the set the strip's BAD SHOT steps go through, each worded as the panel's shot
// row. The round and clock are the shot's, counted back from the kill that ended its duel.
std::vector<ShotRow> BadShotRows(const std::vector<HudIndexedBurst>& bursts, const std::vector<HudFileKill>& kills,
                                 int player, float tickInterval);

constexpr int kPractiseMinShots = 3;
std::string PractiseLine(const DemoSummary& summary, const std::string& name = "");

std::vector<std::string> FormatSummary(const DemoSummary& summary, const std::string& name = "");
std::string SummaryBreakdown(const DemoSummary& summary);

std::string SummaryOwner(const std::string& name);

std::string ProgressCsvHeader();
std::string ProgressCsvRow(const std::string& date, const std::string& demo, const std::string& map, uint64_t steamId,
                           const DemoSummary& summary);
std::string ProgressCsvWith(const std::string& csvText, const std::string& row, uint64_t steamId,
                            const std::string& demo);

constexpr int kPooledDemos = 5;
struct PooledProgress {
    int demos = 0;
    int firstShots = 0;
    int accurate = 0;
};
PooledProgress PoolProgress(const std::string& csvText, uint64_t steamId, const std::string& demo, int last);
std::string PooledLine(const PooledProgress& pooled, const std::string& name = "");

std::string ScoreText(const DemoSummary& summary, const PooledProgress& pooled, const std::string& name = "");
