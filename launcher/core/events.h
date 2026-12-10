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

inline constexpr const char* kCommandStop = "stop";
inline constexpr const char* kCommandYes = "yes";
inline constexpr const char* kCommandNo = "no";

std::string EventLines(const char* kind, const std::string& text);

struct EventLine {
    std::string kind;
    std::string text;
};

EventLine ParseEventLine(const std::string& line);
