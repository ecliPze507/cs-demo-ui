#include "player.h"

#include <algorithm>
#include <cctype>

FollowChoice ChooseFollowPlayer(const std::string& setting, const char* source, uint32_t activeAccount) {
    FollowChoice choice;
    std::string value = setting;
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    if (value.empty() || value == "auto") {
        if (activeAccount != 0) {
            choice.steamId = kSteamId64Base + activeAccount;
            choice.how = "you (the Steam account signed in, " + std::to_string(choice.steamId) + ")";
            choice.isYou = true;
        }
        return choice;
    }
    if (value == "off" || value == "none") {
        return choice;
    }
    // A SteamID64 of an individual account: 17 digits, from the base up.
    bool isDigits = value.size() == 17 &&
                    std::all_of(value.begin(), value.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
    uint64_t steamId = isDigits ? std::stoull(value) : 0;
    if (!isDigits || steamId <= kSteamId64Base) {
        choice.error = std::string("player in ") + source + " must be auto, off or a SteamID64 (17 digits), not \"" +
                       setting + "\"";
        return choice;
    }
    choice.steamId = steamId;
    choice.isYou = activeAccount != 0 && steamId == kSteamId64Base + activeAccount;
    choice.how = choice.isYou ? "you (" + value + ", " + source + ")" : "player " + value + " (" + source + ")";
    return choice;
}
