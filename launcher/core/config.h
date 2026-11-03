#pragma once

// hud-launcher.ini, next to the launcher: "key = value" lines, '#' or ';' starts a comment line.
//
//   # The CS2 folder to use instead of the one Steam reports (the folder holding game\bin\win64\cs2.exe).
//   game = D:\cs2-copy
//   # Where startmovie recordings are moved when CS2 closes, instead of Videos\cs-demo-ui.
//   recordings = D:\clips

#include <map>
#include <string>

// Keys are lower-cased; values are trimmed. Later lines win.
std::map<std::string, std::string> ParseConfig(const std::string& text);
