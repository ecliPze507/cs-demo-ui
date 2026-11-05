#include <doctest/doctest.h>

#include <string>

#include "gameinfo_session.h"

namespace {

// The start of CS2's gameinfo.gi as shipped (Nov 2026), trimmed.
const char* kGameinfo =
    "\"GameInfo\"\n"
    "{\n"
    "\tgame \t\t\"Counter-Strike 2\"\n"
    "\n"
    "\tFileSystem\n"
    "\t{\n"
    "\t\tSteamAppId\t\t\t\t710\t\t\t// This will mount all the GCFs we need (240=CS:S, 220=HL2).\n"
    "\t\tSearchPaths\n"
    "\t\t{\n"
    "\t\t\tGame_LowViolence\tcsgo_lv // Perfect World content override\n"
    "\n"
    "\t\t\tGame\tcsgo\n"
    "\t\t\tGame\tcore\n"
    "\n"
    "\t\t\tMod\t\tcsgo\n"
    "\t\t}\n"
    "\t}\n"
    "\tEngine2\n"
    "\t{\n"
    "\t\t\"URLName\" \"csgo\"\n"
    "\t}\n"
    "}\n";

std::string WithCrlf(const std::string& text) {
    std::string result;
    for (char c : text) {
        if (c == '\n') {
            result += '\r';
        }
        result += c;
    }
    return result;
}

std::string Insert(const std::string& content, const std::string& id = "20261103-120000-42") {
    std::string result, line, error;
    REQUIRE_MESSAGE(InsertSessionLine(content, id, &result, &line, &error), error);
    return result;
}

std::string Remove(const std::string& content, int expectedLines = 1) {
    std::string result;
    CHECK(RemoveSessionLines(content, &result) == expectedLines);
    return result;
}

}  // namespace

TEST_CASE("the session line goes directly above Game csgo, with its indent and line ending") {
    std::string original = WithCrlf(kGameinfo);
    std::string result, line, error;
    REQUIRE(InsertSessionLine(original, "20261103-120000-42", &result, &line, &error));
    CHECK(line == "\t\t\tGame\tcsgo/cs_demo_ui\t// cs-demo-ui session 20261103-120000-42");
    CHECK(result.find("\r\n\t\t\tGame\tcsgo/cs_demo_ui\t// cs-demo-ui session 20261103-120000-42\r\n"
                      "\t\t\tGame\tcsgo\r\n") != std::string::npos);
    CHECK(result.size() == original.size() + line.size() + 2);
    CHECK(HasSessionLine(result));
    CHECK_FALSE(HasSessionLine(original));
}

TEST_CASE("removing the session line gives back the original byte for byte") {
    for (const std::string& original : {std::string(kGameinfo), WithCrlf(kGameinfo)}) {
        CHECK(Remove(Insert(original)) == original);
    }
}

TEST_CASE("removal keeps changes made during the session (S2)") {
    std::string original = WithCrlf(kGameinfo);
    std::string installed = Insert(original);
    // A Steam update meanwhile: a value changes and a line is added.
    std::string updated = installed;
    updated.replace(updated.find("\"csgo\""), 6, "\"cs2\"");
    updated += "// added by an update\r\n";

    std::string expected = original;
    expected.replace(expected.find("\"csgo\""), 6, "\"cs2\"");
    expected += "// added by an update\r\n";
    CHECK(Remove(updated) == expected);
}

TEST_CASE("removal finds every line of ours, and only ours") {
    std::string original = WithCrlf(kGameinfo);
    std::string twice = Insert(original);
    // A second leftover from another session, and an unmarked line pointing at our folder.
    twice.insert(twice.find("\t\t\tGame\tcore"), "\t\t\tGame\tcsgo/cs_demo_ui\t// cs-demo-ui session 1-2\r\n");
    twice.insert(twice.find("\t\t\tMod"), "\t\t\tGame\t\"csgo\\cs_demo_ui\\\"\r\n");
    CHECK(Remove(twice, 3) == original);

    // CS Demo Manager's line, the low-violence path and comments mentioning our folder name stay.
    std::string other = original;
    other.insert(other.find("\t\t\tGame\tcsgo"), "\t\t\tGame\tcsgo/csdm\r\n");
    other.insert(other.find("\t\t\tGame\tcore"), "\t\t\t// see csgo/cs_demo_ui\r\n");
    CHECK(Remove(other, 0) == other);
}

TEST_CASE("insert refuses a file it can't place the line in") {
    std::string result, line, error;
    CHECK_FALSE(InsertSessionLine("\"GameInfo\"\n{\n}\n", "1", &result, &line, &error));
    CHECK(error.find("Game csgo") != std::string::npos);

    // "Game csgo" outside SearchPaths doesn't count.
    CHECK_FALSE(InsertSessionLine("Game\tcsgo\nSearchPaths\n{\nGame\tcore\n}\n", "1", &result, &line, &error));

    // Already installed: sweep first.
    CHECK_FALSE(InsertSessionLine(Insert(kGameinfo), "2", &result, &line, &error));

    // Ids that could break the line.
    CHECK_FALSE(InsertSessionLine(kGameinfo, "", &result, &line, &error));
    CHECK_FALSE(InsertSessionLine(kGameinfo, "a\nGame\tevil", &result, &line, &error));
    CHECK_FALSE(InsertSessionLine(kGameinfo, "a b", &result, &line, &error));
}

TEST_CASE("the last line of a file without a final newline") {
    std::string content = "SearchPaths\r\n{\r\nGame\tcsgo";
    std::string result = Insert(content, "7");
    CHECK(result == "SearchPaths\r\n{\r\nGame\tcsgo/cs_demo_ui\t// cs-demo-ui session 7\r\nGame\tcsgo");
    CHECK(Remove(result) == content);
}

TEST_CASE("CS Demo Manager's line is recognised") {
    CHECK_FALSE(HasCsdmLine(kGameinfo));
    std::string csdm = kGameinfo;
    csdm.insert(csdm.find("\t\t\tGame\tcsgo"), "\t\t\tGame\tcsgo/csdm\n");
    CHECK(HasCsdmLine(csdm));
}
