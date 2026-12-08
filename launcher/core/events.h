#pragma once

#include <string>

// hud-launcher --events prints each line as "<kind>\t<text>", where text is the line the console prints. cs-demo-ui.exe
// reads them; its stdin commands are "stop", "yes" and "no".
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
inline constexpr const char* kEventRecordings = "recordings";

inline constexpr const char* kCommandStop = "stop";
inline constexpr const char* kCommandYes = "yes";
inline constexpr const char* kCommandNo = "no";

// One "<kind>\t<line>\n" per line of text.
std::string EventLines(const char* kind, const std::string& text);

struct EventLine {
    std::string kind;
    std::string text;
};

// A line without a tab is a step: hud-launcher.exe prints usage that way.
EventLine ParseEventLine(const std::string& line);
