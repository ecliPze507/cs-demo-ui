#pragma once

#include <string>

inline constexpr const char* kEventStep = "step";
inline constexpr const char* kEventWarning = "warning";
inline constexpr const char* kEventRefused = "refused";
inline constexpr const char* kEventWait = "wait";
inline constexpr const char* kEventQuestion = "question";
inline constexpr const char* kEventInstalled = "installed";
inline constexpr const char* kEventRunning = "running";
inline constexpr const char* kEventHud = "hud";
inline constexpr const char* kEventHistoryReading = "history-reading";
inline constexpr const char* kEventHistoryReady = "history-ready";
inline constexpr const char* kEventHistoryOff = "history-off";
inline constexpr const char* kEventClosed = "closed";
inline constexpr const char* kEventClean = "clean";
inline constexpr const char* kEventNotClean = "not-clean";
inline constexpr const char* kEventSummary = "summary";
inline constexpr const char* kEventScore = "score";
inline constexpr const char* kEventBreakdown = "breakdown";
inline constexpr const char* kEventPractise = "practise";
inline constexpr const char* kEventPooled = "pooled";
inline constexpr const char* kEventRecordings = "recordings";
// The player's bad shots in duels: their count, then one kEventShot each.
inline constexpr const char* kEventShots = "shots";
inline constexpr const char* kEventShot = "shot";

inline constexpr const char* kCommandStop = "stop";
inline constexpr const char* kCommandYes = "yes";
inline constexpr const char* kCommandNo = "no";
// "shot <tick>": land the running game on that shot (a ShotRow's fileTick).
inline constexpr const char* kCommandShot = "shot";

std::string EventLines(const char* kind, const std::string& text);

struct EventLine {
    std::string kind;
    std::string text;
};

EventLine ParseEventLine(const std::string& line);

// A bad shot in a duel, worded as the panel's shot row.
struct ShotRow {
    int fileTick = -1;
    std::string when;
    std::string weapon;
    std::string word;
    std::string timing;
};

// A kEventShot's text: the fields with tabs between.
std::string ShotRowText(const ShotRow& row);
bool ParseShotRow(const std::string& text, ShotRow* row);
// For the console and the log: "R7 1:23  AK-47  94 ms too early".
std::string ShotRowLine(const ShotRow& row);
