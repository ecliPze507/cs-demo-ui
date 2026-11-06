#pragma once

// hud-launcher.ini, next to the launcher: "key = value" lines, '#' or ';' starts a comment line.
//
//   # The CS2 folder to use instead of the one Steam reports (the folder holding game\bin\win64\cs2.exe).
//   game = D:\cs2-copy
//   # Whom the camera follows: auto (the Steam account signed in), off, or a SteamID64.
//   player = 76561198000000001
//   # Where startmovie recordings are moved when CS2 closes, instead of Videos\cs-demo-ui.
//   recordings = D:\clips

#include <string>

// UTF-8, empty when not set. Keys ignore case; a value may be in quotes; a later line wins.
struct LauncherConfig {
    std::string game;
    std::string player;
    std::string recordings;
};

LauncherConfig ParseLauncherConfig(const std::string& text);
