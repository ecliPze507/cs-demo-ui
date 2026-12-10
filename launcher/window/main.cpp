#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <string>
#include <vector>

#include "command_line.h"
#include "config.h"
#include "demo_kind.h"
#include "events.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "kill_sheet.h"
#include "recent.h"
#include "win.h"
#include "window_hash.generated.h"
#include "window_model.h"
#include "window_ui.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "user32.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

static constexpr wchar_t kClassName[] = L"cs-demo-ui-window";
static constexpr UINT kMessageLines = WM_APP + 1;
static constexpr UINT kWmCopyGlobalData = 0x0049;
static constexpr UINT_PTR kChecksTimer = 1;
static constexpr UINT kChecksMilliseconds = 2000;

enum class Job { None, Results, Session, Cleanup, Settings, About };

// false: the game starts by itself once the demo is read.
static constexpr bool kWaitsForWatch = true;

static HWND g_window = nullptr;
static ID3D11Device* g_device = nullptr;
static ID3D11DeviceContext* g_context = nullptr;
static IDXGISwapChain* g_swapChain = nullptr;
static ID3D11RenderTargetView* g_target = nullptr;
static bool g_isMinimized = false;
static int g_framesLeft = 3;
// Frames drawn since the last input because the picture still changed (a popup sizes itself in its first frame).
static int g_settleFrames = 0;
static uint64_t g_lastDrawHash = 0;

static CRITICAL_SECTION g_linesLock;
static std::vector<std::string> g_lines;
static bool g_hasOutputEnded = false;

static Job g_job = Job::None;
static HANDLE g_process = nullptr;
static HANDLE g_input = nullptr;
static HANDLE g_reader = nullptr;
static std::vector<std::string> g_jobLines;

static WindowUi g_ui;
static constexpr char kElevatedNote[] = "cs-demo-ui runs as administrator: start it normally, or demos won't start.";
static std::wstring g_dumpPath;
static std::vector<UiItem> g_drawn;
static std::string g_lastDump;
static unsigned g_frame = 0;
static SessionView g_session;
static SessionView g_results;
static bool g_isCancelled = false;
static std::wstring g_pendingDemo;
static std::wstring g_demo;
static std::vector<std::wstring> g_recent;
static std::vector<std::wstring> g_recentShown;
static std::wstring g_dataFolder;

static void CreateTarget() {
    ID3D11Texture2D* back = nullptr;
    if (SUCCEEDED(g_swapChain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
        g_device->CreateRenderTargetView(back, nullptr, &g_target);
        back->Release();
    }
}

static void ReleaseDevice() {
    if (g_target != nullptr) {
        g_target->Release();
        g_target = nullptr;
    }
    if (g_swapChain != nullptr) {
        g_swapChain->Release();
        g_swapChain = nullptr;
    }
    if (g_context != nullptr) {
        g_context->Release();
        g_context = nullptr;
    }
    if (g_device != nullptr) {
        g_device->Release();
        g_device = nullptr;
    }
}

static bool CreateDevice() {
    DXGI_SWAP_CHAIN_DESC description = {};
    description.BufferCount = 2;
    description.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.OutputWindow = g_window;
    description.SampleDesc.Count = 1;
    description.Windowed = TRUE;
    description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    D3D_FEATURE_LEVEL level;
    HRESULT result =
        D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                      &description, &g_swapChain, &g_device, &level, &g_context);
    if (FAILED(result)) {
        result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                               &description, &g_swapChain, &g_device, &level, &g_context);
    }
    if (FAILED(result)) {
        return false;
    }
    CreateTarget();
    return true;
}

static bool IsChildRunning() { return g_process != nullptr; }

static DWORD WINAPI ReadOutput(void* parameter) {
    HANDLE pipe = (HANDLE)parameter;
    std::string partial;
    char buffer[4096];
    DWORD read = 0;
    while (ReadFile(pipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
        partial.append(buffer, read);
        EnterCriticalSection(&g_linesLock);
        for (size_t newline = partial.find('\n'); newline != std::string::npos; newline = partial.find('\n')) {
            g_lines.push_back(partial.substr(0, newline));
            partial.erase(0, newline + 1);
        }
        LeaveCriticalSection(&g_linesLock);
        PostMessageW(g_window, kMessageLines, 0, 0);
    }
    EnterCriticalSection(&g_linesLock);
    if (!partial.empty()) {
        g_lines.push_back(partial);
    }
    g_hasOutputEnded = true;
    LeaveCriticalSection(&g_linesLock);
    PostMessageW(g_window, kMessageLines, 0, 0);
    CloseHandle(pipe);
    return 0;
}

static bool ReadWhole(HANDLE file, std::string* bytes) {
    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > (256LL << 20)) {
        return false;
    }
    bytes->resize((size_t)size.QuadPart);
    DWORD read = 0;
    return ReadFile(file, bytes->data(), (DWORD)bytes->size(), &read, nullptr) && read == bytes->size();
}

