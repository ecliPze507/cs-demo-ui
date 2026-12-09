#pragma once

#include <cstdint>
#include <string>

struct LauncherConfig {
    std::string game;
    std::string csgo;
    std::string player;
    std::string recordings;
};

LauncherConfig ParseLauncherConfig(const std::string& text);

constexpr uint64_t kSteamId64Base = 76561197960265728ULL;

enum class FollowMode { Auto, Off, Player };

struct FollowSetting {
    FollowMode mode = FollowMode::Auto;
    uint64_t steamId = 0;
};

bool ParseFollow(const std::string& text, FollowSetting* setting, std::string* error);
std::string FormatFollow(const FollowSetting& setting);
