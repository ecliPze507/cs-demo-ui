#pragma once

#include <string>
#include <vector>

#include "config.h"
#include "window_model.h"

inline constexpr float kWindowWidthDips = 560.f;
inline constexpr float kWindowHeightDips = 480.f;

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

struct UiItem {
    std::string kind;
    std::string text;
    float x0, y0, x1, y1;
};

struct WindowUi {
    WindowPhase phase = WindowPhase::Ready;
    bool isCleanup = false;
    std::string demoName;
    std::string mapName;
    std::string game = "CS2";
    const SessionView* session = nullptr;
    // What reading the demo gave: the summary and the bad shots. Kept while the game runs and after it.
    const SessionView* results = nullptr;
    // session is the demo's read, and the game hasn't run.
    bool isBeforeGame = false;
    std::vector<RecentItem> recent;
    WindowChecks checks;
    FollowMode follow = FollowMode::Auto;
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
    WatchShot,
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
void SetUpWindowStyle(float dpiScale);
// One frame, between ImGui::NewFrame and ImGui::Render.
UiResult DrawWindowUi(WindowUi* ui);