static bool StartChild(Job job, const std::wstring& arguments, std::string* error) {
    std::wstring folder = ExecutableFolder();
    std::wstring exe = folder + L"\\hud-launcher.exe";
    // FILE_SHARE_READ alone: nobody can change it between the check and the start.
    HANDLE file =
        CreateFileW(exe.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        *error = "hud-launcher.exe is missing next to cs-demo-ui.exe. Unzip cs-demo-ui again.";
        return false;
    }
    std::string bytes, actual;
    bool isOurs = ReadWhole(file, &bytes) && Sha256Matches(bytes, HUD_LAUNCHER_SHA256, &actual);
    if (!isOurs) {
        CloseHandle(file);
        *error = "hud-launcher.exe is from another cs-demo-ui version. Unzip cs-demo-ui again.";
        return false;
    }

    SECURITY_ATTRIBUTES inherit = {sizeof(inherit), nullptr, TRUE};
    HANDLE outRead = nullptr, outWrite = nullptr, inRead = nullptr, inWrite = nullptr;
    if (!CreatePipe(&outRead, &outWrite, &inherit, 0) || !CreatePipe(&inRead, &inWrite, &inherit, 0)) {
        CloseHandle(file);
        *error = "can't start hud-launcher.exe: " + ErrorText(GetLastError());
        return false;
    }
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);

    HANDLE handles[2] = {outWrite, inRead};
    SIZE_T listSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &listSize);
    std::vector<char> list(listSize);
    auto* attributes = (LPPROC_THREAD_ATTRIBUTE_LIST)list.data();
    STARTUPINFOEXW startup = {};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = inRead;
    startup.StartupInfo.hStdOutput = outWrite;
    startup.StartupInfo.hStdError = outWrite;
    bool isListed = InitializeProcThreadAttributeList(attributes, 1, 0, &listSize) &&
                    UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles,
                                              sizeof(handles), nullptr, nullptr);
    startup.lpAttributeList = isListed ? attributes : nullptr;

    std::wstring commandLine = QuoteArgument(exe, true) + L" " + arguments;
    std::vector<wchar_t> buffer(commandLine.begin(), commandLine.end());
    buffer.push_back(L'\0');
    PROCESS_INFORMATION process = {};
    BOOL isStarted = CreateProcessW(exe.c_str(), buffer.data(), nullptr, nullptr, TRUE,
                                    CREATE_NO_WINDOW | (isListed ? EXTENDED_STARTUPINFO_PRESENT : 0), nullptr,
                                    folder.c_str(), &startup.StartupInfo, &process);
    DWORD startError = GetLastError();
    if (isListed) {
        DeleteProcThreadAttributeList(attributes);
    }
    CloseHandle(file);
    CloseHandle(outWrite);
    CloseHandle(inRead);
    if (!isStarted) {
        CloseHandle(outRead);
        CloseHandle(inWrite);
        *error = "can't start hud-launcher.exe: " + ErrorText(startError);
        return false;
    }
    CloseHandle(process.hThread);
    g_process = process.hProcess;
    g_input = inWrite;
    g_job = job;
    g_jobLines.clear();
    EnterCriticalSection(&g_linesLock);
    g_lines.clear();
    g_hasOutputEnded = false;
    LeaveCriticalSection(&g_linesLock);
    g_reader = CreateThread(nullptr, 0, ReadOutput, outRead, 0, nullptr);
    if (g_reader == nullptr) {
        CloseHandle(outRead);
    }
    return true;
}

static void SendCommand(const char* command) {
    if (g_input == nullptr) {
        return;
    }
    std::string line = std::string(command) + "\n";
    DWORD written = 0;
    WriteFile(g_input, line.data(), (DWORD)line.size(), &written, nullptr);
}

static std::wstring RecentPath() { return g_dataFolder + L"\\recent.txt"; }
static std::wstring WindowIniPath() { return g_dataFolder + L"\\window.ini"; }

static void SaveText(const std::wstring& path, const std::string& text) {
    std::string error;
    if (CreateFolderTree(g_dataFolder, &error)) {
        WriteFileAtomic(path, path + L".tmp", text, &error);
    }
}

