// hud-launcher: plays a CS2 demo with the cs-demo-ui HUD. The plugin is installed for that one session only, and
// everything it added is removed again when CS2 closes. See launcher/README.md.

#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "command_line.h"
#include "config.h"
#include "history_cache.h"
#include "plugin_hash.generated.h"
#include "session.h"
#include "vdf.h"
#include "win.h"

namespace {

HANDLE g_stopRequested = nullptr;  // Ctrl+C, or the console window closing
HANDLE g_finished = nullptr;       // clean-up after a stop request is done

void Say(const std::string& text) {
    printf("%s\n", text.c_str());
    fflush(stdout);
}

void PrintUsage() {
    Say("cs-demo-ui launcher: plays a CS2 demo with the HUD, then removes every trace of the plugin.\n"
        "\n"
        "  hud-launcher <demo.dem> [--game <CS2 folder>] [-- <CS2 launch options>]\n"
        "  hud-launcher --restore [--game <CS2 folder>]\n"
        "\n"
        "  <demo.dem>       The demo to play. You can also drag it onto hud-launcher.exe.\n"
        "  --game <folder>  The CS2 folder, the one holding game\\bin\\win64\\cs2.exe. Default: \"game\" in\n"
        "                   hud-launcher.ini next to the launcher, else the one Steam installed.\n"
        "  --restore        Only remove what an earlier session left behind, then exit.\n"
        "  --version        Print the SHA-256 of the server.dll and hud-history.exe this launcher accepts.\n"
        "  -- ...           More CS2 launch options, e.g. -- -sw -width 1280 -height 720\n"
        "\n"
        "Recordings made with startmovie are moved to Videos\\cs-demo-ui when CS2 closes (\"recordings\" in\n"
        "hud-launcher.ini sets another folder).\n"
        "\n"
        "Exit codes: 0 done and clean; 1 refused or failed before CS2 ran; 2 something is left to clean up.");
}

struct Options {
    std::wstring demo;
    std::wstring game;
    bool restore = false;
    bool help = false;
    bool version = false;
    std::vector<std::wstring> extra;
    std::string error;
};

Options ParseOptions(int argc, wchar_t** argv) {
    Options options;
    for (int i = 1; i < argc; i++) {
        std::wstring argument = argv[i];
        if (argument == L"--") {
            for (int j = i + 1; j < argc; j++) {
                options.extra.push_back(argv[j]);
            }
            break;
        }
        if (argument == L"--help" || argument == L"-h" || argument == L"/?") {
            options.help = true;
        } else if (argument == L"--version") {
            options.version = true;
        } else if (argument == L"--restore") {
            options.restore = true;
        } else if (argument == L"--game") {
            if (i + 1 >= argc) {
                options.error = "--game needs a folder";
                break;
            }
            options.game = argv[++i];
        } else if (argument.size() > 1 && argument[0] == L'-') {
            options.error = "unknown option " + Narrow(argument);
            break;
        } else if (options.demo.empty()) {
            options.demo = argument;
        } else {
            options.error = "more than one demo given";
            break;
        }
    }
    return options;
}

bool FindSteamFolder(std::wstring* steam) {
    std::wstring path;
    if (!ReadRegistryString(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", &path) &&
        !ReadRegistryString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath", &path)) {
        return false;
    }
    std::replace(path.begin(), path.end(), L'/', L'\\');
    *steam = FullPath(path);
    return true;
}

// The Steam library holding app 730, from steamapps\libraryfolders.vdf and that library's appmanifest_730.acf.
bool FindSteamCs2(std::wstring* root, std::string* error) {
    std::wstring steam;
    if (!FindSteamFolder(&steam)) {
        *error = "Steam isn't installed (no Steam folder in the registry). Use --game <CS2 folder>.";
        return false;
    }
    std::vector<std::wstring> libraries;
    std::string text, ignored;
    VdfNode folders;
    if (ReadFileBytes(steam + L"\\steamapps\\libraryfolders.vdf", &text, &ignored) &&
        ParseVdf(text, &folders, &ignored)) {
        for (const std::string& library : FindSteamLibraries(folders, "730")) {
            libraries.push_back(Widen(library));
        }
    }
    libraries.push_back(steam);  // Steam's own folder is always a library
    for (const std::wstring& library : libraries) {
        std::wstring installDir = L"Counter-Strike Global Offensive";
        VdfNode manifest;
        if (ReadFileBytes(library + L"\\steamapps\\appmanifest_730.acf", &text, &ignored) &&
            ParseVdf(text, &manifest, &ignored)) {
            const VdfNode* state = FindVdfChild(manifest, "AppState");
            const VdfNode* folder = state != nullptr ? FindVdfChild(*state, "installdir") : nullptr;
            if (folder != nullptr && !folder->isBlock && !folder->value.empty()) {
                installDir = Widen(folder->value);
            }
        }
        std::wstring candidate = FullPath(library + L"\\steamapps\\common\\" + installDir);
        if (FileExists(MakeGamePaths(candidate).exe)) {
            *root = candidate;
            return true;
        }
    }
    *error = "CS2 isn't installed in any Steam library. Use --game <CS2 folder>.";
    return false;
}

// hud-launcher.ini next to the launcher, empty when there is none.
std::map<std::string, std::string> ReadLauncherConfig() {
    std::string text, ignored;
    if (!ReadFileBytes(ExecutableFolder() + L"\\hud-launcher.ini", &text, &ignored)) {
        return {};
    }
    return ParseConfig(text);
}

// A setting from hud-launcher.ini, as a full path; empty when it isn't set.
std::wstring ConfigPath(const std::map<std::string, std::string>& config, const char* key) {
    auto value = config.find(key);
    return value != config.end() && !value->second.empty() ? FullPath(Widen(value->second)) : L"";
}

// Where CS2 is: --game, then hud-launcher.ini, then Steam's libraries.
bool FindGameRoot(const Options& options, std::wstring* root, std::string* source, std::string* error) {
    if (!options.game.empty()) {
        *root = FullPath(options.game);
        *source = "--game";
    } else {
        *root = ConfigPath(ReadLauncherConfig(), "game");
        if (!root->empty()) {
            *source = "hud-launcher.ini";
        }
        if (root->empty()) {
            if (!FindSteamCs2(root, error)) {
                return false;
            }
            *source = "Steam";
        }
    }
    if (!FileExists(MakeGamePaths(*root).exe)) {
        *error = "no game\\bin\\win64\\cs2.exe in " + Narrow(*root);
        return false;
    }
    return true;
}

std::vector<ProcessInfo> Cs2ProcessesFrom(const GamePaths& paths) {
    std::vector<ProcessInfo> found;
    for (const ProcessInfo& process : FindProcesses({L"cs2.exe"})) {
        // One we can't inspect counts as ours, to fail closed.
        if (process.imagePath.empty() || SamePath(process.imagePath, paths.exe)) {
            found.push_back(process);
        }
    }
    return found;
}

bool IsStopRequested() { return WaitForSingleObject(g_stopRequested, 0) == WAIT_OBJECT_0; }

bool Confirm(const std::string& question) {
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (GetFileType(input) != FILE_TYPE_CHAR || IsStopRequested()) {
        return false;  // nobody to ask
    }
    printf("%s [y/N] ", question.c_str());
    fflush(stdout);
    wchar_t answer[16] = {};
    DWORD read = 0;
    ReadConsoleW(input, answer, 15, &read, nullptr);
    return read > 0 && (answer[0] == L'y' || answer[0] == L'Y');
}

// Cleans the folder, waiting up to lockWaitSeconds for server.dll to be released, and offers to end a CS2 that hangs
// on to it. Returns the exit code: 0 clean, 2 not.
int Restore(const GamePaths& paths, const SessionEnv& env, int lockWaitSeconds) {
    CleanupResult result = CleanUpGameFolder(paths, env, lockWaitSeconds);
    if (result.dllLocked) {
        std::vector<ProcessInfo> hung = Cs2ProcessesFrom(paths);
        if (!hung.empty() && Confirm("CS2 (process " + std::to_string(hung[0].pid) +
                                     ") is still running and holds the plugin. End it?")) {
            for (const ProcessInfo& process : hung) {
                EndProcess(process.pid);
            }
            result = CleanUpGameFolder(paths, env, 10);
        }
    }
    if (result.clean) {
        Say("Clean: no cs-demo-ui files or lines are left in " + Narrow(paths.root) + ".");
        return 0;
    }
    Say("Not fully cleaned up: " + result.problem);
    Say("Close CS2, then run: hud-launcher --restore");
    return 2;
}

// Cleans the current folder and any folder an unfinished journal names. False if one of them stays dirty.
bool SweepLeftovers(const GamePaths& current, const SessionEnv& env) {
    std::vector<std::wstring> journaled = JournaledGameRoots(env);
    std::vector<std::wstring> roots = journaled;
    bool hasCurrent = false;
    for (const std::wstring& root : roots) {
        hasCurrent = hasCurrent || SamePath(root, current.root);
    }
    if (!hasCurrent) {
        roots.push_back(current.root);
    }
    bool ok = true;
    for (const std::wstring& root : roots) {
        GamePaths paths = MakeGamePaths(root);
        bool isJournaled = false;
        for (const std::wstring& journaledRoot : journaled) {
            isJournaled = isJournaled || SamePath(journaledRoot, root);
        }
        if (!isJournaled && !HasLeftovers(paths)) {
            continue;
        }
        Say("Cleaning up after an earlier session in " + Narrow(root) + ".");
        CleanupResult result = CleanUpGameFolder(paths, env, 10);
        if (result.clean) {
            Say("Clean.");
        } else {
            Say("Not clean: " + result.problem);
            ok = false;
        }
    }
    return ok;
}

// Refusals from the CSDM playback guide, checked before anything changes.
bool CheckCanStart(const GamePaths& paths, const std::wstring& demo, std::string* reason) {
    if (!FileExists(demo)) {
        *reason = "demo not found: " + Narrow(demo);
        return false;
    }
    if (demo.size() < 4 || CompareStringOrdinal(demo.c_str() + demo.size() - 4, 4, L".dem", 4, TRUE) != CSTR_EQUAL) {
        *reason = "not a .dem file: " + Narrow(demo);
        return false;
    }
    if (!IsBasicLatin(demo)) {
        *reason = "CS2 can't play demos from a path with non-ASCII characters: " + Narrow(demo) +
                  ". Move or rename it, e.g. to C:\\demos\\match.dem.";
        return false;
    }
    std::vector<ProcessInfo> steam = FindProcesses({L"steam.exe", L"steamchina.exe"});
    if (steam.empty()) {
        *reason = "Steam isn't running. Start Steam first.";
        return false;
    }
    for (const ProcessInfo& process : steam) {
        if (GetProcessElevation(process.pid) == Elevation::Yes) {
            *reason = "Steam is running as administrator. Restart Steam normally, then try again.";
            return false;
        }
    }
    std::vector<ProcessInfo> antiCheat = FindProcesses({L"faceitservice.exe", L"faceit.exe", L"eseaclient.exe"});
    if (!antiCheat.empty()) {
        *reason = Narrow(antiCheat[0].name) +
                  " is running. Close FACEIT or ESEA first: their anti-cheat blocks "
                  "CS2 plugins.";
        return false;
    }
    if (HasCsdmInstall(paths)) {
        *reason =
            "CS Demo Manager's plugin is installed in this CS2 folder (gameinfo.gi has a \"Game csgo/csdm\" "
            "line). Close CS2 from CS Demo Manager so it removes it, then try again.";
        return false;
    }
    return true;
}

// Starts cs2.exe directly, suspended, and lets it run only once its command line is confirmed to hold -insecure.
bool LaunchGame(const GamePaths& paths, const std::wstring& demo, const std::vector<std::wstring>& extra,
                PROCESS_INFORMATION* process, std::string* error) {
    std::wstring commandLine =
        QuoteArgument(paths.exe, true) + L" -insecure -novid +playdemo " + QuoteArgument(demo, true);
    for (const std::wstring& argument : extra) {
        commandLine += L" " + QuoteArgument(argument);
    }
    Say("Starting: " + Narrow(commandLine));
    std::vector<wchar_t> buffer(commandLine.begin(), commandLine.end());
    buffer.push_back(L'\0');
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    if (!CreateProcessW(paths.exe.c_str(), buffer.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr,
                        paths.binFolder.c_str(), &startup, process)) {
        *error = "can't start CS2: " + ErrorText(GetLastError());
        return false;
    }
    std::wstring actual;
    if (!GetProcessCommandLine(process->hProcess, &actual, error) || !HasArgument(actual, L"-insecure")) {
        TerminateProcess(process->hProcess, 1);
        WaitForSingleObject(process->hProcess, 10000);
        CloseHandle(process->hThread);
        CloseHandle(process->hProcess);
        if (error->empty()) {
            *error = "CS2's command line doesn't hold -insecure";
        }
        return false;
    }
    ResumeThread(process->hThread);
    CloseHandle(process->hThread);
    return true;
}

// The graph's history (docs/history.md): hud-history.exe, next to the launcher, reads the demo while CS2 starts and
// writes every player's state on every tick to a file the plugin reads (HUD_HISTORY_FILE). After a seek, the graph
// then shows the seconds before it. Without the tool the HUD works as before: after a seek, the graph shows only what
// was watched.
constexpr size_t kHistoryFilesKept = 5;

struct HistoryJob {
    HANDLE process = nullptr;
    std::wstring file;
    ULONGLONG started = 0;
};

bool ReadFileTimeAndSize(const std::wstring& path, uint64_t* size, uint64_t* lastWrite) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        return false;
    }
    *size = (uint64_t)data.nFileSizeHigh << 32 | data.nFileSizeLow;
    *lastWrite = (uint64_t)data.ftLastWriteTime.dwHighDateTime << 32 | data.ftLastWriteTime.dwLowDateTime;
    return true;
}

