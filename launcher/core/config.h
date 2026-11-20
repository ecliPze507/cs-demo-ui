#pragma once

// hud-launcher.ini, next to the launcher, UTF-8: "key = value" lines, keys in any case, values optionally in quotes,
// the last one wins; a line starting with '#' or ';' is a comment.
//
//   # The CS2 folder (holding game\bin\win64\cs2.exe), instead of Steam's.
//   game = D:\cs2-copy
//   # The CS:GO Legacy folder (holding csgo.exe), for CS:GO demos, instead of Steam's.
//   csgo = D:\csgo-legacy
//   # Whom the camera follows: auto (the Steam account signed in), off, or a SteamID64.
//   player = 76561198000000001
//   # Where startmovie recordings go when CS2 closes, instead of Videos\cs-demo-ui.
//   recordings = D:\clips

#include <string>

struct LauncherConfig {
    std::string game;
    std::string csgo;
    std::string player;
    std::string recordings;
};

LauncherConfig ParseLauncherConfig(const std::string& text);