static std::string ReadStart(const std::wstring& path, size_t bytes) {
    std::string start(bytes, '\0');
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD read = 0;
    if (file == INVALID_HANDLE_VALUE || !ReadFile(file, start.data(), (DWORD)bytes, &read, nullptr)) {
        read = 0;
    }
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
    start.resize(read);
    return start;
}

static std::string FileName(const std::wstring& path) { return Narrow(path.substr(path.find_last_of(L"\\/") + 1)); }

static std::string DayOf(uint64_t fileTime) {
    FILETIME utc = {(DWORD)fileTime, (DWORD)(fileTime >> 32)};
    FILETIME local;
    SYSTEMTIME day, today;
    if (!FileTimeToLocalFileTime(&utc, &local) || !FileTimeToSystemTime(&local, &day)) {
        return "";
    }
    GetLocalTime(&today);
    if (day.wYear == today.wYear && day.wMonth == today.wMonth && day.wDay == today.wDay) {
        return "today";
    }
    static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                              "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    std::string text = std::to_string(day.wDay) + " " + kMonths[(day.wMonth + 11) % 12];
    if (day.wYear != today.wYear) {
        text += " " + std::to_string(day.wYear);
    }
    return text;
}

static void RefreshRecent() {
    g_ui.recent.clear();
    g_recentShown.clear();
    for (const std::wstring& demo : g_recent) {
        uint64_t size = 0, time = 0;
        if (!FileSizeAndTime(demo, &size, &time)) {
            continue;
        }
        std::string map = MapDisplayName(DemoMapName(ReadStart(demo, kDemoMapBytes)));
        std::string day = DayOf(time);
        g_ui.recent.push_back({FileName(demo), map.empty() ? day : map + "  \xC2\xB7  " + day});
        g_recentShown.push_back(demo);
    }
}

static void Remember(const std::wstring& demo) {
    AddRecent(&g_recent, demo);
    SaveText(RecentPath(), FormatRecent(g_recent));
    RefreshRecent();
}

// Text that isn't a setting, e.g. a SteamID64 half typed, stays as it is: hud-launcher refuses it and says why.
static std::string FollowText() {
    FollowSetting follow = {g_ui.follow, 0};
    std::string error;
    if (g_ui.follow == FollowMode::Player && !ParseFollow(g_ui.player, &follow, &error)) {
        return g_ui.player;
    }
    return FormatFollow(follow);
}

static void SaveFollow() { SaveText(WindowIniPath(), "player = " + FollowText() + "\n"); }

static void LoadFollow() {
    std::string text, error;
    LauncherConfig config;
    if (ReadFileBytes(WindowIniPath(), &text, &error)) {
        config = ParseLauncherConfig(text);
    } else if (ReadFileBytes(ExecutableFolder() + L"\\hud-launcher.ini", &text, &error)) {
        config = ParseLauncherConfig(text);
    }
    FollowSetting follow;
    bool isSetting = ParseFollow(config.player, &follow, &error);
    g_ui.follow = isSetting ? follow.mode : FollowMode::Player;
    if (g_ui.follow == FollowMode::Player) {
        strncpy_s(g_ui.player, (isSetting ? FormatFollow(follow) : config.player).c_str(), _TRUNCATE);
    }
}

static void RefreshChecks() {
    WindowChecks checks;
    checks.isKnown = true;
    checks.isSteamRunning = !FindProcesses({L"steam.exe", L"steamchina.exe"}).empty();
    checks.isCs2Running = !FindProcesses({L"cs2.exe"}).empty();
    if (checks.isSteamRunning != g_ui.checks.isSteamRunning || checks.isCs2Running != g_ui.checks.isCs2Running ||
        !g_ui.checks.isKnown) {
        g_framesLeft = 3;
        g_settleFrames = 0;
    }
    g_ui.checks = checks;
}

static std::wstring DevArguments() {
    wchar_t value[1024];
    DWORD length = GetEnvironmentVariableW(L"HUD_DEV_LAUNCHER_ARGS", value, 1024);
    return length > 0 && length < 1024 ? L" " + std::wstring(value, length) : std::wstring();
}

static void StartJob(Job job, const std::wstring& arguments) {
    g_ui.isCleanup = job == Job::Cleanup;
    g_ui.isBeforeGame = job == Job::Results;
    g_ui.isDetailsOpen = false;
    g_ui.about.clear();
    g_ui.note.clear();
    g_ui.hasKillSheet = false;
    g_isCancelled = false;
    g_session = SessionView();
    g_ui.session = &g_session;
    g_ui.phase = WindowPhase::Busy;
    std::string error;
    if (!StartChild(job, arguments, &error)) {
        g_session.Apply({kEventRefused, error});
        g_session.Finish(1);
        g_ui.phase = WindowPhase::Done;
    }
}

