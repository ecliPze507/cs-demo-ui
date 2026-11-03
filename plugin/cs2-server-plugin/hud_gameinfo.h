#pragma once

#include <string>

// cs-demo-ui: removes the launcher's session line from <gameDirectory>/csgo/gameinfo.gi, and nothing else. Called from
// Connect, so the line is gone as early as possible, and before quitting when -insecure is missing, so a leftover
// line can't load the plugin again. Replaces upstream's whole-file restore from gameinfo.gi.backup.
void HudRemoveSessionLine(const std::string& gameDirectory);
