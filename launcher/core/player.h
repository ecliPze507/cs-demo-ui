#pragma once

// Whom the plugin's camera follows (hud_follow.h in the plugin), passed to CS2 as HUD_FOLLOW_PLAYER. Pure, for the
// unit tests.

#include <cstdint>
#include <string>

// SteamID64 of an individual account from its 32-bit account ID (Steam's ActiveUser).
constexpr uint64_t kSteamId64Base = 76561197960265728ULL;

struct FollowChoice {
    uint64_t steamId = 0;  // 0: nobody
    std::string how;       // for the window: "you (Steam account 123...)" or "player 7656... (hud-launcher.ini)"
    std::string error;     // a setting that isn't a SteamID64, "auto" or "off"
    // The Steam account signed in, by "auto" or by its own SteamID64: the summary says "your". Someone else's (a coach
    // or a pro's demo) goes by the player's name (in game, 5 Nov 2026: "Your first shots" was w0nderful's).
    bool isYou = false;
};

// setting: --player, else hud-launcher.ini's "player", else empty. "" or "auto": the Steam account signed in
// (activeAccount, 0 when none is); "off": nobody; a SteamID64: that player. source names where the setting came from.
FollowChoice ChooseFollowPlayer(const std::string& setting, const char* source, uint32_t activeAccount);
