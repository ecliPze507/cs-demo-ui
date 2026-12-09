#pragma once

#include <string>
#include <vector>

#include "window_model.h"

inline constexpr float kWindowWidth = 560.f;
inline constexpr float kWindowHeight = 480.f;

enum class WindowPhase { Ready, Busy, Done };

struct RecentItem {
    std::string name;
    std::string detail;
};

struct WindowChecks {
    bool isKnown = false;
    bool isSteamRunning = false;
    bool isCs2Running = false;
};

enum class FollowMode { You, Off, Player };

struct UiItem {
    std::string kind;
    std::string text;
    float x0, y0, x1, y1;
};

struct WindowUi {
    WindowPhase phase = WindowPhase::Ready;
    bool isCleanup = false;
    std::string demoName;
    std::string map;
    std::string game = "CS2";
    const SessionView* session = nullptr;
    std::vector<RecentItem> recent;
    WindowChecks checks;
    FollowMode follow = FollowMode::You;
    char player[32] = {};
    std::string note;
    bool hasKillSheet = false;
    std::string about;
    bool isDetailsOpen = false;
    std::vector<UiItem>* drawn = nullptr;
};

enum class UiAction {
    None,
    OpenDemo,
    PlayRecent,
    PlayAgain,
    Back,
    RetryCleanup,
    Cancel,
    AnswerYes,
    AnswerNo,
    FollowChanged,
    PanelSettings,
    CleanUp,
    OpenDataFolder,
    About,
    OpenKillSheet,
    OpenRecordings,
    CopyLog,
};

struct UiResult {
    UiAction action = UiAction::None;
    int index = 0;
};

// After ImGui::CreateContext.
void SetUpWindowFonts();
void SetUpWindowStyle(float scale);
// One frame, between ImGui::NewFrame and ImGui::Render.
UiResult DrawWindowUi(WindowUi* ui);
