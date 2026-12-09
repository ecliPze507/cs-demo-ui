#pragma once

#include <string>

struct LauncherConfig {
    std::string game;
    std::string csgo;
    std::string player;
    std::string recordings;
};

LauncherConfig ParseLauncherConfig(const std::string& text);
