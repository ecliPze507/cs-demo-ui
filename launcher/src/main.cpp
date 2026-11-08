// hud-launcher: plays a CS2 demo with the cs-demo-ui HUD. The plugin is installed for that one session only, and
// everything it added is removed again when CS2 closes. See launcher/README.md.

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "command_line.h"
#include "config.h"
#include "history_cache.h"
#include "hud_contract.h"
#include "hud_history_file.h"
#include "hud_kill_sheet.h"
#include "hud_shot_index.h"
#include "kill_sheet.h"
#include "player.h"
#include "plugin_hash.generated.h"
#include "session.h"
#include "status.h"
#include "summary.h"
#include "vdf.h"
#include "win.h"
#include "xlsx.h"

namespace {

HANDLE g_stopRequested = nullptr;  // Ctrl+C, or the console window closing
HANDLE g_finished = nullptr;       // clean-up after a stop request is done

// How long clean-up waits for server.dll to be let go of: once CS2 has closed, and otherwise.
constexpr int kLockWaitAfterCs2Seconds = 60;
constexpr int kLockWaitSeconds = 10;

void Say(const std::string& text) {
    printf("%s\n", text.c_str());
    fflush(stdout);
}

void PrintUsage() {
    Say("cs-demo-ui launcher: plays a CS2 demo with the HUD, then removes every trace of the plugin.\n"
        "\n"
        "  hud-launcher <demo.dem> [--game <CS2 folder>] [--player auto|off|<SteamID64>] [-- <CS2 launch options>]\n"
        "  hud-launcher --restore [--game <CS2 folder>]\n"
        "  hud-launcher --settings [--game <CS2 folder>]\n"
        "  hud-launcher --sheet <demo.dem> [<more.dem> ...]\n"
        "\n"
        "  <demo.dem>       The demo to play. You can also drag it onto hud-launcher.exe.\n"
        "  --game <folder>  The CS2 folder, the one holding game\\bin\\win64\\cs2.exe. Default: \"game\" in\n"
        "                   hud-launcher.ini next to the launcher, else the one Steam installed.\n"
        "  --player <who>   The player the camera follows: auto (the Steam account signed in, the default), off,\n"
        "                   or a SteamID64. Default: \"player\" in hud-launcher.ini, else auto.\n"
        "  --restore        Only remove what an earlier session left behind, then exit.\n"
        "  --settings       Open the panel's settings file (csdm_settings.json) in Notepad. CS2 must be closed.\n"
        "  --sheet          Write each demo's kill sheet (<demo>.kills.xlsx, next to it) without starting CS2.\n"
        "  --version        Print the SHA-256 of the server.dll and hud-history.exe this launcher accepts.\n"
        "  -- ...           More CS2 launch options, e.g. -- -sw -width 1280 -height 720. With hud-history.exe\n"
        "                   the launcher adds +cl_demo_predict 2 (TrueView, the player's own view);\n"
        "                   -- +cl_demo_predict 0 turns it off.\n"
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
    bool settings = false;
    bool sheet = false;
    std::vector<std::wstring> moreDemos;  // after the first, with --sheet
    bool hasPlayer = false;
    std::string player;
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
        } else if (argument == L"--settings") {
            options.settings = true;
        } else if (argument == L"--sheet") {
            options.sheet = true;
        } else if (argument == L"--player") {
            if (i + 1 >= argc) {
                options.error = "--player needs auto, off or a SteamID64";
                break;
            }
            options.hasPlayer = true;
            options.player = Narrow(argv[++i]);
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
            options.moreDemos.push_back(argument);
        }
    }
    if (options.error.empty() && !options.sheet && !options.moreDemos.empty()) {
        options.error = "more than one demo given";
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

LauncherConfig ReadLauncherConfig() {
    std::string text, ignored;
    if (!ReadFileBytes(ExecutableFolder() + L"\\hud-launcher.ini", &text, &ignored)) {
        return {};
    }
    return ParseLauncherConfig(text);
}

std::wstring ConfigPath(const std::string& value) { return value.empty() ? L"" : FullPath(Widen(value)); }

// Where CS2 is: --game, then hud-launcher.ini, then Steam's libraries.
bool FindGameRoot(const Options& options, const LauncherConfig& config, std::wstring* root, std::string* source,
                  std::string* error) {
    if (!options.game.empty()) {
        *root = FullPath(options.game);
        *source = "--game";
    } else if (!config.game.empty()) {
        *root = ConfigPath(config.game);
        *source = "hud-launcher.ini";
    } else {
        if (!FindSteamCs2(root, error)) {
            return false;
        }
        *source = "Steam";
    }
    if (!FileExists(MakeGamePaths(*root).exe)) {
        *error = "no game\\bin\\win64\\cs2.exe in " + Narrow(*root);
        return false;
    }
    return true;
}

std::vector<ProcessInfo> RunningCs2() { return FindProcesses({L"cs2.exe"}); }

// One we can't inspect counts as this folder's, to fail closed.
std::vector<ProcessInfo> RunningCs2From(const GamePaths& paths) {
    std::vector<ProcessInfo> found;
    for (const ProcessInfo& process : RunningCs2()) {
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

void SayClean(const GamePaths& paths) {
    Say("Clean: no cs-demo-ui files or lines are left in " + Narrow(paths.root) + ".");
}

// Cleans the folder, waiting up to lockWaitSeconds for server.dll to be released, and offers to end a CS2 that hangs
// on to it. Returns the exit code: 0 clean, 2 not.
int Restore(const GamePaths& paths, const SessionEnv& env, int lockWaitSeconds) {
    CleanupResult result = CleanUpGameFolder(paths, env, lockWaitSeconds);
    if (result.dllLocked) {
        std::vector<ProcessInfo> hung = RunningCs2From(paths);
        if (!hung.empty() && Confirm("CS2 (process " + std::to_string(hung[0].pid) +
                                     ") is still running and holds the plugin. End it?")) {
            for (const ProcessInfo& process : hung) {
                EndProcess(process.pid);
            }
            result = CleanUpGameFolder(paths, env, kLockWaitSeconds);
        }
    }
    if (result.clean) {
        SayClean(paths);
        return 0;
    }
    Say("Not fully cleaned up: " + result.problem);
    Say("Close CS2, then run: hud-launcher --restore");
    return 2;
}

bool SweepLeftovers(const GamePaths& current, const SessionEnv& env) {
    bool ok = true;
    for (const std::wstring& root : FoldersToSweep(current, env)) {
        Say("Cleaning up after an earlier session in " + Narrow(root) + ".");
        CleanupResult result = CleanUpGameFolder(MakeGamePaths(root), env, kLockWaitSeconds);
        Say(result.clean ? "Clean." : "Not clean: " + result.problem);
        ok = ok && result.clean;
    }
    return ok;
}

// Refusals from the CSDM playback guide, checked before anything changes.
bool CheckCanStart(const GamePaths& paths, const std::wstring& demo, std::string* reason) {
    if (!FileExists(demo)) {
        *reason = "demo not found: " + Narrow(demo);
        return false;
    }
    if (!EndsWithIgnoreCase(demo, L".dem")) {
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

// What the plugin reads from its environment (hud_contract.h), for cs2.exe to inherit. Empty or 0: not set, so
// nothing from the launcher's own environment stands in.
struct PluginEnvironment {
    uint64_t followPlayer = 0;
    std::wstring historyFile;
    std::wstring killSheet;
};

// Starts cs2.exe directly, suspended, and lets it run only once its command line is confirmed to hold -insecure.
bool LaunchGame(const GamePaths& paths, const std::wstring& demo, const std::vector<std::wstring>& extra,
                const PluginEnvironment& plugin, PROCESS_INFORMATION* process, std::string* error) {
    // TrueView only where the panel can follow it: with a history file.
    std::wstring commandLine = Cs2CommandLine(paths.exe, demo, extra, !plugin.historyFile.empty());
    Say("Starting: " + Narrow(commandLine));
    SetEnv(Widen(kHudEnvFollowPlayer), plugin.followPlayer != 0 ? Widen(std::to_string(plugin.followPlayer)) : L"");
    SetEnv(Widen(kHudEnvHistoryFile), plugin.historyFile);
    SetEnv(Widen(kHudEnvKillSheet), plugin.killSheet);
    DWORD code = 0;
    if (!StartProcess(paths.exe, commandLine, CREATE_SUSPENDED, paths.binFolder, process, &code)) {
        *error = "can't start CS2: " + ErrorText(code);
        return false;
    }
    std::wstring actual;
    if (!GetProcessCommandLine(process->hProcess, &actual, error) || !HasArgument(actual, kInsecure)) {
        EndProcess(process->hProcess);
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
    std::wstring file;         // empty: no history this time
    HANDLE process = nullptr;  // hud-history.exe while it reads
    ULONGLONG started = 0;
};

// --sheet's kill sheet (kill_sheet.h), once the history file is there. True when there's a sheet afterwards.
bool WriteKillSheet(const std::wstring& historyFile, const std::wstring& demo, const std::wstring& dataFolder) {
    if (historyFile.empty() || !FileExists(historyFile)) {
        return false;
    }
    HudHistoryFile file;
    XlsxSheet sheet;
    int kills = 0;
    KillSheetWrite write;
    if (!file.Open(historyFile.c_str(), &write.error)) {
        write.error = "the history file " + write.error;
    } else if (BuildKillSheet(file, &sheet, &kills, &write.error)) {
        write = WriteKillSheetFile(KillSheetPathFor(demo), KillSheetFallbackFolder(dataFolder), XlsxWorkbook(sheet));
    }
    std::string sentence = KillSheetSentence(write.result, Narrow(write.path), kills, write.error);
    if (write.result == KillSheetResult::Written || write.result == KillSheetResult::WrittenToFallback) {
        sentence += " In CS2: \xE2\x89\xA1 on the panel, STEP THROUGH: KILLS.";
    }
    Say(sentence);
    return write.result != KillSheetResult::Failed;
}

// Picks the demo's history file in %LOCALAPPDATA%\cs-demo-ui\history and starts hud-history.exe on it unless an
// earlier session left it there. Older files go: the newest few stay. Like server.dll, hud-history.exe runs only if
// it's the one this launcher was built with (HUD_HISTORY_SHA256).
HistoryJob StartHistory(const std::wstring& demo, const std::wstring& dataFolder) {
    std::wstring folder = ExecutableFolder();
    std::wstring tool = folder + L"\\hud-history.exe";
    if (!FileExists(tool)) {
        Say("hud-history.exe isn't next to hud-launcher.exe: after a seek, the graph shows only what was watched.");
        return {};
    }
    uint64_t size = 0;
    uint64_t lastWrite = 0;
    std::string error;
    std::wstring cache = dataFolder + L"\\history";
    if (!FileSizeAndTime(demo, &size, &lastWrite) || !CreateFolderTree(cache, &error)) {
        Say("No graph history this time: " + (error.empty() ? std::string("the demo can't be read") : error));
        return {};
    }
    std::wstring name = HistoryFileName(demo, size, lastWrite, HUD_HISTORY_SHA256);

    std::vector<HistoryCacheEntry> entries;
    for (const std::wstring& entry : ListFolder(cache)) {
        uint64_t entrySize = 0;
        uint64_t entryTime = 0;
        if (FileSizeAndTime(cache + L"\\" + entry, &entrySize, &entryTime)) {
            entries.push_back({entry, entryTime});
        }
    }
    for (const std::wstring& old : HistoryFilesToRemove(entries, kHistoryFilesKept, name, FileTimeNow())) {
        DeleteFileW((cache + L"\\" + old).c_str());
    }

    HistoryJob job;
    job.file = cache + L"\\" + name;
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
        Say("No graph history this time: " + error);
        return {};
    }
    CloseHandle(process.hThread);
    job.process = process.hProcess;
    job.started = GetTickCount64();
    return job;
}

// Once hud-history.exe has read the demo: the seconds it took, once. -1 while it reads, without a reading, and when it
// failed, which is said here.
int CheckHistory(HistoryJob* job) {
    if (job->process == nullptr || WaitForSingleObject(job->process, 0) != WAIT_OBJECT_0) {
        return -1;
    }
    DWORD code = 1;
    GetExitCodeProcess(job->process, &code);
    CloseHandle(job->process);
    job->process = nullptr;
    if (code == 0 && FileExists(job->file)) {
        return (int)((GetTickCount64() - job->started + 500) / 1000);
    }
    Say("hud-history.exe couldn't read the demo (exit code " + std::to_string(code) +
        "): after a seek, the graph shows only what was watched.");
    return -1;
}

// Ends a reading still going when CS2 closes; its unfinished file goes.
void StopHistory(HistoryJob* job) {
    if (job->process == nullptr) {
        return;
    }
    EndProcess(job->process);
    CloseHandle(job->process);
    job->process = nullptr;
    DeleteFileW((job->file + kHistoryPartialSuffix).c_str());
}

// Demos CS2 crashes on right after loading them (validation finding 57): hud-history.exe -repair-to writes a copy it
// can play, or exits with this code when the demo plays as it is (tools/history/repair.go).
constexpr DWORD kHistoryNoRepairCode = 3;

// CS Demo Manager's files for a demo (sequences, timeline, cameras), which the plugin reads next to the demo CS2 plays.
constexpr const wchar_t* kDemoSideFiles[] = {L".json", L".timeline.json", L".cameras.json"};

// The copy this session plays instead of the demo, in %LOCALAPPDATA%\cs-demo-ui\playable. It goes when the session
// ends, and an earlier session's at the next start.
struct PlayableCopy {
    std::wstring path;  // empty: the demo plays as it is
    ~PlayableCopy() {
        if (!path.empty()) {
            DeleteFileW(path.c_str());
            for (const wchar_t* suffix : kDemoSideFiles) {
                DeleteFileW((path + suffix).c_str());
            }
        }
    }
};

// Has hud-history.exe check the demo and, when CS2 would crash on it, write the copy. A failure or a stop leaves the
// demo itself to play.
void MakePlayableCopy(const std::wstring& demo, const std::wstring& dataFolder, PlayableCopy* copy) {
    std::wstring copies = dataFolder + L"\\playable";
    size_t slash = demo.find_last_of(L"\\/");
    if (slash != std::wstring::npos && EqualsIgnoreCase(demo.substr(0, slash), copies)) {
        return;  // a copy left by a session that didn't end: it plays as it is
    }
    for (const std::wstring& old : ListFolder(copies)) {
        DeleteFileW((copies + L"\\" + old).c_str());
    }
    std::wstring folder = ExecutableFolder();
    std::wstring tool = folder + L"\\hud-history.exe";
    if (!FileExists(tool)) {
        return;
    }
    std::string error;
    if (!CreateFolderTree(copies, &error)) {
        Say("Can't check whether CS2 plays this demo as it is: " + error);
        return;
    }
    std::wstring path = copies + L"\\" + (slash == std::wstring::npos ? demo : demo.substr(slash + 1));
    if (!IsBasicLatin(path)) {
        // CS2 can't play it from there (a user folder with non-ASCII characters), but can from the demo's folder
        // (CheckCanStart). Only the session's end deletes it there.
        path = demo.substr(0, demo.size() - 4) + L".playable.dem";
    }
    std::wstring commandLine = QuoteArgument(tool, true) + L" -demo " + QuoteArgument(demo, true) + L" -repair-to " +
                               QuoteArgument(path, true);
    PROCESS_INFORMATION process = {};
    if (!StartVerifiedProcess(tool, HUD_HISTORY_SHA256, commandLine, CREATE_NO_WINDOW, folder, &process, &error)) {
        Say("Can't check whether CS2 plays this demo as it is: " + error);
        return;
    }
    CloseHandle(process.hThread);
    HANDLE handles[2] = {g_stopRequested, process.hProcess};
    if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0) {
        EndProcess(process.hProcess);
        CloseHandle(process.hProcess);
        DeleteFileW((path + L".partial").c_str());
        return;
    }
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    if (code == kHistoryNoRepairCode) {
        return;
    }
    if (code != 0 || !FileExists(path)) {
        Say("CS2 may crash right after loading this demo: the copy it can play couldn't be written (hud-history.exe "
            "exit code " +
            std::to_string(code) + ").");
        return;
    }
    copy->path = path;
    for (const wchar_t* suffix : kDemoSideFiles) {
        if (FileExists(demo + suffix)) {
            CopyFileW((demo + suffix).c_str(), (path + suffix).c_str(), FALSE);
        }
    }
    Say("This demo crashes CS2 right after loading (a fault in some recordings, FACEIT's among them), so CS2 plays a "
        "copy without the fault: " +
        Narrow(path) + ". The copy goes when CS2 closes.");
}

// The plugin's log (csdm.log next to cs2.exe), read as it grows, for what the window says (status.h). The plugin
// deletes and writes it anew when CS2 starts, so a file still holding the last session's lines is left alone: the one
// to read is told by its file ID, which a new file never shares with the old one.
struct LogTail {
    std::wstring path;
    bool hadOldFile = false;
    uint64_t oldFileId = 0;
    bool isReading = false;
    uint64_t fileId = 0;
    uint64_t offset = 0;
    HudLogWatch watch;
};

bool FileIdOf(HANDLE file, uint64_t* id, uint64_t* size) {
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(file, &info)) {
        return false;
    }
    *id = (uint64_t)info.nFileIndexHigh << 32 | info.nFileIndexLow;
    *size = (uint64_t)info.nFileSizeHigh << 32 | info.nFileSizeLow;
    return true;
}

HANDLE OpenShared(const std::wstring& path) {
    return CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

// Before CS2 starts: which file is the old one.
void StartLogTail(LogTail* tail, const std::wstring& path) {
    tail->path = path;
    HANDLE file = OpenShared(path);
    uint64_t size = 0;
    tail->hadOldFile = file != INVALID_HANDLE_VALUE && FileIdOf(file, &tail->oldFileId, &size);
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
}

// Reads what the log gained and says what it means.
void PollLogTail(LogTail* tail) {
    HANDLE file = OpenShared(tail->path);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    uint64_t id = 0;
    uint64_t size = 0;
    if (FileIdOf(file, &id, &size) && !(tail->hadOldFile && id == tail->oldFileId)) {
        if (!tail->isReading || id != tail->fileId || size < tail->offset) {
            tail->isReading = true;
            tail->fileId = id;
            tail->offset = 0;
        }
        while (tail->offset < size) {
            char buffer[65536];
            LARGE_INTEGER at;
            at.QuadPart = (LONGLONG)tail->offset;
            DWORD read = 0;
            DWORD want = (DWORD)std::min<uint64_t>(sizeof(buffer), size - tail->offset);
            if (!SetFilePointerEx(file, at, nullptr, FILE_BEGIN) || !ReadFile(file, buffer, want, &read, nullptr) ||
                read == 0) {
                break;
            }
            tail->offset += read;
            for (const std::string& sentence : tail->watch.Feed(std::string(buffer, read))) {
                Say(sentence);
            }
        }
    }
    CloseHandle(file);
}

enum class WatchEnd { Exited, Stopped, NotInsecure };

// Waits until no cs2.exe from this folder runs any more, calling poll about once a second. One started without
// -insecure (a relaunch through Steam, say) is ended, and so is the session. Poll is a template parameter: in a
// std::function, a lambda's RTTI name carries this anonymous namespace's hash of the build folder.
template <typename Poll>
WatchEnd WatchGame(const GamePaths& paths, HANDLE child, DWORD childPid, const Poll& poll) {
    std::vector<DWORD> checked = {childPid};
    ULONGLONG quietSince = 0;
    while (true) {
        HANDLE handles[2] = {g_stopRequested, child};
        DWORD wait = WaitForMultipleObjects(child != nullptr ? 2 : 1, handles, FALSE, 1000);
        poll();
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
        std::vector<ProcessInfo> running = RunningCs2From(paths);
        for (const ProcessInfo& process : running) {
            if (std::find(checked.begin(), checked.end(), process.pid) != checked.end()) {
                continue;
            }
            std::wstring commandLine;
            std::string error;
            if (!GetProcessCommandLineById(process.pid, &commandLine, &error) || !HasArgument(commandLine, kInsecure)) {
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

// The CS2 version this release was last checked on (docs/validation.md). Bump with each release that's checked.
constexpr const char* kCheckedCs2Version = "1.41.9.6";

// Where the panel's settings are and what they hold, since the developer console may be off.
void SaySettings(const GamePaths& paths) {
    std::string text, error;
    const std::wstring& path = paths.settings;
    if (!ReadFileBytes(path, &text, &error)) {
        return;
    }
    std::string values;
    for (const std::string& setting : HudSettingsIn(text)) {
        values += (values.empty() ? "" : ", ") + setting;
    }
    Say("Panel settings: " + Narrow(path) + (values.empty() ? "" : " (" + values + ")") +
        ". Change them with CS2 closed: hud-launcher --settings opens the file.");
}

// --settings: the panel's settings in Notepad, while CS2 is closed (it writes the file whenever a setting changes).
int OpenSettings(const GamePaths& paths) {
    const std::wstring& path = paths.settings;
    if (!RunningCs2().empty()) {
        Say("Close CS2 first: it writes " + Narrow(path) + " whenever a setting changes, over any edit.");
        return 1;
    }
    if (!FileExists(path)) {
        Say("No settings yet: " + Narrow(path) + " is written once CS2 plays a demo with the HUD.");
        return 1;
    }
    Say("Opening " + Narrow(path) + " in Notepad. Deleting the file puts every setting back to its default.");
    PROCESS_INFORMATION process = {};
    DWORD code = 0;
    if (!StartProcess(L"", L"notepad.exe " + QuoteArgument(path, true), 0, L"", &process, &code)) {
        Say("Can't start Notepad: " + ErrorText(code));
        return 1;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}

std::string Today() {
    SYSTEMTIME now;
    GetLocalTime(&now);
    char date[16];
    snprintf(date, sizeof(date), "%04d-%02d-%02d", now.wYear, now.wMonth, now.wDay);
    return date;
}

// When CS2 has closed: the followed player's first shots in the whole demo, from the history file with the panel's own
// rules (summary.h), what to practise, and a row in progress.csv to compare demos pooled.
void SaySummary(const std::wstring& historyFile, const FollowChoice& follow, const std::wstring& demo,
                const std::wstring& dataFolder) {
    uint64_t steamId = follow.steamId;
    if (steamId == 0) {
        return;
    }
    // Until the file is open there's no name: someone else's shots go by their SteamID.
    std::string name = follow.isYou ? "" : "player " + std::to_string(steamId);
    if (historyFile.empty() || !FileExists(historyFile)) {
        Say("No summary of " + SummaryOwner(name) +
            " shots: the demo's history wasn't read in full (hud-history.exe).");
        return;
    }
    HudHistoryFile file;
    std::string error;
    if (!file.Open(historyFile.c_str(), &error)) {
        Say("No summary of " + SummaryOwner(name) + " shots: the history file " + error + ".");
        return;
    }
    int row = file.FindPlayer(steamId, 0);
    if (row < 0) {
        return;  // not in this demo: said while CS2 ran
    }
    // Someone else's (a coach's, or a pro's demo): by the name the demo has for them.
    if (!follow.isYou && !file.PlayerName(row).empty()) {
        name = file.PlayerName(row);
    }
    std::vector<HudIndexedBurst> bursts;
    if (!HudIndexBursts(file, row, &bursts)) {
        Say("No summary of " + SummaryOwner(name) + " shots: the history file can't be read.");
        return;
    }
    DemoSummary summary = SummarizeBursts(bursts, file.TickInterval());
    std::vector<std::string> lines = FormatSummary(summary, name);
    if (lines.empty()) {
        Say(follow.isYou ? std::string("No first shots of yours in this demo's match.")
                         : "No first shots of " + name + " in this demo's match.");
        return;
    }
    Say("");
    for (const std::string& line : lines) {
        Say(line);
    }

    std::wstring progress = dataFolder + L"\\progress.csv";
    std::string demoName = Narrow(demo.substr(demo.find_last_of(L"\\/") + 1));
    std::string text, readError;
    if (!ReadFileBytes(progress, &text, &readError)) {
        if (FileExists(progress)) {
            // There but unreadable (open in another program, say): writing now would replace every earlier row.
            Say("  Not added to " + Narrow(progress) + ": it can't be read (" + readError + ").");
            return;
        }
        text.clear();
    }
    PooledProgress pooled = PoolProgress(text, steamId, demoName, kPooledDemos);
    std::string pooledLine = PooledLine(pooled, name);
    if (!pooledLine.empty()) {
        Say("  " + pooledLine);
    }
    text =
        ProgressCsvWith(text, ProgressCsvRow(Today(), demoName, file.MapName(), steamId, summary), steamId, demoName);
    if (CreateFolderTree(dataFolder, &error) && WriteFileAtomic(progress, progress + L".tmp", text, &error)) {
        Say("  Added to " + Narrow(progress) + ".");
    } else {
        Say("  Couldn't add it to " + Narrow(progress) + ": " + error);
    }
}

// --sheet: each demo's kill sheet without CS2. The demo is read as for watching (the same history file, reused when
// it's watched later), the sheet written next to it unless one is there.
int WriteSheetsOnly(const std::vector<std::wstring>& demos, const std::wstring& dataFolder) {
    int failed = 0;
    for (const std::wstring& given : demos) {
        if (IsStopRequested()) {
            Say("Stopped.");
            return 1;
        }
        std::wstring demo = FullPath(given);
        if (!FileExists(demo)) {
            Say("Error: " + Narrow(demo) + " isn't there.");
            failed++;
            continue;
        }
        HistoryJob job = StartHistory(demo, dataFolder);
        if (job.process != nullptr) {
            Say("Reading " + Narrow(demo) + " (hud-history.exe).");
            HANDLE handles[2] = {g_stopRequested, job.process};
            if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0) {
                StopHistory(&job);
                Say("Stopped.");
                return 1;
            }
            int seconds = CheckHistory(&job);
            if (seconds >= 0) {
                Say("Read in " + std::to_string(seconds) + " s.");
            }
        }
        if (!WriteKillSheet(job.file, demo, dataFolder)) {
            failed++;
        }
    }
    return failed == 0 ? 0 : 1;
}

int Run(int argc, wchar_t** argv) {
    Options options = ParseOptions(argc, argv);
    if (!options.error.empty()) {
        Say("Error: " + options.error + "\n");
        PrintUsage();
        return 1;
    }
    if (options.help || (options.demo.empty() && !options.restore && !options.version && !options.settings)) {
        PrintUsage();
        return options.help ? 0 : 1;
    }
    // The window's title says what it's for: it stays open the whole session (UX pass, 5 Nov 2026).
    SetConsoleTitleW(L"cs-demo-ui: keep this window open while CS2 runs");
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

    std::wstring dataFolder = HudDataFolder();
    if (dataFolder.empty()) {
        Say("Error: LOCALAPPDATA isn't set.");
        return 1;
    }
    if (options.sheet) {
        std::vector<std::wstring> demos = {options.demo};
        demos.insert(demos.end(), options.moreDemos.begin(), options.moreDemos.end());
        return WriteSheetsOnly(demos, dataFolder);
    }
    LauncherConfig config = ReadLauncherConfig();
    SessionEnv env;
    env.journalFolder = dataFolder + L"\\sessions";
    env.recordingsFolder = ConfigPath(config.recordings);
    if (env.recordingsFolder.empty()) {
        env.recordingsFolder = VideosFolder() + L"\\cs-demo-ui";
    }
    env.say = Say;

    std::wstring root;
    std::string source, error;
    if (!FindGameRoot(options, config, &root, &source, &error)) {
        Say("Error: " + error);
        return 1;
    }
    GamePaths paths = MakeGamePaths(root);
    Say("CS2: " + Narrow(paths.root) + " (from " + source + ")");
    if (options.settings) {
        return OpenSettings(paths);
    }
    // Is this CS2 newer than the one this release was checked on? A patch can move what the plugin reads.
    std::string steamInf;
    std::string versionError;
    if (ReadFileBytes(paths.steamInf, &steamInf, &versionError)) {
        std::string versionLine = Cs2VersionLine(Cs2PatchVersion(steamInf), kCheckedCs2Version);
        if (!versionLine.empty()) {
            Say(versionLine);
        }
    }

    std::vector<ProcessInfo> running = RunningCs2();
    if (!running.empty()) {
        Say("Error: CS2 is already running (process " + std::to_string(running[0].pid) + "). Close it first.");
        return 1;
    }
    if (!SweepLeftovers(paths, env)) {
        Say("Fix the problem above, then run: hud-launcher --restore");
        return 2;
    }
    if (options.restore) {
        SayClean(paths);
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

    // The player the camera follows (hud_follow.h): --player, else hud-launcher.ini's "player", else the Steam
    // account signed in (Steam runs: CheckCanStart).
    DWORD activeUser = 0;
    if (!ReadRegistryDword(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", L"ActiveUser", &activeUser)) {
        activeUser = 0;
    }
    FollowChoice follow = options.hasPlayer ? ChooseFollowPlayer(options.player, "--player", activeUser)
                                            : ChooseFollowPlayer(config.player, "hud-launcher.ini", activeUser);
    if (!follow.error.empty()) {
        Say("Error: " + follow.error + ".");
        return 1;
    }
    if (follow.steamId != 0) {
        Say("The camera follows " + follow.how + " when " + (follow.isYou ? "you're" : "they're") +
            " in the demo (\"player = off\" in hud-launcher.ini turns it off).");
    }
    SaySettings(paths);
    PlayableCopy playable;
    MakePlayableCopy(demo, dataFolder, &playable);
    if (IsStopRequested()) {
        Say("Stopped before CS2 started.");
        return 1;
    }

    // Before CS2 runs, a failure leaves 1, or 2 when the clean-up after it didn't finish.
    std::string sessionId;
    if (!InstallSession(paths, pluginSource, HUD_PLUGIN_SHA256, env, &sessionId, &error)) {
        Say("Error: " + error);
        return std::max(Restore(paths, env, kLockWaitSeconds), 1);
    }
    Say("Installed the plugin for this session (" + sessionId + ").");
    if (IsStopRequested()) {
        Say("Stopped before CS2 started.");
        return std::max(Restore(paths, env, kLockWaitSeconds), 1);
    }

    HistoryJob history = StartHistory(demo, dataFolder);
    if (history.process != nullptr) {
        Say("Reading the demo for the graph's history while CS2 starts (hud-history.exe).");
    }
    LogTail log;
    StartLogTail(&log, paths.log);
    PluginEnvironment plugin;
    plugin.followPlayer = follow.steamId;
    plugin.historyFile = history.file;
    plugin.killSheet = history.file.empty() ? L"" : KillSheetPathFor(demo);
    PROCESS_INFORMATION process = {};
    if (!LaunchGame(paths, playable.path.empty() ? demo : playable.path, options.extra, plugin, &process, &error)) {
        Say("Error: " + error);
        StopHistory(&history);
        return std::max(Restore(paths, env, kLockWaitSeconds), 1);
    }
    Say("CS2 is running (process " + std::to_string(process.dwProcessId) +
        "). Keep this window open: it removes the plugin when CS2 closes.");

    WatchEnd end = WatchGame(paths, process.hProcess, process.dwProcessId, [&] {
        int seconds = CheckHistory(&history);
        if (seconds >= 0) {
            Say("Graph history ready after " + std::to_string(seconds) + " s: a seek now shows the seconds before it.");
        }
        PollLogTail(&log);
    });
    PollLogTail(&log);
    StopHistory(&history);
    if (end == WatchEnd::Stopped) {
        Say("Stopping. CS2 keeps running.");
        playable.path.clear();  // CS2 still plays it: the next start deletes it
        CleanupResult result = CleanUpGameFolder(paths, env, 0);
        if (!result.clean) {
            Say("The plugin folder stays until CS2 closes. It's removed the next time hud-launcher starts, or run: "
                "hud-launcher --restore");
        }
        return result.clean ? 0 : 2;
    }
    Say(end == WatchEnd::Exited ? "CS2 closed. Cleaning up." : "Cleaning up.");
    int code = Restore(paths, env, kLockWaitAfterCs2Seconds);
    std::string cost = log.watch.CostLine();
    if (!cost.empty()) {
        Say(cost);
    }
    SaySummary(history.file, follow, demo, dataFolder);
    if (code == 0) {
        Say("");
        Say("Start CS2 from Steam as usual to play: the -insecure of this session is over.");
    }
    return code;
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