// Plays g_demo; shotTick >= 0 starts the game on that shot.
static void StartSession(int shotTick) {
    if (IsChildRunning()) {
        return;
    }
    std::wstring shot = shotTick >= 0 ? L" --shot " + std::to_wstring(shotTick) : L"";
    StartJob(Job::Session, L"--events --wait --player " + QuoteArgument(Widen(FollowText())) + shot + L" " +
                               QuoteArgument(g_demo, true) + DevArguments());
}

// Reads the demo and shows its results; the game waits for a click. A CS:GO demo has none, so it plays at once.
static void OpenDemo(const std::wstring& demo) {
    if (IsChildRunning()) {
        return;
    }
    g_demo = demo;
    Remember(demo);
    std::string start = ReadStart(demo, kDemoMapBytes > kDemoHeaderBytes ? kDemoMapBytes : kDemoHeaderBytes);
    g_ui.game = DemoGameOf(start) == DemoGame::Csgo ? "CS:GO" : "CS2";
    g_ui.mapName = MapDisplayName(DemoMapName(start));
    g_ui.demoName = FileName(demo);
    g_results = SessionView();
    g_ui.results = nullptr;
    if (g_ui.game != "CS2") {
        StartSession(-1);
        return;
    }
    StartJob(Job::Results,
             L"--events --results --player " + QuoteArgument(Widen(FollowText())) + L" " + QuoteArgument(demo, true));
}

static void StartCleanup() {
    if (IsChildRunning()) {
        return;
    }
    g_ui.mapName.clear();
    g_ui.results = nullptr;
    StartJob(Job::Cleanup, L"--events --restore" + DevArguments());
}

static void StartTool(Job job, const std::wstring& arguments) {
    if (IsChildRunning()) {
        return;
    }
    std::string error;
    if (!StartChild(job, arguments, &error)) {
        g_ui.note = error;
    }
}

static void BackToReady();

static void OnChildEnded() {
    WaitForSingleObject(g_process, 5000);
    DWORD code = 1;
    GetExitCodeProcess(g_process, &code);
    CloseHandle(g_process);
    g_process = nullptr;
    if (g_input != nullptr) {
        CloseHandle(g_input);
        g_input = nullptr;
    }
    if (g_reader != nullptr) {
        CloseHandle(g_reader);
        g_reader = nullptr;
    }
    Job job = g_job;
    g_job = Job::None;
    switch (job) {
        case Job::Results:
            if (!g_pendingDemo.empty()) {
                std::wstring demo = g_pendingDemo;
                g_pendingDemo.clear();
                OpenDemo(demo);
                break;
            }
            if (g_isCancelled) {
                BackToReady();
                break;
            }
            g_session.Finish((int)code);
            g_results = g_session;
            g_ui.results = &g_results;
            g_ui.phase = WindowPhase::Done;
            g_ui.hasKillSheet = FileExists(KillSheetPathFor(g_demo));
            if (!kWaitsForWatch && code == 0) {
                StartSession(-1);
            }
            break;
        case Job::Session:
        case Job::Cleanup: {
            g_session.Finish((int)code);
            g_ui.phase = WindowPhase::Done;
            g_ui.hasKillSheet = job == Job::Session && FileExists(KillSheetPathFor(g_demo));
            if (GetForegroundWindow() != g_window) {
                FLASHWINFO flash = {sizeof(flash), g_window, FLASHW_TRAY | FLASHW_TIMERNOFG, 0, 0};
                FlashWindowEx(&flash);
            }
            break;
        }
        case Job::Settings:
            g_ui.note = g_jobLines.empty() ? "" : ParseEventLine(g_jobLines.back()).text;
            if (code == 0) {
                g_ui.note.clear();
            }
            break;
        case Job::About: {
            std::string about;
            for (size_t i = 0; i < g_jobLines.size(); i++) {
                about += ParseEventLine(g_jobLines[i]).text + "\n";
                if (i == 0) {
                    about += "cs-demo-ui.exe runs hud-launcher.exe with SHA-256 " HUD_LAUNCHER_SHA256 "\n";
                }
            }
            g_ui.about = about;
            break;
        }
        case Job::None:
            break;
    }
    RefreshChecks();
}

