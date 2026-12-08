#pragma once

#include <string>
#include <vector>

#include "events.h"

// What cs-demo-ui.exe knows about one run of hud-launcher.exe, from its event lines and exit code.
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

// While it runs: one row per step, in the order they happen. game is "CS2" or "CS:GO".
std::vector<WindowRow> ProgressRows(const SessionView& view, const std::string& game);

// After it ends. A cleanup run (--restore) has no game session.
std::vector<WindowRow> OutcomeRows(const SessionView& view, const std::string& game, bool isCleanup);

// Whether a Retry cleanup button belongs under the outcome.
bool NeedsCleanup(const SessionView& view);

// The summary lines without the console's indent.
std::vector<std::string> SummaryRows(const SessionView& view);

// "de_mirage" → "Mirage". Empty stays empty.
std::string MapDisplayName(const std::string& map);
