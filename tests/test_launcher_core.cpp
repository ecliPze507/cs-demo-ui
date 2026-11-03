#include <string>
#include <vector>

#include "command_line.h"
#include "config.h"
#include <doctest/doctest.h>
#include "journal.h"
#include "vdf.h"

TEST_CASE("journal round trip") {
    Journal journal;
    journal.sessionId = "20261103-120000-42";
    journal.gameRoot = "C:\\Users\\Zoë\\cs2 copy\\";
    journal.gameinfoBefore = "bfcb4f96";
    journal.gameinfoAfter = "0123abcd";
    journal.insertedLine = "\t\t\tGame\tcsgo/cs_demo_ui\t// cs-demo-ui session 20261103-120000-42";
    journal.pluginSha256 = "ff00";

    Journal parsed;
    std::string error;
    REQUIRE(ParseJournal(SerializeJournal(journal), &parsed, &error));
    CHECK(parsed.sessionId == journal.sessionId);
    CHECK(parsed.gameRoot == journal.gameRoot);
    CHECK(parsed.gameinfoBefore == journal.gameinfoBefore);
    CHECK(parsed.gameinfoAfter == journal.gameinfoAfter);
    CHECK(parsed.insertedLine == journal.insertedLine);
    CHECK(parsed.pluginSha256 == journal.pluginSha256);
    CHECK(SerializeJournal(journal).find('\t') == std::string::npos);
}

TEST_CASE("journal parsing rejects other files") {
    Journal journal;
    std::string error;
    CHECK_FALSE(ParseJournal("", &journal, &error));
    CHECK_FALSE(ParseJournal("hello\nsession 1\n", &journal, &error));
    CHECK_FALSE(ParseJournal("cs-demo-ui session journal 1\nsession 1\n", &journal, &error));  // no folder
    CHECK(ParseJournal("cs-demo-ui session journal 1\r\ngame_root D:\\cs2\r\nfuture_key x\r\n", &journal, &error));
    CHECK(journal.gameRoot == "D:\\cs2");
}

TEST_CASE("Steam libraries holding CS2, new and old libraryfolders.vdf") {
    const char* modern = R"("libraryfolders"
{
	"0"
	{
		"path"		"C:\\Program Files (x86)\\Steam"
		"label"		""
		"apps"
		{
			"228980"		"426716476"
		}
	}
	"1"
	{
		"path"		"D:\\SteamLibrary" // games drive
		"apps"
		{
			"730"		"64883410531"
		}
	}
})";
    VdfNode root;
    std::string error;
    REQUIRE(ParseVdf(modern, &root, &error));
    std::vector<std::string> libraries = FindSteamLibraries(root, "730");
    REQUIRE(libraries.size() == 1);
    CHECK(libraries[0] == "D:\\SteamLibrary");

    const char* old = "\"LibraryFolders\"\n{\n\t\"TimeNextStatsReport\"\t\"1\"\n\t\"1\"\t\"E:\\\\Games\"\n}\n";
    REQUIRE(ParseVdf(old, &root, &error));
    libraries = FindSteamLibraries(root, "730");
    REQUIRE(libraries.size() == 1);
    CHECK(libraries[0] == "E:\\Games");
}

TEST_CASE("appmanifest installdir and broken VDF") {
    VdfNode root;
    std::string error;
    REQUIRE(ParseVdf("\"AppState\"\n{\n\t\"appid\"\t\t\"730\"\n\t\"installdir\"\t\t\"Counter-Strike Global Offensive\"\n}\n",
                     &root, &error));
    const VdfNode* state = FindVdfChild(root, "appstate");
    REQUIRE(state != nullptr);
    const VdfNode* folder = FindVdfChild(*state, "InstallDir");
    REQUIRE(folder != nullptr);
    CHECK(folder->value == "Counter-Strike Global Offensive");

    CHECK_FALSE(ParseVdf("\"a\"\n{\n\"b\" \"c\"\n", &root, &error));
    CHECK_FALSE(ParseVdf("\"a\" \"unterminated", &root, &error));
    CHECK_FALSE(ParseVdf("}", &root, &error));
}

TEST_CASE("command lines split like the MSVC runtime") {
    std::vector<std::wstring> arguments =
        SplitCommandLine(L"\"C:\\Program Files\\cs2.exe\" -insecure +playdemo \"C:\\my demos\\a.dem\" a\\\\\"b c\" d\\e");
    REQUIRE(arguments.size() == 6);
    CHECK(arguments[0] == L"C:\\Program Files\\cs2.exe");
    CHECK(arguments[1] == L"-insecure");
    CHECK(arguments[3] == L"C:\\my demos\\a.dem");
    CHECK(arguments[4] == L"a\\b c");
    CHECK(arguments[5] == L"d\\e");
}

TEST_CASE("quoting round-trips through splitting") {
    std::vector<std::wstring> samples = {L"plain", L"with space", L"", L"quote\"inside", L"trailing\\",
                                         L"C:\\path with\\slash\\", L"back\\\\\"slash"};
    std::wstring commandLine = L"prog.exe";
    for (const std::wstring& sample : samples) {
        commandLine += L" " + QuoteArgument(sample);
    }
    std::vector<std::wstring> arguments = SplitCommandLine(commandLine);
    REQUIRE(arguments.size() == samples.size() + 1);
    for (size_t i = 0; i < samples.size(); i++) {
        CHECK(arguments[i + 1] == samples[i]);
    }
    CHECK(QuoteArgument(L"C:\\demos\\a.dem", true) == L"\"C:\\demos\\a.dem\"");
}

TEST_CASE("-insecure must be its own argument") {
    CHECK(HasArgument(L"cs2.exe -novid -insecure", L"-insecure"));
    CHECK(HasArgument(L"\"C:\\x\\cs2.exe\" -insecure +playdemo \"a b.dem\"", L"-insecure"));
    CHECK_FALSE(HasArgument(L"cs2.exe -novid", L"-insecure"));
    CHECK_FALSE(HasArgument(L"cs2.exe -INSECURE", L"-insecure"));
    CHECK_FALSE(HasArgument(L"cs2.exe +playdemo \"C:\\x -insecure\\a.dem\"", L"-insecure"));
    CHECK_FALSE(HasArgument(L"\"C:\\-insecure\\cs2.exe\"", L"-insecure"));
    CHECK_FALSE(HasArgument(L"C:\\-insecure", L"-insecure"));
}

TEST_CASE("demo paths must be basic Latin") {
    CHECK(IsBasicLatin(L"C:\\demos\\navi-vs-falcons m1.dem"));
    CHECK_FALSE(IsBasicLatin(L"C:\\Users\\Zo\u00eb\\a.dem"));
    CHECK_FALSE(IsBasicLatin(L"C:\\\u0434\u0435\u043c\u043e\\a.dem"));
}

TEST_CASE("hud-launcher.ini") {
    auto values = ParseConfig("\xEF\xBB\xBF# comment\r\n; other comment\r\nGame = \"D:\\cs2 copy\"\r\nbroken line\r\n");
    CHECK(values.size() == 1);
    CHECK(values["game"] == "D:\\cs2 copy");
    CHECK(ParseConfig("game=C:\\a\ngame = C:\\b\n")["game"] == "C:\\b");
}