// Picks the demo's history file in %LOCALAPPDATA%\cs-demo-ui\history, names it to CS2 (it inherits HUD_HISTORY_FILE),
// and starts hud-history.exe on it unless an earlier session left it there. Older files go: the newest few stay. Like
// server.dll, hud-history.exe runs only if it's the one this launcher was built with (HUD_HISTORY_SHA256).
HistoryJob StartHistory(const std::wstring& demo, const std::wstring& localAppData) {
    HistoryJob job;
    std::wstring folder = ExecutableFolder();
    std::wstring tool = folder + L"\\hud-history.exe";
    if (!FileExists(tool)) {
        Say("hud-history.exe isn't next to hud-launcher.exe: after a seek, the graph shows only what was watched.");
        return job;
    }
    uint64_t size = 0;
    uint64_t lastWrite = 0;
    std::string error;
    std::wstring cache = localAppData + L"\\cs-demo-ui\\history";
    if (!ReadFileTimeAndSize(demo, &size, &lastWrite) || !CreateFolderTree(cache, &error)) {
        Say("No graph history this time: " + (error.empty() ? std::string("the demo can't be read") : error));
        return job;
    }
    std::wstring name = HistoryFileName(demo, size, lastWrite, HUD_HISTORY_SHA256);
    job.file = cache + L"\\" + name;

    std::vector<HistoryCacheEntry> entries;
    for (const std::wstring& entry : ListFolder(cache)) {
        uint64_t entrySize = 0;
        uint64_t entryTime = 0;
        if (ReadFileTimeAndSize(cache + L"\\" + entry, &entrySize, &entryTime)) {
            entries.push_back({entry, entryTime});
        }
    }
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    uint64_t nowTime = (uint64_t)now.dwHighDateTime << 32 | now.dwLowDateTime;
    for (const std::wstring& old : HistoryFilesToRemove(entries, kHistoryFilesKept, name, nowTime)) {
        DeleteFileW((cache + L"\\" + old).c_str());
    }

    SetEnvironmentVariableW(L"HUD_HISTORY_FILE", job.file.c_str());
    if (FileExists(job.file)) {
        Say("Graph history: " + Narrow(name) + ", read in an earlier session.");
        return job;
    }
    std::wstring commandLine =
        QuoteArgument(tool, true) + L" -demo " + QuoteArgument(demo, true) + L" -out " + QuoteArgument(job.file, true);
    PROCESS_INFORMATION process = {};
    // Below normal priority, so CS2 loads as fast as without it.
    if (!StartVerifiedProcess(tool, HUD_HISTORY_SHA256, commandLine, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
                              folder, &process, &error)) {
        SetEnvironmentVariableW(L"HUD_HISTORY_FILE", nullptr);
        Say("No graph history this time: " + error);
        return job;
    }
    CloseHandle(process.hThread);
    job.process = process.hProcess;
    job.started = GetTickCount64();
    Say("Reading the demo for the graph's history while CS2 starts (hud-history.exe).");
    return job;
}

