#pragma once

#include <cstdint>
#include <string>

#include "config.h"

struct FollowChoice {
    uint64_t steamId = 0;
    std::string how;
    bool isYou = false;
};

FollowChoice ChooseFollowPlayer(const FollowSetting& setting, const char* source, uint32_t activeAccount);
