#pragma once

#include <cstdint>
#include <string>

constexpr uint64_t kSteamId64Base = 76561197960265728ULL;

struct FollowChoice {
    uint64_t steamId = 0;
    std::string how;
    std::string error;
    bool isYou = false;
};

FollowChoice ChooseFollowPlayer(const std::string& setting, const char* source, uint32_t activeAccount);
