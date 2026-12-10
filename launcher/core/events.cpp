#include "events.h"

#include <cstdlib>
#include <vector>

std::string EventLines(const char* kind, const std::string& text) {
    std::string out;
    size_t start = 0;
    while (true) {
        size_t end = text.find('\n', start);
        std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        out += std::string(kind) + "\t" + line + "\n";
        if (end == std::string::npos) {
            return out;
        }
        start = end + 1;
    }
}

EventLine ParseEventLine(const std::string& line) {
    std::string text = line;
    if (!text.empty() && text.back() == '\r') {
        text.pop_back();
    }
    size_t tab = text.find('\t');
    if (tab == std::string::npos) {
        return {kEventStep, text};
    }
    return {text.substr(0, tab), text.substr(tab + 1)};
}

std::string ShotRowText(const ShotRow& row) {
    std::string text = std::to_string(row.fileTick);
    for (const std::string* field : {&row.when, &row.weapon, &row.word, &row.timing}) {
        std::string clean = *field;
        for (char& c : clean) {
            if (c == '\t' || c == '\n' || c == '\r') {
                c = ' ';
            }
        }
        text += "\t" + clean;
    }
    return text;
}

bool ParseShotRow(const std::string& text, ShotRow* row) {
    std::vector<std::string> fields;
    size_t start = 0;
    while (true) {
        size_t tab = text.find('\t', start);
        fields.push_back(text.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
        if (tab == std::string::npos) {
            break;
        }
        start = tab + 1;
    }
    if (fields.size() != 5 || fields[0].empty()) {
        return false;
    }
    char* end = nullptr;
    long tick = strtol(fields[0].c_str(), &end, 10);
    if (*end != '\0' || tick < 0) {
        return false;
    }
    row->fileTick = (int)tick;
    row->when = fields[1];
    row->weapon = fields[2];
    row->word = fields[3];
    row->timing = fields[4];
    return true;
}

std::string ShotRowLine(const ShotRow& row) {
    std::string line;
    for (const std::string* field : {&row.when, &row.weapon, &row.word, &row.timing}) {
        if (!field->empty()) {
            line += (line.empty() ? "" : "  ") + *field;
        }
    }
    return line;
}
