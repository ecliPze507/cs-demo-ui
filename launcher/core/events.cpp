#include "events.h"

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
