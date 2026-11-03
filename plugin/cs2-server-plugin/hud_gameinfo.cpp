#include "hud_gameinfo.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#endif

#include "gameinfo_session.h"
#include "log.h"

void HudRemoveSessionLine(const std::string& gameDirectory) {
    std::string path = gameDirectory + "/csgo/gameinfo.gi";
    std::string content;
    {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            Log("gameinfo.gi can't be read");
            return;
        }
        std::ostringstream bytes;
        bytes << file.rdbuf();
        content = bytes.str();
    }

    std::string cleaned;
    int removed = RemoveSessionLines(content, &cleaned);
    if (removed == 0) {
        Log("gameinfo.gi has no cs-demo-ui line");
        return;
    }

    // Write a temp file, then rename it over gameinfo.gi in one step.
    std::string tempPath = path + kGameinfoTempSuffix;
    {
        std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
        file.write(cleaned.data(), (std::streamsize)cleaned.size());
        file.flush();
        if (!file) {
            Log("gameinfo.gi: can't write %s", tempPath.c_str());
            remove(tempPath.c_str());
            return;
        }
    }
#ifdef _WIN32
    bool isRenamed = MoveFileExA(tempPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    bool isRenamed = rename(tempPath.c_str(), path.c_str()) == 0;
#endif
    if (!isRenamed) {
        Log("gameinfo.gi: can't replace it");
        remove(tempPath.c_str());
        return;
    }
    Log("Removed %d cs-demo-ui line(s) from gameinfo.gi", removed);
}
