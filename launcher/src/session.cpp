#include "session.h"

#include <cstdio>

#include "gameinfo_session.h"
#include "hud_contract.h"
#include "journal.h"
#include "win.h"

namespace {

struct JournalFile {
    std::wstring path;
    Journal journal;
};

std::vector<JournalFile> ReadJournals(const SessionEnv& env) {
    std::vector<JournalFile> journals;
    for (const std::wstring& name : ListFolder(env.journalFolder)) {
        std::wstring path = env.journalFolder + L"\\" + name;
        if (!EndsWithIgnoreCase(name, L".journal") || !FileExists(path)) {
            continue;
        }
        std::string text, error;
        Journal journal;
        if (!ReadFileBytes(path, &text, &error) || !ParseJournal(text, &journal, &error)) {
            env.say("Set aside an unreadable session journal, " + Narrow(path) + ": " + error);
            MoveFileExW(path.c_str(), (path + L".bad").c_str(), MOVEFILE_REPLACE_EXISTING);
            continue;
        }
        journals.push_back({path, journal});
    }
    return journals;
}

std::vector<JournalFile> JournalsFor(const GamePaths& paths, const SessionEnv& env) {
    std::vector<JournalFile> matching;
    for (const JournalFile& file : ReadJournals(env)) {
        if (SamePath(Widen(file.journal.gameRoot), paths.root)) {
            matching.push_back(file);
        }
    }
    return matching;
}

// gameinfo: the file's text, empty when it can't be read.
bool LeftoversIn(const GamePaths& paths, const std::string& gameinfo) {
    return HasSessionLine(gameinfo) || PathExists(paths.pluginFolder) || FileExists(paths.gameinfoTemp);
}

// Local date and time plus the process id, e.g. 20261103-142501-8124.
std::string MakeSessionId() {
    SYSTEMTIME time = {};
    GetLocalTime(&time);
    char id[64] = {};
    snprintf(id, sizeof(id), "%04u%02u%02u-%02u%02u%02u-%lu", time.wYear, time.wMonth, time.wDay, time.wHour,
             time.wMinute, time.wSecond, GetCurrentProcessId());
    return id;
}

}  // namespace

GamePaths MakeGamePaths(const std::wstring& root) {
    GamePaths paths;
    paths.root = FullPath(root);
    std::wstring game = paths.root + L"\\game";
    paths.binFolder = game + L"\\bin\\win64";
    paths.exe = paths.binFolder + L"\\cs2.exe";
    paths.log = paths.binFolder + L"\\" + Widen(kHudLogFile);
    std::wstring csgo = game + L"\\csgo";
    paths.gameinfo = csgo + L"\\gameinfo.gi";
    paths.gameinfoTemp = paths.gameinfo + Widen(kGameinfoTempSuffix);
    paths.steamInf = csgo + L"\\steam.inf";
    paths.settings = csgo + L"\\cfg\\" + Widen(kHudSettingsFile);
    paths.pluginFolder = csgo + L"\\" + Widen(kSessionFolder);
    paths.pluginBin = paths.pluginFolder + L"\\bin";
    paths.pluginDll = paths.pluginBin + L"\\server.dll";
    paths.pluginDllTemp = paths.pluginDll + L".tmp";
    paths.pluginMovie = paths.pluginFolder + L"\\movie";
    return paths;
}

bool HasLeftovers(const GamePaths& paths) {
    std::string content, error;
    if (!ReadFileBytes(paths.gameinfo, &content, &error)) {
        content.clear();
    }
    return LeftoversIn(paths, content);
}

bool HasCsdmInstall(const GamePaths& paths) {
    std::string content, error;
    return ReadFileBytes(paths.gameinfo, &content, &error) && HasCsdmLine(content);
}

