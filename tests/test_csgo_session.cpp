#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "csgo_session.h"
#include "journal.h"
#include "win.h"

namespace {

void WriteFile(const std::wstring& path, const std::string& bytes) {
    std::string error;
    REQUIRE_MESSAGE(WriteFileAtomic(path, path + L".tmp", bytes, &error), error);
}

std::string ReadFile(const std::wstring& path) {
    std::string bytes, error;
    REQUIRE_MESSAGE(ReadFileBytes(path, &bytes, &error), error);
    return bytes;
}

int g_csgoFixtures = 0;

struct CsgoFixture {
    std::wstring base;
    CsgoPaths paths;
    SessionEnv env;
    std::wstring plugin;
    std::string pluginHash;
    std::vector<std::string> said;

    CsgoFixture() {
        wchar_t temp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, temp);
        base = std::wstring(temp) + L"hud_csgo_tests_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
               std::to_wstring(g_csgoFixtures++);
        DeleteTree(base);
        for (const wchar_t* folder : {L"", L"\\csgo legacy", L"\\csgo legacy\\csgo"}) {
            CreateDirectoryW((base + folder).c_str(), nullptr);
        }
        paths = MakeCsgoPaths(base + L"\\csgo legacy");
        WriteFile(paths.exe, "not really csgo");
        plugin = base + L"\\hud-csgo.dll";
        WriteFile(plugin, std::string("MZ csgo plugin \0\x01", 17));
        pluginHash = Sha256Hex(ReadFile(plugin));
        env.journalFolder = base + L"\\appdata\\cs-demo-ui\\sessions-csgo";
        env.say = [this](const std::string& text) { said.push_back(text); };
    }

    ~CsgoFixture() { DeleteTree(base); }

    std::string Install() {
        std::string id, error;
        REQUIRE_MESSAGE(InstallCsgoSession(paths, plugin, pluginHash, env, &id, &error), error);
        return id;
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

TEST_CASE("CS:GO: install, then clean up, leaves the folder as before") {
    CsgoFixture f;
    std::string id = f.Install();
    CHECK(ReadFile(f.paths.dll) == ReadFile(f.plugin));
    CHECK(ReadFile(f.paths.vdf) == "\"plugin\"\n{\n\t\"file\" \"addons/cs_demo_ui\"\n}\n");
    CHECK_FALSE(FileExists(f.paths.dllTemp));
    CHECK_FALSE(FileExists(f.paths.vdfTemp));
    std::wstring journalPath = f.env.journalFolder + L"\\" + Widen(id) + L".journal";
    Journal journal;
    std::string error;
    REQUIRE(ParseJournal(ReadFile(journalPath), &journal, &error));
    CHECK(SamePath(Widen(journal.gameRoot), f.paths.root));
    CHECK(HasCsgoLeftovers(f.paths));

    CleanupResult result = CleanUpCsgoFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK(result.problem.empty());
    CHECK(f.Said("cs_demo_ui.vdf"));
    CHECK(f.Said("cs_demo_ui.dll"));
    CHECK_FALSE(DirectoryExists(f.paths.addons));
    CHECK_FALSE(FileExists(journalPath));
    CHECK_FALSE(HasCsgoLeftovers(f.paths));
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("CS:GO: an addons folder with other files stays, with them") {
    CsgoFixture f;
    CreateDirectoryW(f.paths.addons.c_str(), nullptr);
    WriteFile(f.paths.addons + L"\\other.vdf", "x");
    f.Install();
    CHECK(CleanUpCsgoFolder(f.paths, f.env, 0).clean);
    CHECK(ReadFile(f.paths.addons + L"\\other.vdf") == "x");
}

TEST_CASE("CS:GO: the plugin already deleted its vdf") {
    CsgoFixture f;
    f.Install();
    DeleteFileW(f.paths.vdf.c_str());
    CleanupResult result = CleanUpCsgoFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK_FALSE(f.Said("cs_demo_ui.vdf"));
    CHECK_FALSE(FileExists(f.paths.dll));
}

TEST_CASE("CS:GO: a plugin that doesn't match the built-in hash is refused before anything changes") {
    CsgoFixture f;
    std::string id, error;
    CHECK_FALSE(InstallCsgoSession(f.paths, f.plugin, std::string(64, '0'), f.env, &id, &error));
    CHECK(error.find("another cs-demo-ui version") != std::string::npos);
    CHECK_FALSE(DirectoryExists(f.paths.addons));
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("CS:GO: CS Demo Manager's plugin is seen") {
    CsgoFixture f;
    CHECK_FALSE(HasCsdmCsgoInstall(f.paths));
    CreateDirectoryW(f.paths.addons.c_str(), nullptr);
    WriteFile(f.paths.csdmVdf, "\"Plugin\"\n{\n\t\"file\" \"addons/csdm\"\n}\n");
    CHECK(HasCsdmCsgoInstall(f.paths));
    CHECK_FALSE(HasCsgoLeftovers(f.paths));
}

TEST_CASE("CS:GO: a session that never finished is swept from its journal") {
    CsgoFixture f;
    f.Install();
    CsgoPaths elsewhere = MakeCsgoPaths(f.base + L"\\other");
    std::vector<std::wstring> folders = CsgoFoldersToSweep(elsewhere, f.env);
    REQUIRE(folders.size() == 1);
    CHECK(SamePath(folders[0], f.paths.root));
    CHECK(CleanUpCsgoFolder(MakeCsgoPaths(folders[0]), f.env, 0).clean);
    CHECK(CsgoFoldersToSweep(elsewhere, f.env).empty());
}

TEST_CASE("CS:GO: leftovers without a journal are swept too") {
    CsgoFixture f;
    CreateDirectoryW(f.paths.addons.c_str(), nullptr);
    WriteFile(f.paths.vdf, "x");
    std::vector<std::wstring> folders = CsgoFoldersToSweep(f.paths, f.env);
    REQUIRE(folders.size() == 1);
    CHECK(CleanUpCsgoFolder(f.paths, f.env, 0).clean);
}

TEST_CASE("CS:GO: a locked DLL keeps the journal, but the vdf goes so CS:GO can't load the plugin again") {
    CsgoFixture f;
    f.Install();
    HANDLE lock = CreateFileW(f.paths.dll.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(lock != INVALID_HANDLE_VALUE);
    CleanupResult result = CleanUpCsgoFolder(f.paths, f.env, 0);
    CHECK_FALSE(result.clean);
    CHECK(result.dllLocked);
    CHECK(result.problem.find("still in use") != std::string::npos);
    CHECK_FALSE(FileExists(f.paths.vdf));
    CHECK(JournaledGameRoots(f.env).size() == 1);
    CloseHandle(lock);
    CHECK(CleanUpCsgoFolder(f.paths, f.env, 0).clean);
    CHECK(JournaledGameRoots(f.env).empty());
}
