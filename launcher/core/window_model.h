#pragma once

#include <string>
#include <vector>

#include "events.h"

struct WindowScore {
    int accurate = 0;
    int firstShots = 0;
    int tagged = 0;
    int pooledAccurate = 0;
    int pooledFirstShots = 0;
    int pooledDemos = 0;
    std::string owner;
};

bool ParseScore(const std::string& text, WindowScore* score);
int ScorePercent(int part, int whole);

struct SessionView {
    enum class History { None, Reading, Ready, Off };

    std::vector<std::string> log;
    bool isInstalled = false;
    bool isRunning = false;
    bool isHudRunning = false;
    bool isClosed = false;
    bool isClean = false;
    bool hasRecordings = false;
    History history = History::None;
    std::string historyText;
    std::string wait;
    std::string question;
    std::vector<std::string> warnings;
    std::vector<std::string> refusals;
    std::vector<std::string> problems;
    std::vector<std::string> summary;
    std::string practise;
    std::string pooled;
    std::string breakdown;
    bool hasScore = false;
    WindowScore score;
    // The bad shots in duels; hasShots once the list was sent, also when it's empty.
    bool hasShots = false;
    std::vector<ShotRow> shots;
    bool isFinished = false;
    int exitCode = -1;

    void Apply(const EventLine& event);
    void Finish(int code);
};

enum class RowMark { Done, Busy, Warning, Problem };

struct WindowRow {
    RowMark mark;
    std::string text;
};

std::vector<WindowRow> ProgressRows(const SessionView& view, const std::string& game);

std::vector<WindowRow> OutcomeRows(const SessionView& view, const std::string& game, bool isCleanup);

// After the demo was read, before the game runs: only what went wrong.
std::vector<WindowRow> ResultRows(const SessionView& view);

// Whether a click on a shot can reach the game that's running.
bool CanJumpInGame(const SessionView& view);

bool NeedsCleanup(const SessionView& view);

std::vector<std::string> SummaryRows(const SessionView& view);

std::string MapDisplayName(const std::string& map);