static void OnLines() {
    std::vector<std::string> lines;
    bool hasEnded = false;
    EnterCriticalSection(&g_linesLock);
    lines.swap(g_lines);
    hasEnded = g_hasOutputEnded;
    g_hasOutputEnded = false;
    LeaveCriticalSection(&g_linesLock);
    for (const std::string& line : lines) {
        g_jobLines.push_back(line);
        if (g_job == Job::Results || g_job == Job::Session || g_job == Job::Cleanup) {
            g_session.Apply(ParseEventLine(line));
        }
    }
    if (hasEnded && IsChildRunning()) {
        OnChildEnded();
    }
}

static bool PickDemo(std::wstring* path) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        return false;
    }
    COMDLG_FILTERSPEC types[] = {{L"Demos", L"*.dem"}, {L"All files", L"*.*"}};
    dialog->SetFileTypes(2, types);
    dialog->SetTitle(L"Open a demo");
    if (!g_recent.empty()) {
        std::wstring folder = g_recent[0].substr(0, g_recent[0].find_last_of(L"\\/"));
        IShellItem* item = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&item)))) {
            dialog->SetFolder(item);
            item->Release();
        }
    }
    bool isPicked = false;
    IShellItem* result = nullptr;
    if (SUCCEEDED(dialog->Show(g_window)) && SUCCEEDED(dialog->GetResult(&result))) {
        PWSTR name = nullptr;
        if (SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH, &name))) {
            *path = name;
            CoTaskMemFree(name);
            isPicked = true;
        }
        result->Release();
    }
    dialog->Release();
    return isPicked;
}

static void OpenPath(const std::wstring& path) {
    ShellExecuteW(g_window, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static void CopyLog() {
    std::string text;
    for (const std::string& line : g_session.log) {
        text += line + "\r\n";
    }
    std::wstring wide = Widen(text);
    if (!OpenClipboard(g_window)) {
        return;
    }
    EmptyClipboard();
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (wide.size() + 1) * sizeof(wchar_t));
    if (memory != nullptr) {
        void* data = GlobalLock(memory);
        if (data != nullptr) {
            memcpy(data, wide.c_str(), (wide.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(memory);
            if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) {
                GlobalFree(memory);
            }
        } else {
            GlobalFree(memory);
        }
    }
    CloseClipboard();
}

static std::wstring RecordingsFolder() {
    std::string text, error;
    if (ReadFileBytes(ExecutableFolder() + L"\\hud-launcher.ini", &text, &error)) {
        LauncherConfig config = ParseLauncherConfig(text);
        if (!config.recordings.empty()) {
            return FullPath(Widen(config.recordings));
        }
    }
    return VideosFolder() + L"\\cs-demo-ui";
}

static BOOL CALLBACK ShowIfGame(HWND window, LPARAM parameter) {
    const std::vector<DWORD>* games = (const std::vector<DWORD>*)parameter;
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER) != nullptr ||
        std::find(games->begin(), games->end(), process) == games->end()) {
        return TRUE;
    }
    if (IsIconic(window)) {
        ShowWindow(window, SW_RESTORE);
    }
    SetForegroundWindow(window);
    return FALSE;
}

static void ShowGame() {
    std::vector<DWORD> games;
    for (const ProcessInfo& process : FindProcesses({L"cs2.exe"})) {
        games.push_back(process.pid);
    }
    if (!games.empty()) {
        EnumWindows(ShowIfGame, (LPARAM)&games);
    }
}

// In the game that's running the click jumps there; with no game, it starts one on the shot.
static void WatchShot(int index) {
    const SessionView& results = g_ui.results != nullptr ? g_results : g_session;
    if (index < 0 || index >= (int)results.shots.size()) {
        return;
    }
    int tick = results.shots[(size_t)index].fileTick;
    if (g_job == Job::Session && CanJumpInGame(g_session)) {
        SendCommand((std::string(kCommandShot) + " " + std::to_string(tick)).c_str());
        ShowGame();
    } else if (!IsChildRunning()) {
        StartSession(tick);
    }
}

static void BackToReady() {
    g_ui.results = nullptr;
    g_ui.isBeforeGame = false;
    g_ui.phase = WindowPhase::Ready;
    g_ui.note = IsCurrentProcessElevated() ? kElevatedNote : "";
    g_ui.session = nullptr;
    g_ui.isDetailsOpen = false;
    RefreshRecent();
    RefreshChecks();
}

