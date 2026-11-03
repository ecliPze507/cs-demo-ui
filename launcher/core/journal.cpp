#include "journal.h"

#include <sstream>

namespace {

constexpr const char* kHeader = "cs-demo-ui session journal 1";

// One value per line: tabs, line breaks and backslashes are escaped.
std::string Escape(const std::string& value) {
    std::string escaped;
    for (char c : value) {
        switch (c) {
            case '\\':
                escaped += "\\\\";
                break;
            case '\t':
                escaped += "\\t";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\n':
                escaped += "\\n";
                break;
            default:
                escaped += c;
        }
    }
    return escaped;
}

std::string Unescape(const std::string& value) {
    std::string text;
    for (size_t i = 0; i < value.size(); i++) {
        if (value[i] != '\\' || i + 1 == value.size()) {
            text += value[i];
            continue;
        }
        char next = value[++i];
        if (next == 't' || next == 'r' || next == 'n' || next == '\\') {
            text += next == 't' ? '\t' : next == 'r' ? '\r' : next == 'n' ? '\n' : '\\';
        } else {
            text += '\\';  // not an escape this file writes; keep it as it is
            text += next;
        }
    }
    return text;
}

}  // namespace

std::string SerializeJournal(const Journal& journal) {
    std::string text = std::string(kHeader) + "\n";
    text += "session " + Escape(journal.sessionId) + "\n";
    text += "game_root " + Escape(journal.gameRoot) + "\n";
    text += "gameinfo_before " + Escape(journal.gameinfoBefore) + "\n";
    text += "gameinfo_after " + Escape(journal.gameinfoAfter) + "\n";
    text += "inserted_line " + Escape(journal.insertedLine) + "\n";
    text += "plugin_sha256 " + Escape(journal.pluginSha256) + "\n";
    return text;
}

bool ParseJournal(const std::string& text, Journal* journal, std::string* error) {
    std::istringstream stream(text);
    std::string line;
    if (!std::getline(stream, line) || (line != kHeader && line != std::string(kHeader) + "\r")) {
        *error = "not a cs-demo-ui journal";
        return false;
    }
    *journal = Journal();
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        size_t space = line.find(' ');
        std::string key = line.substr(0, space);
        std::string value = space == std::string::npos ? "" : Unescape(line.substr(space + 1));
        if (key == "session") {
            journal->sessionId = value;
        } else if (key == "game_root") {
            journal->gameRoot = value;
        } else if (key == "gameinfo_before") {
            journal->gameinfoBefore = value;
        } else if (key == "gameinfo_after") {
            journal->gameinfoAfter = value;
        } else if (key == "inserted_line") {
            journal->insertedLine = value;
        } else if (key == "plugin_sha256") {
            journal->pluginSha256 = value;
        }
    }
    if (journal->gameRoot.empty()) {
        *error = "journal names no game folder";
        return false;
    }
    return true;
}