bool InstallSession(const GamePaths& paths, const std::wstring& pluginSource, const std::string& expectedSha256,
                    const SessionEnv& env, std::string* sessionId, std::string* error) {
    // The plugin: hashed once, and exactly those bytes are written (no alternate data streams, no attributes).
    std::string plugin;
    if (!ReadFileBytes(pluginSource, &plugin, error)) {
        return false;
    }
    std::string pluginHash;
    if (!Sha256Matches(plugin, expectedSha256, &pluginHash)) {
        *error = "server.dll next to the launcher isn't the one this launcher was built with (SHA-256 " + pluginHash +
                 ", expected " + expectedSha256 + "). Use hud-launcher.exe and server.dll from the same release.";
        return false;
    }

    std::string original;
    if (!ReadFileBytes(paths.gameinfo, &original, error)) {
        return false;
    }
    std::string id = MakeSessionId();
    std::string patched;
    if (!InsertSessionLine(original, id, &patched, error)) {
        return false;
    }

    // The journal, before anything in the game folder changes.
    *sessionId = id;
    Journal journal;
    journal.gameRoot = Narrow(paths.root);
    journal.gameinfoBefore = Sha256Hex(original);
    std::wstring journalPath = env.journalFolder + L"\\" + Widen(id) + L".journal";
    if (!CreateFolderTree(env.journalFolder, error) ||
        !WriteFileAtomic(journalPath, journalPath + L".tmp", SerializeJournal(journal), error)) {
        return false;
    }

    if (!CreateFolderTree(paths.pluginBin, error) ||
        !WriteFileAtomic(paths.pluginDll, paths.pluginDllTemp, plugin, error)) {
        return false;
    }
    std::string copiedHash;
    if (!Sha256File(paths.pluginDll, &copiedHash, error)) {
        return false;
    }
    if (copiedHash != pluginHash) {
        *error = "the copied server.dll doesn't match the original";
        return false;
    }

    // The search path line, last. If gameinfo.gi changed since it was read (Steam updating CS2), stop.
    std::string current;
    if (!ReadFileBytes(paths.gameinfo, &current, error)) {
        return false;
    }
    if (current != original) {
        *error = "gameinfo.gi changed during the install. Is Steam updating CS2?";
        return false;
    }
    if (!WriteFileAtomic(paths.gameinfo, paths.gameinfoTemp, patched, error)) {
        return false;
    }
    std::string check;
    if (!ReadFileBytes(paths.gameinfo, &check, error)) {
        return false;
    }
    if (check != patched) {
        *error = "gameinfo.gi doesn't read back as written";
        return false;
    }
    return true;
}

// Moves what startmovie wrote (pluginMovie: a folder per recording, or loose files) to env.recordingsFolder. Links
// are left behind for DeleteTree. True when nothing is left to save.
static bool SaveRecordings(const GamePaths& paths, const SessionEnv& env, std::string* error) {
    DWORD attributes = GetFileAttributesW(paths.pluginMovie.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        return true;
    }

    std::vector<std::wstring> recordings;
    for (const std::wstring& name : ListFolder(paths.pluginMovie)) {
        DWORD entry = GetFileAttributesW((paths.pluginMovie + L"\\" + name).c_str());
        if (entry != INVALID_FILE_ATTRIBUTES && !(entry & FILE_ATTRIBUTE_REPARSE_POINT)) {
            recordings.push_back(name);
        }
    }
    if (recordings.empty()) {
        return true;
    }
    if (env.recordingsFolder.empty()) {
        *error = "no folder to save them to";
        return false;
    }
    if (!CreateFolderTree(env.recordingsFolder, error)) {
        return false;
    }

    std::string names;
    for (const std::wstring& name : recordings) {
        std::wstring target = UnusedPath(env.recordingsFolder + L"\\" + name);
        if (!MoveTree(paths.pluginMovie + L"\\" + name, target, error)) {
            return false;
        }
        size_t slash = target.find_last_of(L'\\');
        names += (names.empty() ? "" : ", ") + Narrow(target.substr(slash + 1));
    }
    env.say("Saved the startmovie recording" + std::string(recordings.size() == 1 ? "" : "s") + " to " +
            Narrow(env.recordingsFolder) + ": " + names + ".");
    return true;
}