// Says once the reading is done.
void CheckHistory(HistoryJob* job) {
    if (job->process == nullptr || WaitForSingleObject(job->process, 0) != WAIT_OBJECT_0) {
        return;
    }
    DWORD code = 1;
    GetExitCodeProcess(job->process, &code);
    CloseHandle(job->process);
    job->process = nullptr;
    int seconds = (int)((GetTickCount64() - job->started + 500) / 1000);
    if (code == 0 && FileExists(job->file)) {
        Say("Graph history ready after " + std::to_string(seconds) + " s: a seek now shows the seconds before it.");
    } else {
        Say("hud-history.exe couldn't read the demo (exit code " + std::to_string(code) +
            "): after a seek, the graph shows only what was watched.");
    }
}

// Ends a reading still going when CS2 closes; its unfinished file goes.
void StopHistory(HistoryJob* job) {
    if (job->process == nullptr) {
        return;
    }
    TerminateProcess(job->process, 1);
    WaitForSingleObject(job->process, 5000);
    CloseHandle(job->process);
    job->process = nullptr;
    DeleteFileW((job->file + L".partial").c_str());
}

enum class WatchEnd { Exited, Stopped, NotInsecure };

// Waits until no cs2.exe from this folder runs any more. One started without -insecure (a relaunch through Steam,
// say) is ended, and so is the session.
WatchEnd WatchGame(const GamePaths& paths, HANDLE child, DWORD childPid, HistoryJob* history) {
    std::vector<DWORD> checked = {childPid};
    ULONGLONG quietSince = 0;
    while (true) {
        HANDLE handles[2] = {g_stopRequested, child};
        DWORD wait = WaitForMultipleObjects(child != nullptr ? 2 : 1, handles, FALSE, 1000);
        CheckHistory(history);
        if (wait == WAIT_OBJECT_0) {
            if (child != nullptr) {
                CloseHandle(child);
            }
            return WatchEnd::Stopped;
        }
        if (child != nullptr && wait == WAIT_OBJECT_0 + 1) {
            CloseHandle(child);
            child = nullptr;
        }
        std::vector<ProcessInfo> running = Cs2ProcessesFrom(paths);
        for (const ProcessInfo& process : running) {
            if (std::find(checked.begin(), checked.end(), process.pid) != checked.end()) {
                continue;
            }
            std::wstring commandLine;
            std::string error;
            if (!GetProcessCommandLineById(process.pid, &commandLine, &error) ||
                !HasArgument(commandLine, L"-insecure")) {
                Say("CS2 (process " + std::to_string(process.pid) + ") runs without -insecure; ending it.");
                for (const ProcessInfo& other : running) {
                    EndProcess(other.pid);
                }
                if (child != nullptr) {
                    CloseHandle(child);
                }
                return WatchEnd::NotInsecure;
            }
            checked.push_back(process.pid);
        }
        // Done once nothing from this folder has run for 3 s, in case the game restarts itself.
        if (child == nullptr && running.empty()) {
            if (quietSince == 0) {
                quietSince = GetTickCount64();
            } else if (GetTickCount64() - quietSince >= 3000) {
                return WatchEnd::Exited;
            }
        } else {
            quietSince = 0;
        }
    }
}

