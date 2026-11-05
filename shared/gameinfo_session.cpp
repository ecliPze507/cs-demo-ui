#include "gameinfo_session.h"

#include <cctype>
#include <vector>

namespace {

struct Line {
    size_t start;        // offset of the first byte
    size_t end;          // offset after the line ending
    std::string text;    // without the line ending
    std::string ending;  // "\r\n", "\n" or "" (last line)
};

std::vector<Line> SplitLines(const std::string& content) {
    std::vector<Line> lines;
    size_t start = 0;
    while (start < content.size()) {
        size_t newline = content.find('\n', start);
        Line line;
        line.start = start;
        if (newline == std::string::npos) {
            line.end = content.size();
            line.text = content.substr(start);
        } else {
            line.end = newline + 1;
            line.text = content.substr(start, newline - start);
            line.ending = "\n";
        }
        if (!line.ending.empty() && !line.text.empty() && line.text.back() == '\r') {
            line.text.pop_back();
            line.ending = "\r\n";
        }
        lines.push_back(line);
        start = line.end;
    }
    return lines;
}

std::string Lower(std::string text) {
    for (char& c : text) {
        c = (char)std::tolower((unsigned char)c);
    }
    return text;
}

// The KeyValues tokens of a line, up to a "//" comment. Quotes around a token are dropped.
std::vector<std::string> Tokens(const std::string& text) {
    std::vector<std::string> tokens;
    size_t i = 0;
    while (i < text.size()) {
        char c = text[i];
        if (c == ' ' || c == '\t') {
            i++;
            continue;
        }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            break;
        }
        std::string token;
        if (c == '"') {
            size_t close = text.find('"', i + 1);
            if (close == std::string::npos) {
                close = text.size();
            }
            token = text.substr(i + 1, close - i - 1);
            i = close + 1;
        } else {
            while (i < text.size() && text[i] != ' ' && text[i] != '\t' && text[i] != '"' &&
                   !(text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/')) {
                token += text[i++];
            }
        }
        tokens.push_back(token);
    }
    return tokens;
}

// A search path value, lower case, with forward slashes and no trailing slash: "csgo/cs_demo_ui".
std::string NormalisePath(std::string value) {
    value = Lower(value);
    for (char& c : value) {
        if (c == '\\') {
            c = '/';
        }
    }
    while (!value.empty() && value.back() == '/') {
        value.pop_back();
    }
    return value;
}

bool PointsAt(const std::string& text, const std::string& folder) {
    std::vector<std::string> tokens = Tokens(text);
    return tokens.size() >= 2 && NormalisePath(tokens[1]) == folder;
}

bool IsSessionLine(const std::string& text) {
    return text.find(kSessionMarker) != std::string::npos || PointsAt(text, std::string("csgo/") + kSessionFolder);
}

bool IsValidSessionId(const std::string& id) {
    if (id.empty() || id.size() > 64) {
        return false;
    }
    for (char c : id) {
        if (!std::isalnum((unsigned char)c) && c != '-') {
            return false;
        }
    }
    return true;
}

}  // namespace

bool InsertSessionLine(const std::string& content, const std::string& sessionId, std::string* result,
                       std::string* insertedLine, std::string* error) {
    if (!IsValidSessionId(sessionId)) {
        *error = "invalid session id";
        return false;
    }
    if (HasSessionLine(content)) {
        *error = "gameinfo.gi already has a cs-demo-ui line";
        return false;
    }

    std::vector<Line> lines = SplitLines(content);
    bool inSearchPaths = false;
    const Line* target = nullptr;
    for (const Line& line : lines) {
        std::vector<std::string> tokens = Tokens(line.text);
        if (!inSearchPaths) {
            inSearchPaths = tokens.size() == 1 && Lower(tokens[0]) == "searchpaths";
            continue;
        }
        if (tokens.size() == 1 && tokens[0] == "}") {
            break;
        }
        if (tokens.size() == 2 && Lower(tokens[0]) == "game" && NormalisePath(tokens[1]) == "csgo") {
            target = &line;
            break;
        }
    }
    if (target == nullptr) {
        *error = "no \"Game csgo\" search path in gameinfo.gi";
        return false;
    }

    std::string ending = target->ending;
    if (ending.empty()) {
        // The target is the last line; use the file's first line ending.
        size_t newline = content.find('\n');
        ending = newline != std::string::npos && newline > 0 && content[newline - 1] == '\r' ? "\r\n" : "\n";
    }
    size_t indentLength = target->text.find_first_not_of(" \t");
    std::string indent = target->text.substr(0, indentLength == std::string::npos ? 0 : indentLength);
    std::string line = indent + "Game\tcsgo/" + kSessionFolder + "\t" + kSessionMarker + " " + sessionId;

    *insertedLine = line;
    *result = content.substr(0, target->start) + line + ending + content.substr(target->start);
    return true;
}

int RemoveSessionLines(const std::string& content, std::string* result) {
    int removed = 0;
    std::string kept;
    kept.reserve(content.size());
    for (const Line& line : SplitLines(content)) {
        if (IsSessionLine(line.text)) {
            removed++;
            continue;
        }
        kept.append(content, line.start, line.end - line.start);
    }
    *result = kept;
    return removed;
}

bool HasSessionLine(const std::string& content) {
    for (const Line& line : SplitLines(content)) {
        if (IsSessionLine(line.text)) {
            return true;
        }
    }
    return false;
}

bool HasCsdmLine(const std::string& content) {
    for (const Line& line : SplitLines(content)) {
        if (PointsAt(line.text, "csgo/csdm")) {
            return true;
        }
    }
    return false;
}