CleanupResult CleanUpGameFolder(const GamePaths& paths, const SessionEnv& env, int lockWaitSeconds) {
    CleanupResult result;
    auto addProblem = [&](const std::string& problem) {
        result.problem += (result.problem.empty() ? "" : "; ") + problem;
    };
    std::vector<JournalFile> journals = JournalsFor(paths, env);
    std::string error;

    // The search path line first: without it CS2 never loads the plugin, even if the DLL stays.
    std::string content;
    bool hasGameinfo = FileExists(paths.gameinfo);
    if (hasGameinfo) {
        if (!ReadFileBytes(paths.gameinfo, &content, &error)) {
            result.problem = error;
            return result;
        }
        std::string cleaned;
        if (RemoveSessionLines(content, &cleaned) > 0) {
            if (!WriteFileAtomic(paths.gameinfo, paths.gameinfoTemp, cleaned, &error)) {
                result.problem = error;
                return result;
            }
            content = cleaned;
            env.say("Removed the cs-demo-ui line from gameinfo.gi.");
        }
    }
    if (FileExists(paths.gameinfoTemp) && !DeleteFileW(paths.gameinfoTemp.c_str())) {
        DWORD code = GetLastError();
        addProblem("can't remove " + Narrow(paths.gameinfoTemp) + ": " + ErrorText(code));
    }

    // The plugin folder. CS2 writes into the first Game search path too (ServerConfig.vdf, _iconcache), so it holds
    // more than the DLL. The folder's name is cs-demo-ui's alone, so all of it goes; links inside are never followed.
    if (PathExists(paths.pluginFolder)) {
        ULONGLONG deadline = GetTickCount64() + (ULONGLONG)lockWaitSeconds * 1000;
        bool isWaiting = false;
        while (true) {
            DeleteFileW(paths.pluginDllTemp.c_str());
            if (!FileExists(paths.pluginDll) || DeleteFileW(paths.pluginDll.c_str())) {
                break;
            }
            if (GetTickCount64() >= deadline) {
                result.dllLocked = true;
                break;
            }
            if (!isWaiting) {
                env.say("server.dll is still in use; retrying for up to " + std::to_string(lockWaitSeconds) + " s.");
                isWaiting = true;
            }
            Sleep(500);
        }
        // startmovie writes there too, and those frames are the user's: they're moved out before the folder goes.
        // Not while server.dll is locked: CS2 is still running and may still be writing them.
        if (result.dllLocked) {
            addProblem(Narrow(paths.pluginDll) + " is still in use. Is CS2 still running?");
        } else if (!SaveRecordings(paths, env, &error)) {
            addProblem("couldn't save the startmovie recordings in " + Narrow(paths.pluginMovie) + " (" + error +
                       "). They stay there, and hud-launcher tries again the next time it starts.");
        } else {
            std::string written;
            for (const std::wstring& name : ListFolder(paths.pluginFolder)) {
                if (!EqualsIgnoreCase(name, L"bin") && !EqualsIgnoreCase(name, L"movie")) {
                    written += (written.empty() ? "" : ", ") + Narrow(name);
                }
            }
            if (DeleteTree(paths.pluginFolder)) {
                env.say("Removed the plugin folder " + Narrow(paths.pluginFolder) +
                        (written.empty() ? "" : ", with what CS2 wrote there (" + written + ")") + ".");
            } else {
                addProblem("can't remove " + Narrow(paths.pluginFolder) + ": " + ErrorText(GetLastError()));
            }
        }
    }

    if (hasGameinfo && !journals.empty()) {
        std::string hash = Sha256Hex(content);
        bool matchesOriginal = false;
        for (const JournalFile& file : journals) {
            matchesOriginal = matchesOriginal || file.journal.gameinfoBefore == hash;
        }
        if (!matchesOriginal) {
            env.say(
                "Note: gameinfo.gi differs from before the session, probably from a Steam update meanwhile. "
                "Only the cs-demo-ui line was removed.");
        }
    }

    result.clean = !LeftoversIn(paths, content);
    if (result.clean) {
        for (const JournalFile& file : journals) {
            DeleteFileW(file.path.c_str());
        }
    }
    return result;
}

std::vector<std::wstring> JournaledGameRoots(const SessionEnv& env) {
    std::vector<std::wstring> roots;
    for (const JournalFile& file : ReadJournals(env)) {
        std::wstring root = Widen(file.journal.gameRoot);
        if (!ContainsPath(roots, root)) {
            roots.push_back(root);
        }
    }
    return roots;
}

std::vector<std::wstring> FoldersToSweep(const GamePaths& current, const SessionEnv& env) {
    std::vector<std::wstring> folders = JournaledGameRoots(env);
    if (!ContainsPath(folders, current.root) && HasLeftovers(current)) {
        folders.push_back(current.root);
    }
    return folders;
}