static void Do(const UiResult& result) {
    switch (result.action) {
        case UiAction::OpenDemo: {
            std::wstring path;
            if (PickDemo(&path)) {
                OpenDemo(path);
            }
            break;
        }
        case UiAction::PlayRecent:
            if (result.index >= 0 && result.index < (int)g_recentShown.size()) {
                OpenDemo(g_recentShown[result.index]);
            }
            break;
        case UiAction::PlayAgain:
            StartSession(-1);
            break;
        case UiAction::WatchShot:
            WatchShot(result.index);
            break;
        case UiAction::Back:
            BackToReady();
            break;
        case UiAction::RetryCleanup:
        case UiAction::CleanUp:
            StartCleanup();
            break;
        case UiAction::Cancel:
            g_isCancelled = g_job == Job::Results;
            SendCommand(kCommandStop);
            break;
        case UiAction::AnswerYes:
            SendCommand(kCommandYes);
            g_session.question.clear();
            break;
        case UiAction::AnswerNo:
            SendCommand(kCommandNo);
            g_session.question.clear();
            break;
        case UiAction::FollowChanged:
            SaveFollow();
            break;
        case UiAction::PanelSettings:
            StartTool(Job::Settings, L"--events --settings" + DevArguments());
            break;
        case UiAction::OpenDataFolder: {
            std::string error;
            CreateFolderTree(g_dataFolder, &error);
            OpenPath(g_dataFolder);
            break;
        }
        case UiAction::About:
            StartTool(Job::About, L"--version");
            break;
        case UiAction::OpenKillSheet:
            OpenPath(KillSheetPathFor(g_demo));
            break;
        case UiAction::OpenRecordings:
            OpenPath(RecordingsFolder());
            break;
        case UiAction::CopyLog:
            CopyLog();
            break;
        case UiAction::None:
            break;
    }
}

static void OnDemoGiven(const std::wstring& path) {
    if (path.empty()) {
        return;
    }
    if (g_job == Job::Results) {
        // Nothing runs yet: the demo being read gives way.
        g_pendingDemo = FullPath(path);
        SendCommand(kCommandStop);
        return;
    }
    if (IsChildRunning()) {
        Remember(FullPath(path));
        g_ui.note = "One demo at a time: " + FileName(FullPath(path)) + " waits in Recent.";
        return;
    }
    OpenDemo(FullPath(path));
}

static float WindowScale() { return (float)GetDpiForWindow(g_window) / 96.f; }

