#include "player.h"

FollowChoice ChooseFollowPlayer(const FollowSetting& setting, const char* source, uint32_t activeAccount) {
    FollowChoice choice;
    if (setting.mode == FollowMode::Auto) {
        if (activeAccount != 0) {
            choice.steamId = kSteamId64Base + activeAccount;
            choice.how = "you (the Steam account signed in, " + std::to_string(choice.steamId) + ")";
            choice.isYou = true;
        }
        return choice;
    }
    if (setting.mode == FollowMode::Off) {
        return choice;
    }
    std::string id = std::to_string(setting.steamId);
    choice.steamId = setting.steamId;
    choice.isYou = activeAccount != 0 && setting.steamId == kSteamId64Base + activeAccount;
    choice.how = choice.isYou ? "you (" + id + ", " + source + ")" : "player " + id + " (" + source + ")";
    return choice;
}
