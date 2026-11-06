#pragma once

// The summary hud-launcher prints when CS2 closes (UX pass, 5 Nov 2026): after a demo, a player took nothing away.
// It runs the plugin's own unit-tested code over the history file hud-history.exe wrote (hud_shot_index.h), so the
// numbers follow the panel's rules exactly, for the player the launcher followed (the Steam account signed in). Each
// burst's first shot in the match (warmup left out), as the panel's shot row has it; no duels or damage, which the
// history file doesn't hold.

#include <cstdint>
#include <string>
#include <vector>

#include "hud_shot_index.h"

struct DemoSummary {
    int firstShots = 0;
    int accurate = 0;  // "stopped ... before", and "tagged" ones (those too)
    int tagged = 0;
    int tooEarly = 0;     // moving, with how early ("94 ms too early")
    int keptMoving = 0;   // "no stop within 0.5 s"
    int movingOther = 0;  // moving whose stop never came to be known (died first, a gap in the demo)
    int inAir = 0;
    // Stopped, but fired with a fresh penalty still on the gun: a landing, a draw or a scope (hud_game_shot.h, Rule F).
    // Not accurate, like moving.
    int recovering = 0;
    int atLimit = 0;
    int unknown = 0;
    int medianTooEarlyMs = -1;
    // The moving first shots on the ground, by what the keys did (HudMoveKeys), and how early each kind was.
    int holding = 0;
    int gliding = 0;
    int counterStrafing = 0;
    int otherKeys = 0;
    int unknownKeys = 0;
    int medianCounterStrafingMs = -1;
};

DemoSummary SummarizeBursts(const std::vector<HudIndexedBurst>& bursts, float tickInterval);

// "One thing to practise", from the keys of the moving first shots on the ground: the kind with the most of them, when
// there are at least kPractiseMinShots of that kind. Empty otherwise.
constexpr int kPractiseMinShots = 3;
// name: the player's, from the demo, for someone else's shots; empty for the Steam account signed in ("your").
std::string PractiseLine(const DemoSummary& summary, const std::string& name = "");

// The window's lines: the counts, then what to practise. Empty when there are no first shots.
std::vector<std::string> FormatSummary(const DemoSummary& summary, const std::string& name = "");

// "your", or the name's possessive ("w0nderful's"); a name with control characters has them as spaces.
std::string SummaryOwner(const std::string& name);

// progress.csv in %LOCALAPPDATA%\cs-demo-ui: one row per demo summed up, to compare demos pooled, never one by one
// (about 46 first shots a demo is roughly ±14 points on its own). A column only ever goes on at the end, so a row
// written before it was added reads as blank there (recovering, 6 Nov 2026).
std::string ProgressCsvHeader();
std::string ProgressCsvRow(const std::string& date, const std::string& demo, const std::string& map, uint64_t steamId,
                           const DemoSummary& summary);
// progress.csv's text with this row in: a rerun of the same demo by the same player replaces its row rather than adding
// one (review of 5 Nov 2026: five reruns pooled as "your last 5 other demos"); the current header first, in place of
// any older one; a last line without its newline (saved by hand) gets one first.
std::string ProgressCsvWith(const std::string& csvText, const std::string& row, uint64_t steamId,
                            const std::string& demo);

// The player's last `last` demos in progress.csv's text, pooled, each once (its latest row). demo: this demo, left out
// (a rerun of it too), matched as the row stores it (commas as spaces).
constexpr int kPooledDemos = 5;
struct PooledProgress {
    int demos = 0;
    int firstShots = 0;
    int accurate = 0;
};
PooledProgress PoolProgress(const std::string& csvText, uint64_t steamId, const std::string& demo, int last);
// "Your last 3 other demos together: 71% accurate of 140 first shots." ("Your other demo: ..." for one). name as in
// FormatSummary. Empty without any.
std::string PooledLine(const PooledProgress& pooled, const std::string& name = "");