int Run(int argc, wchar_t** argv) {
    Options options = ParseOptions(argc, argv);
    if (!options.error.empty()) {
        Say("Error: " + options.error + "\n");
        PrintUsage();
        return 1;
    }
    if (options.help || (options.demo.empty() && !options.restore && !options.version)) {
        PrintUsage();
        return options.help ? 0 : 1;
    }
    if (options.version) {
        Say("cs-demo-ui " HUD_VERSION);
        Say(std::string("hud-launcher accepts server.dll with SHA-256 ") + HUD_PLUGIN_SHA256);
        Say(std::string("hud-launcher runs hud-history.exe with SHA-256 ") + HUD_HISTORY_SHA256);
        return 0;
    }
    Say("cs-demo-ui " HUD_VERSION);
    if (IsCurrentProcessElevated()) {
        Say("Error: don't run hud-launcher as administrator. Start it normally.");
        return 1;
    }

    std::wstring localAppData = GetEnv(L"LOCALAPPDATA");
    if (localAppData.empty()) {
        Say("Error: LOCALAPPDATA isn't set.");
        return 1;
    }
    SessionEnv env;
    env.journalFolder = localAppData + L"\\cs-demo-ui\\sessions";
    env.recordingsFolder = ConfigPath(ReadLauncherConfig(), "recordings");
    if (env.recordingsFolder.empty()) {
        env.recordingsFolder = VideosFolder() + L"\\cs-demo-ui";
    }
    env.say = Say;

    std::wstring root;
    std::string source, error;
    if (!FindGameRoot(options, &root, &source, &error)) {
        Say("Error: " + error);
        return 1;
    }
    GamePaths paths = MakeGamePaths(root);
    Say("CS2: " + Narrow(paths.root) + " (from " + source + ")");

    std::vector<ProcessInfo> running = FindProcesses({L"cs2.exe"});
    if (!running.empty()) {
        Say("Error: CS2 is already running (process " + std::to_string(running[0].pid) + "). Close it first.");
        return 1;
    }
    if (!SweepLeftovers(paths, env)) {
        Say("Fix the problem above, then run: hud-launcher --restore");
        return 2;
    }
    if (options.restore) {
        Say("Clean: no cs-demo-ui files or lines are left in " + Narrow(paths.root) + ".");
        return 0;
    }

    std::wstring demo = FullPath(options.demo);
    std::string reason;
    if (!CheckCanStart(paths, demo, &reason)) {
        Say("Not starting: " + reason);
        return 1;
    }
    std::wstring pluginSource = ExecutableFolder() + L"\\server.dll";
    if (!FileExists(pluginSource)) {
        Say("Error: server.dll isn't next to hud-launcher.exe (" + Narrow(pluginSource) + ").");
        return 1;
    }

    InstalledSession session;
    if (!InstallSession(paths, pluginSource, HUD_PLUGIN_SHA256, env, &session, &error)) {
        Say("Error: " + error);
        Restore(paths, env, 10);
        return 1;
    }
    Say("Installed the plugin for this session (" + session.id + ").");
    if (IsStopRequested()) {
        Say("Stopped before CS2 started.");
        Restore(paths, env, 10);
        return 1;
    }

    HistoryJob history = StartHistory(demo, localAppData);
    PROCESS_INFORMATION process = {};
    if (!LaunchGame(paths, demo, options.extra, &process, &error)) {
        Say("Error: " + error);
        StopHistory(&history);
        Restore(paths, env, 10);
        return 1;
    }
    Say("CS2 is running (process " + std::to_string(process.dwProcessId) +
        "). Keep this window open: it removes the plugin when CS2 closes.");

    WatchEnd end = WatchGame(paths, process.hProcess, process.dwProcessId, &history);
    StopHistory(&history);
    if (end == WatchEnd::Stopped) {
        Say("Stopping. CS2 keeps running.");
        CleanupResult result = CleanUpGameFolder(paths, env, 0);
        if (!result.clean) {
            Say("The plugin folder stays until CS2 closes. It's removed the next time hud-launcher starts, or run: "
                "hud-launcher --restore");
        }
        return result.clean ? 0 : 2;
    }
    Say(end == WatchEnd::Exited ? "CS2 closed. Cleaning up." : "Cleaning up.");
    int code = Restore(paths, env, 60);
    return end == WatchEnd::NotInsecure ? std::max(code, 1) : code;
}

BOOL WINAPI OnConsoleEvent(DWORD type) {
    SetEvent(g_stopRequested);
    if (type == CTRL_CLOSE_EVENT || type == CTRL_LOGOFF_EVENT || type == CTRL_SHUTDOWN_EVENT) {
        // Windows ends the process when this returns: give the main thread a moment to clean up.
        WaitForSingleObject(g_finished, 4000);
    }
    return TRUE;
}

// Keeps a window opened by double-click or drag-and-drop on screen until the messages have been read.
void PauseIfOwnConsole() {
    DWORD processes[2] = {};
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (GetConsoleProcessList(processes, 2) != 1 || GetFileType(input) != FILE_TYPE_CHAR || IsStopRequested()) {
        return;
    }
    printf("\nPress Enter to close this window.");
    fflush(stdout);
    wchar_t buffer[8] = {};
    DWORD read = 0;
    ReadConsoleW(input, buffer, 7, &read, nullptr);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    g_stopRequested = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_finished = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    SetConsoleCtrlHandler(OnConsoleEvent, TRUE);
    int code = Run(argc, argv);
    SetEvent(g_finished);
    PauseIfOwnConsole();
    return code;
}
