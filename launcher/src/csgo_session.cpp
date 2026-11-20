#include "csgo_session.h"

#include "journal.h"
#include "win.h"

namespace {

constexpr char kVdf[] = "\"plugin\"\n{\n\t\"file\" \"addons/cs_demo_ui\"\n}\n";

bool DeleteIfThere(const std::wstring& path, std::string* problem) {
    if (!FileExists(path) || DeleteFileW(path.c_str())) {
        return true;
    }
    *problem = "can't remove " + Narrow(path) + ": " + ErrorText(GetLastError());
    return false;
}

}  // namespace

CsgoPaths MakeCsgoPaths(const std::wstring& root) {
    CsgoPaths paths;
    paths.root = FullPath(root);
    paths.exe = paths.root + L"\\csgo.exe";
    paths.log = paths.root + L"\\hud_csgo.log";
    paths.addons = paths.root + L"\\csgo\\addons";
    paths.dll = paths.addons + L"\\cs_demo_ui.dll";
    paths.dllTemp = paths.dll + L".tmp";
    paths.vdf = paths.addons + L"\\cs_demo_ui.vdf";
    paths.vdfTemp = paths.vdf + L".tmp";
    paths.csdmVdf = paths.addons + L"\\csdm.vdf";
    return paths;
}

bool HasCsgoLeftovers(const CsgoPaths& paths) {
    return FileExists(paths.dll) || FileExists(paths.dllTemp) || FileExists(paths.vdf) || FileExists(paths.vdfTemp);
}

bool HasCsdmCsgoInstall(const CsgoPaths& paths) { return FileExists(paths.csdmVdf); }

bool InstallCsgoSession(const CsgoPaths& paths, const std::wstring& pluginSource, const std::string& expectedSha256,
                        const SessionEnv& env, std::string* sessionId, std::string* error) {
    std::string plugin;
    if (!ReadFileBytes(pluginSource, &plugin, error)) {
        return false;
    }
    std::string pluginHash;
    if (!Sha256Matches(plugin, expectedSha256, &pluginHash)) {
        *error = "hud-csgo.dll next to the launcher isn't the one this launcher was built with (SHA-256 " + pluginHash +
                 ", expected " + expectedSha256 + "). Use hud-launcher.exe and hud-csgo.dll from the same release.";
        return false;
    }

    std::string id = MakeSessionId();
    *sessionId = id;
    Journal journal;
    journal.gameRoot = Narrow(paths.root);
    std::wstring journalPath = env.journalFolder + L"\\" + Widen(id) + L".journal";
    if (!CreateFolderTree(env.journalFolder, error) ||
        !WriteFileAtomic(journalPath, journalPath + L".tmp", SerializeJournal(journal), error)) {
        return false;
    }

    if (!CreateFolderTree(paths.addons, error) || !WriteFileAtomic(paths.dll, paths.dllTemp, plugin, error)) {
        return false;
    }
    std::string copiedHash;
    if (!Sha256File(paths.dll, &copiedHash, error)) {
        return false;
    }
    if (copiedHash != pluginHash) {
        *error = "the copied hud-csgo.dll doesn't match the original";
        return false;
    }
    // Last: with the vdf in place, CS:GO loads the plugin.
    return WriteFileAtomic(paths.vdf, paths.vdfTemp, kVdf, error);
}

CleanupResult CleanUpCsgoFolder(const CsgoPaths& paths, const SessionEnv& env, int lockWaitSeconds) {
    CleanupResult result;
    auto addProblem = [&](const std::string& problem) {
        result.problem += (result.problem.empty() ? "" : "; ") + problem;
    };
    std::string problem;
    bool hadVdf = FileExists(paths.vdf);
    for (const std::wstring* path : {&paths.vdf, &paths.vdfTemp}) {
        if (!DeleteIfThere(*path, &problem)) {
            addProblem(problem);
        }
    }
    if (hadVdf && !FileExists(paths.vdf)) {
        env.say("Removed " + Narrow(paths.vdf) + ".");
    }

    bool hadDll = FileExists(paths.dll);
    if (hadDll || FileExists(paths.dllTemp)) {
        ULONGLONG deadline = GetTickCount64() + (ULONGLONG)lockWaitSeconds * 1000;
        bool isWaiting = false;
        while (true) {
            DeleteFileW(paths.dllTemp.c_str());
            if (!FileExists(paths.dll) || DeleteFileW(paths.dll.c_str())) {
                if (hadDll) {
                    env.say("Removed " + Narrow(paths.dll) + ".");
                }
                break;
            }
            if (GetTickCount64() >= deadline) {
                result.dllLocked = true;
                break;
            }
            if (!isWaiting) {
                env.say("cs_demo_ui.dll is still in use; retrying for up to " + std::to_string(lockWaitSeconds) +
                        " s.");
                isWaiting = true;
            }
            Sleep(500);
        }
        if (result.dllLocked) {
            addProblem(Narrow(paths.dll) + " is still in use. Is CS:GO still running?");
        }
    }
    // Only when empty: the launcher may have made it.
    RemoveDirectoryW(paths.addons.c_str());

    result.clean = !HasCsgoLeftovers(paths);
    if (result.clean) {
        for (const std::wstring& journal : JournalPathsFor(paths.root, env)) {
            DeleteFileW(journal.c_str());
        }
    }
    return result;
}

std::vector<std::wstring> CsgoFoldersToSweep(const CsgoPaths& current, const SessionEnv& env) {
    std::vector<std::wstring> folders = JournaledGameRoots(env);
    if (!ContainsPath(folders, current.root) && HasCsgoLeftovers(current)) {
        folders.push_back(current.root);
    }
    return folders;
}
