#pragma once

#include <string>
#include <vector>

#include "window_model.h"

// cs-demo-ui.exe's one screen, drawn with Dear ImGui like the panel. hud_preview draws it too (--window-states).

inline constexpr float kWindowWidth = 560.f;  // DIP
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

// What a frame drew, in client pixels: for tools/window_check.py (HUD_DEV_WINDOW_DUMP).
struct UiItem {
    std::string kind;  // link, row-done, row-busy, row-warning, row-problem, text, label, title, recent, ...
    std::string text;
    float x0, y0, x1, y1;
};

struct WindowUi {
    std::string version;
    WindowPhase phase = WindowPhase::Ready;
    bool isCleanup = false;
    std::string demoName;
    std::string map;  // display name
    std::string game = "CS2";
    std::string duration;
    const SessionView* session = nullptr;
    std::vector<RecentItem> recent;
    WindowChecks checks;
    FollowMode follow = FollowMode::You;
    char player[32] = {};
    std::string note;
    bool hasKillSheet = false;
    std::string about;
    bool isDetailsOpen = false;
    std::vector<UiItem>* drawn = nullptr;  // filled when set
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

// After ImGui::CreateContext. The fonts come from this module's resources (hud_fonts.rc), with Windows' Segoe UI and
// Microsoft YaHei merged in for names in other scripts.
void SetUpWindowFonts();
// scale: the window's DPI over 96.
void SetUpWindowStyle(float scale);
// One frame, between ImGui::NewFrame and ImGui::Render. Changes ui only for its own controls (details, follow).
UiResult DrawWindowUi(WindowUi* ui);