static void FitWindow(float scale) {
    RECT rect = {0, 0, (LONG)(kWindowWidthDips * scale), (LONG)(kWindowHeightDips * scale)};
    DWORD style = (DWORD)GetWindowLongW(g_window, GWL_STYLE);
    AdjustWindowRectExForDpi(&rect, style, FALSE, 0, GetDpiForWindow(g_window));
    SetWindowPos(g_window, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message != WM_TIMER) {
        g_framesLeft = 3;
        g_settleFrames = 0;
    }
    if (ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam)) {
        return 1;
    }
    switch (message) {
        case kMessageLines:
            OnLines();
            return 0;
        case WM_TIMER:
            if (wParam == kChecksTimer && g_ui.phase == WindowPhase::Ready && !IsChildRunning()) {
                RefreshChecks();
            }
            return 0;
        case WM_SIZE:
            g_isMinimized = wParam == SIZE_MINIMIZED;
            if (!g_isMinimized && g_swapChain != nullptr) {
                if (g_target != nullptr) {
                    g_target->Release();
                    g_target = nullptr;
                }
                g_swapChain->ResizeBuffers(0, LOWORD(lParam), HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
                CreateTarget();
            }
            return 0;
        case WM_DPICHANGED: {
            const RECT* suggested = (const RECT*)lParam;
            SetWindowPos(window, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            SetUpWindowStyle((float)HIWORD(wParam) / 96.f);
            return 0;
        }
        case WM_DROPFILES: {
            HDROP drop = (HDROP)wParam;
            UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            std::vector<std::wstring> paths;
            for (UINT i = 0; i < count; i++) {
                std::vector<wchar_t> name(DragQueryFileW(drop, i, nullptr, 0) + 1);
                DragQueryFileW(drop, i, name.data(), (UINT)name.size());
                paths.push_back(name.data());
            }
            DragFinish(drop);
            for (size_t i = paths.size(); i-- > 1;) {
                AddRecent(&g_recent, FullPath(paths[i]));
            }
            if (!paths.empty()) {
                OnDemoGiven(paths[0]);
            }
            RefreshRecent();
            return 0;
        }
        case WM_COPYDATA: {
            const COPYDATASTRUCT* data = (const COPYDATASTRUCT*)lParam;
            std::wstring path((const wchar_t*)data->lpData, data->cbData / sizeof(wchar_t));
            if (IsIconic(window)) {
                ShowWindow(window, SW_RESTORE);
            }
            OnDemoGiven(path);
            return TRUE;
        }
        case WM_CLOSE:
            if (g_job == Job::Session || g_job == Job::Cleanup) {
                ShowWindow(window, SW_MINIMIZE);
                return 0;
            }
            SendCommand(kCommandStop);
            DestroyWindow(window);
            return 0;
        case WM_QUERYENDSESSION:
            return TRUE;
        case WM_ENDSESSION:
            if (wParam != FALSE && IsChildRunning()) {
                // Logoff or shutdown ends CS2 too: give the launcher time to take the line out of gameinfo.gi.
                ShutdownBlockReasonCreate(window, L"cs-demo-ui is removing its plugin from CS2.");
                SendCommand(kCommandStop);
                WaitForSingleObject(g_process, 8000);
                ShutdownBlockReasonDestroy(window);
            }
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(window, message, wParam, lParam);
    }
}

static void WriteDump() {
    static const char* const phases[] = {"ready", "busy", "done"};
    std::string items;
    for (const UiItem& item : g_drawn) {
        std::string text = item.text;
        std::replace(text.begin(), text.end(), '\t', ' ');
        std::replace(text.begin(), text.end(), '\n', ' ');
        char rect[96];
        sprintf_s(rect, "\t%.0f\t%.0f\t%.0f\t%.0f\t", item.x0, item.y0, item.x1, item.y1);
        items += item.kind + rect + text + "\n";
    }
    std::string mouse = "none";
    if (ImGui::IsMousePosValid()) {
        char where[64];
        sprintf_s(where, "%.0f %.0f", ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y);
        mouse = where;
    }
    items = "mouse\t0\t0\t0\t0\t" + mouse + "\n" + items;
    if (items == g_lastDump) {
        return;
    }
    char head[96];
    sprintf_s(head, "frame\t%u\t%llu\t%s\n", ++g_frame, GetTickCount64(), phases[(int)g_ui.phase]);
    std::string error;
    if (WriteFileAtomic(g_dumpPath, g_dumpPath + L".tmp", head + items, &error)) {
        g_lastDump = items;
    } else {
        g_framesLeft = g_framesLeft > 0 ? g_framesLeft : 1;
    }
}

static constexpr uint64_t kFnv1aOffsetBasis = 14695981039346656037ull;
static constexpr uint64_t kFnv1aPrime = 1099511628211ull;

static uint64_t DrawHash(const ImDrawData* data) {
    uint64_t hash = kFnv1aOffsetBasis;
    auto mix = [&hash](const void* bytes, size_t size) {
        const unsigned char* p = (const unsigned char*)bytes;
        for (size_t i = 0; i < size; i++) {
            hash = (hash ^ p[i]) * kFnv1aPrime;
        }
    };
    for (int n = 0; n < data->CmdListsCount; n++) {
        const ImDrawList* list = data->CmdLists[n];
        mix(list->VtxBuffer.Data, (size_t)list->VtxBuffer.Size * sizeof(ImDrawVert));
        mix(list->IdxBuffer.Data, (size_t)list->IdxBuffer.Size * sizeof(ImDrawIdx));
    }
    return hash;
}

static bool Render() {
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    g_ui.drawn = g_dumpPath.empty() ? nullptr : &g_drawn;
    UiResult result = DrawWindowUi(&g_ui);
    ImGui::Render();
    uint64_t hash = DrawHash(ImGui::GetDrawData());
    if (hash != g_lastDrawHash && g_settleFrames < 30) {
        g_framesLeft = g_framesLeft > 0 ? g_framesLeft : 1;
        g_settleFrames++;
    }
    g_lastDrawHash = hash;
    const float ground[4] = {14.f / 255.f, 16.f / 255.f, 19.f / 255.f, 1.f};
    g_context->OMSetRenderTargets(1, &g_target, nullptr);
    g_context->ClearRenderTargetView(g_target, ground);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    HRESULT presented = g_swapChain->Present(1, 0);
    if (!g_dumpPath.empty()) {
        WriteDump();
    }
    Do(result);
    return presented != DXGI_ERROR_DEVICE_REMOVED && presented != DXGI_ERROR_DEVICE_RESET;
}

static void WriteOut(const std::string& text) {
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD written = 0;
    if (output != nullptr && output != INVALID_HANDLE_VALUE) {
        WriteFile(output, text.data(), (DWORD)text.size(), &written, nullptr);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> demos;
    for (int i = 1; argv != nullptr && i < argc; i++) {
        std::wstring argument = argv[i];
        if (argument == L"--version") {
            WriteOut("cs-demo-ui " HUD_VERSION
                     "\ncs-demo-ui.exe runs hud-launcher.exe with SHA-256 " HUD_LAUNCHER_SHA256 "\n");
            return 0;
        }
        if (!argument.empty() && argument[0] != L'-') {
            demos.push_back(argument);
        }
    }
    if (argv != nullptr) {
        LocalFree(argv);
    }

    HANDLE single = CreateMutexW(nullptr, FALSE, L"Local\\cs-demo-ui-window");
    if (single != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(kClassName, nullptr);
        if (other != nullptr) {
            std::wstring path = demos.empty() ? L"" : FullPath(demos[0]);
            COPYDATASTRUCT data = {1, (DWORD)(path.size() * sizeof(wchar_t)), (void*)path.c_str()};
            SendMessageW(other, WM_COPYDATA, 0, (LPARAM)&data);
            SetForegroundWindow(other);
        }
        return 0;
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    InitializeCriticalSection(&g_linesLock);
    g_dataFolder = HudDataFolder();
    wchar_t dump[MAX_PATH];
    DWORD dumpLength = GetEnvironmentVariableW(L"HUD_DEV_WINDOW_DUMP", dump, MAX_PATH);
    if (dumpLength > 0 && dumpLength < MAX_PATH) {
        g_dumpPath = dump;
    }

    WNDCLASSEXW windowClass = {sizeof(windowClass)};
    windowClass.style = CS_CLASSDC;
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    windowClass.lpszClassName = kClassName;
    RegisterClassExW(&windowClass);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    g_window = CreateWindowExW(0, kClassName, L"cs-demo-ui", style, CW_USEDEFAULT, CW_USEDEFAULT, 600, 500, nullptr,
                               nullptr, instance, nullptr);
    if (g_window == nullptr) {
        return 1;
    }
    BOOL isDark = TRUE;
    DwmSetWindowAttribute(g_window, DWMWA_USE_IMMERSIVE_DARK_MODE, &isDark, sizeof(isDark));
    float scale = WindowScale();
    FitWindow(scale);
    DragAcceptFiles(g_window, TRUE);
    // Explorer runs unelevated: let its drops through if this window runs elevated anyway.
    ChangeWindowMessageFilterEx(g_window, WM_DROPFILES, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(g_window, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(g_window, kWmCopyGlobalData, MSGFLT_ALLOW, nullptr);
    if (!CreateDevice()) {
        MessageBoxW(g_window, L"Direct3D 11 isn't available.", L"cs-demo-ui", MB_ICONERROR);
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    SetUpWindowFonts();
    SetUpWindowStyle(scale);
    ImGui_ImplWin32_Init(g_window);
    ImGui_ImplDX11_Init(g_device, g_context);

    std::string recentText, error;
    if (ReadFileBytes(RecentPath(), &recentText, &error)) {
        g_recent = ParseRecent(recentText);
    }
    LoadFollow();
    RefreshRecent();
    RefreshChecks();
    if (IsCurrentProcessElevated()) {
        g_ui.note = kElevatedNote;
    }
    SetTimer(g_window, kChecksTimer, kChecksMilliseconds, nullptr);
    ShowWindow(g_window, show);
    UpdateWindow(g_window);
    for (size_t i = demos.size(); i-- > 1;) {
        AddRecent(&g_recent, FullPath(demos[i]));
    }
    if (!demos.empty()) {
        OnDemoGiven(demos[0]);
    }

    bool isRunning = true;
    while (isRunning) {
        bool isTyping = io.WantTextInput;
        DWORD timeout = g_framesLeft > 0 ? 0 : (isTyping ? 50 : INFINITE);
        MsgWaitForMultipleObjectsEx(0, nullptr, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                isRunning = false;
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (!isRunning || g_isMinimized || (g_framesLeft == 0 && !isTyping)) {
            continue;
        }
        g_framesLeft = g_framesLeft > 0 ? g_framesLeft - 1 : 0;
        if (!Render()) {
            ImGui_ImplDX11_Shutdown();
            ReleaseDevice();
            if (!CreateDevice()) {
                break;
            }
            ImGui_ImplDX11_Init(g_device, g_context);
            g_framesLeft = 3;
        }
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    ReleaseDevice();
    CoUninitialize();
    return 0;
}
