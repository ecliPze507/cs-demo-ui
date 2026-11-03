// The launcher's install and clean-up, run against a fake CS2 folder in %TEMP%: no game, no Steam.

#include <string>
#include <vector>

#include <doctest/doctest.h>
#include "gameinfo_session.h"
#include "session.h"
#include "win.h"

namespace {

const char* kGameinfo =
    "\"GameInfo\"\r\n{\r\n\tFileSystem\r\n\t{\r\n\t\tSearchPaths\r\n\t\t{\r\n\t\t\tGame\tcsgo\r\n"
    "\t\t\tGame\tcore\r\n\t\t}\r\n\t}\r\n}\r\n";

void WriteFile(const std::wstring& path, const std::string& bytes) {
    std::string error;
    REQUIRE_MESSAGE(WriteFileAtomic(path, path + L".tmp", bytes, &error), error);
}

std::string ReadFile(const std::wstring& path) {
    std::string bytes, error;
    REQUIRE_MESSAGE(ReadFileBytes(path, &bytes, &error), error);
    return bytes;
}

// A CS2-shaped folder, a plugin to install and a journal folder, all removed afterwards.
struct Fixture {
    std::wstring base;
    GamePaths paths;
    SessionEnv env;
    std::wstring plugin;
    std::string pluginHash;
    std::vector<std::string> said;

    Fixture() {
        static int counter = 0;
        wchar_t temp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, temp);
        base = std::wstring(temp) + L"hud_tests_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
               std::to_wstring(counter++);
        DeleteTree(base);
        std::wstring root = base + L"\\cs2 copy";
        for (const wchar_t* folder : {L"", L"\\cs2 copy", L"\\cs2 copy\\game", L"\\cs2 copy\\game\\bin",
                                      L"\\cs2 copy\\game\\bin\\win64", L"\\cs2 copy\\game\\csgo"}) {
            CreateDirectoryW((base + folder).c_str(), nullptr);
        }
        paths = MakeGamePaths(root);
        WriteFile(paths.exe, "not really cs2");
        WriteFile(paths.gameinfo, kGameinfo);
        plugin = base + L"\\server.dll";
        WriteFile(plugin, std::string("MZ plugin bytes \0\x01\x02", 19));
        pluginHash = Sha256Hex(ReadFile(plugin));
        env.journalFolder = base + L"\\appdata\\cs-demo-ui\\sessions";
        env.say = [this](const std::string& text) { said.push_back(text); };
    }

    ~Fixture() { DeleteTree(base); }

    InstalledSession Install() {
        InstalledSession session;
        std::string error;
        REQUIRE_MESSAGE(InstallSession(paths, plugin, pluginHash, env, &session, &error), error);
        return session;
    }

    bool Said(const std::string& part) const {
        for (const std::string& text : said) {
            if (text.find(part) != std::string::npos) {
                return true;
            }
        }
        return false;
    }
};

}  // namespace

