#include "hud_gameinfo.h"

#include <fstream>
#include <sstream>

#include "gameinfo_session.h"
#include "log.h"
#include "win_files.h"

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

    std::string error;
    if (!WriteFileAtomic(WidenCLibraryPath(path), WidenCLibraryPath(path + kGameinfoTempSuffix), cleaned, &error)) {
        Log("gameinfo.gi: %s", error.c_str());
        return;
    }
    Log("Removed %d cs-demo-ui line(s) from gameinfo.gi", removed);
}
