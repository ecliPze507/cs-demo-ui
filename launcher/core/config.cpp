#include "config.h"

#include <cctype>
#include <sstream>

namespace {

std::string Trim(const std::string& text) {
    size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }
    size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

}  // namespace

std::map<std::string, std::string> ParseConfig(const std::string& text) {
    std::map<std::string, std::string> values;
    std::istringstream stream(text);
    std::string line;
    bool isFirst = true;
    while (std::getline(stream, line)) {
        if (isFirst && line.compare(0, 3, "\xEF\xBB\xBF") == 0) {
            line = line.substr(3);  // UTF-8 BOM, as Notepad may write
        }
        isFirst = false;
        line = Trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') {
            continue;
        }
        size_t equals = line.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        std::string key = Trim(line.substr(0, equals));
        for (char& c : key) {
            c = (char)std::tolower((unsigned char)c);
        }
        std::string value = Trim(line.substr(equals + 1));
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
            value = value.substr(1, value.size() - 2);
        }
        values[key] = value;
    }
    return values;
}