TEST_CASE("install, then clean up, leaves the folder exactly as before") {
    Fixture f;
    InstalledSession session = f.Install();
    CHECK(HasSessionLine(ReadFile(f.paths.gameinfo)));
    CHECK(ReadFile(f.paths.pluginDll) == ReadFile(f.plugin));
    CHECK(FileExists(session.journalPath));
    CHECK(session.journal.gameinfoBefore == Sha256Hex(kGameinfo));
    CHECK(session.journal.gameinfoAfter == Sha256Hex(ReadFile(f.paths.gameinfo)));
    CHECK(HasLeftovers(f.paths));
    REQUIRE(JournaledGameRoots(f.env).size() == 1);
    CHECK(SamePath(JournaledGameRoots(f.env)[0], f.paths.root));

    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK(result.linesRemoved == 1);
    CHECK(result.folderRemoved);
    CHECK(result.matchesOriginal);
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
    CHECK_FALSE(DirectoryExists(f.paths.pluginFolder));
    CHECK_FALSE(FileExists(session.journalPath));
    CHECK_FALSE(HasLeftovers(f.paths));
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("a plugin that doesn't match the built-in hash is refused before anything changes") {
    Fixture f;
    InstalledSession session;
    std::string error;
    CHECK_FALSE(InstallSession(f.paths, f.plugin, std::string(64, '0'), f.env, &session, &error));
    CHECK(error.find("same release") != std::string::npos);
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
    CHECK_FALSE(DirectoryExists(f.paths.pluginFolder));
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("the hash check ignores case") {
    Fixture f;
    InstalledSession session;
    std::string error, upper = f.pluginHash;
    for (char& c : upper) {
        c = (char)toupper((unsigned char)c);
    }
    CHECK(InstallSession(f.paths, f.plugin, upper, f.env, &session, &error));
}

TEST_CASE("CS Demo Manager's install is left alone") {
    Fixture f;
    std::string csdm = kGameinfo;
    csdm.insert(csdm.find("\t\t\tGame\tcsgo"), "\t\t\tGame\tcsgo/csdm\r\n");
    WriteFile(f.paths.gameinfo, csdm);
    CHECK(HasCsdmInstall(f.paths));
    InstalledSession session;
    std::string error;
    CHECK_FALSE(InstallSession(f.paths, f.plugin, f.pluginHash, f.env, &session, &error));
    CHECK(ReadFile(f.paths.gameinfo) == csdm);
    CHECK_FALSE(DirectoryExists(f.paths.pluginFolder));
}

TEST_CASE("the plugin already removed the line in Connect") {
    Fixture f;
    f.Install();
    std::string withoutLine;
    RemoveSessionLines(ReadFile(f.paths.gameinfo), &withoutLine);
    WriteFile(f.paths.gameinfo, withoutLine);

    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK(result.linesRemoved == 0);
    CHECK(result.matchesOriginal);
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
}

TEST_CASE("S2: gameinfo.gi changed during the session; only our line goes") {
    Fixture f;
    f.Install();
    std::string updated = ReadFile(f.paths.gameinfo) + "// steam update\r\n";
    WriteFile(f.paths.gameinfo, updated);

    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK_FALSE(result.matchesOriginal);
    CHECK(f.Said("Steam update"));
    CHECK(ReadFile(f.paths.gameinfo) == std::string(kGameinfo) + "// steam update\r\n");
}

TEST_CASE("S1: a session that never finished is swept from its journal") {
    Fixture f;
    f.Install();
    // The launcher and the game were killed: nothing ran the clean-up. The next start finds the journal.
    std::vector<std::wstring> roots = JournaledGameRoots(f.env);
    REQUIRE(roots.size() == 1);
    GamePaths paths = MakeGamePaths(roots[0]);
    CHECK(HasLeftovers(paths));
    CHECK(CleanUpGameFolder(paths, f.env, 0).clean);
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("a journal whose folder is gone is dropped") {
    Fixture f;
    f.Install();
    DeleteTree(f.paths.root);
    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("a locked server.dll keeps the journal until it can be deleted") {
    Fixture f;
    f.Install();
    // CS2 holding the DLL: open it without delete sharing.
    HANDLE locked = CreateFileW(f.paths.pluginDll.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(locked != INVALID_HANDLE_VALUE);
    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 1);
    CHECK_FALSE(result.clean);
    CHECK(result.dllLocked);
    CHECK(result.linesRemoved == 1);  // the line goes regardless, so CS2 can't load the plugin again
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
    CHECK(JournaledGameRoots(f.env).size() == 1);
    CloseHandle(locked);

    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("what CS2 writes into the plugin folder goes with it") {
    Fixture f;
    f.Install();
    // CS2 writes these into the first Game search path, seen in-game on 3 Nov 2026.
    WriteFile(f.paths.pluginFolder + L"\\ServerConfig.vdf", "\"ServerConfig\" {}");
    CreateDirectoryW((f.paths.pluginFolder + L"\\_iconcache").c_str(), nullptr);
    WriteFile(f.paths.pluginFolder + L"\\_iconcache\\a.png", "png");
    SetFileAttributesW((f.paths.pluginFolder + L"\\ServerConfig.vdf").c_str(), FILE_ATTRIBUTE_READONLY);

    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK(result.folderRemoved);
    CHECK_FALSE(PathExists(f.paths.pluginFolder));
    CHECK(f.Said("ServerConfig.vdf"));
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("a link inside the plugin folder is removed, not followed") {
    Fixture f;
    f.Install();
    std::wstring outside = f.base + L"\\outside";
    CreateDirectoryW(outside.c_str(), nullptr);
    WriteFile(outside + L"\\keep.txt", "keep");
    std::wstring link = f.paths.pluginFolder + L"\\link";
    bool isLinked = CreateSymbolicLinkW(link.c_str(), outside.c_str(),
                                        SYMBOLIC_LINK_FLAG_DIRECTORY | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE);
    if (!isLinked) {
        // No symlink rights (developer mode off): a junction needs none.
        std::wstring command = L"cmd /c mklink /J \"" + link + L"\" \"" + outside + L"\" >nul";
        isLinked = _wsystem(command.c_str()) == 0;
    }
    REQUIRE(isLinked);

    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
    CHECK_FALSE(PathExists(f.paths.pluginFolder));
    CHECK(ReadFile(outside + L"\\keep.txt") == "keep");
}

TEST_CASE("installing twice without cleaning up is refused") {
    Fixture f;
    f.Install();
    InstalledSession session;
    std::string error;
    CHECK_FALSE(InstallSession(f.paths, f.plugin, f.pluginHash, f.env, &session, &error));
}
