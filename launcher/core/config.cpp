#include "config.h"

#include <sstream>

#include "text.h"

LauncherConfig ParseLauncherConfig(const std::string& text) {
    LauncherConfig config;
    std::istringstream stream(text);
    std::string line;
    bool isFirst = true;
    while (std::getline(stream, line)) {
        if (isFirst && line.compare(0, 3, "\xEF\xBB\xBF") == 0) {
            line = line.substr(3);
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
        std::string key = Lower(Trim(line.substr(0, equals)));
        std::string value = Trim(line.substr(equals + 1));
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
            value = value.substr(1, value.size() - 2);
        }
        if (key == "game") {
            config.game = value;
        } else if (key == "csgo") {
            config.csgo = value;
        } else if (key == "player") {
            config.player = value;
        } else if (key == "recordings") {
            config.recordings = value;
        }
    }
    return config;
}
