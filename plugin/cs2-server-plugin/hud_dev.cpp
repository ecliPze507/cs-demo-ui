#include "hud_dev.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "hud_contract.h"
#include "hud_fields.h"
#include "log.h"
#include "plugin.h"

static bool IsSwitchOn(const char* name) {
    const char* value = getenv(name);
    return value != NULL && strcmp(value, "1") == 0;
}

static std::vector<std::string> ListOf(const char* name, char separator) {
    std::vector<std::string> items;
    const char* value = getenv(name);
    std::string all = value != NULL ? value : "";
    size_t start = 0;
    while (start < all.size()) {
        size_t end = all.find(separator, start);
        std::string item = all.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!item.empty()) {
            items.push_back(item);
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return items;
}

// Each switch is read on its first call, into a static with a constant initializer: a function-local static with a
// run-time initializer (and its guard) lands where the build folder decides, so server.dll would depend on it.
static int isDeltaForced = -1;  // -1: not read yet
static int isGroundUnknownForced = -1;
static int isDrawnLogOn = -1;
static bool hasReadHiddenFields = false;
static std::string hiddenFields;
static std::set<std::string> loggedHiddenFields;

bool HudIsDeltaForced() {
    if (isDeltaForced == -1) {
        isDeltaForced = IsSwitchOn("HUD_DEV_FORCE_DELTA") ? 1 : 0;
        if (isDeltaForced == 1) {
            Log("HUD: networked velocity ignored (HUD_DEV_FORCE_DELTA=1), speed from position deltas only");
        }
    }
    return isDeltaForced == 1;
}

bool HudIsDrawnLogOn() {
    if (isDrawnLogOn == -1) {
        isDrawnLogOn = IsSwitchOn("HUD_DEV_DRAWN") ? 1 : 0;
        if (isDrawnLogOn == 1) {
            Log("HUD: hud-drawn.csv on (HUD_DEV_DRAWN=1)");
        }
    }
    return isDrawnLogOn == 1;
}

bool HudIsFieldHidden(const char* className, const char* fieldName) {
    if (!hasReadHiddenFields) {
        const char* value = getenv("HUD_DEV_HIDE_FIELD");
        hiddenFields = value != NULL ? value : "";
        hasReadHiddenFields = true;
    }
    if (!HudIsFieldHiddenIn(hiddenFields.c_str(), className, fieldName)) {
        return false;
    }
    // The lookup runs again each frame while a required field is missing.
    if (loggedHiddenFields.insert(std::string(className) + "::" + fieldName).second) {
        Log("Schema: %s::%s hidden (HUD_DEV_HIDE_FIELD)", className, fieldName);
    }
    return true;
}

bool HudIsGroundUnknownForced() {
    if (isGroundUnknownForced == -1) {
        isGroundUnknownForced = IsSwitchOn("HUD_DEV_FORCE_GROUND_UNKNOWN") ? 1 : 0;
        if (isGroundUnknownForced == 1) {
            Log("HUD: ground state read as unknown (HUD_DEV_FORCE_GROUND_UNKNOWN=1)");
        }
    }
    return isGroundUnknownForced == 1;
}

void HudRunDevCommands() {
    for (const std::string& command : ListOf(kHudEnvDevExec, ';')) {
        Log("HUD: dev command %s", command.c_str());
        QueueEngineCommand(command);
    }
}

struct HudGraphDumpRange {
    int first;
    int count;
};
static bool hasReadGraphDumps = false;
static std::vector<HudGraphDumpRange> graphDumpRanges;

bool HudIsGraphDumpTick(int tick) {
    if (!hasReadGraphDumps) {
        for (const std::string& item : ListOf("HUD_DEV_GRAPH_DUMPS", ',')) {
            int first = 0;
            int count = 8;
            if (sscanf(item.c_str(), "%d:%d", &first, &count) >= 1 && count > 0) {
                graphDumpRanges.push_back({first, count});
            }
        }
        if (!graphDumpRanges.empty()) {
            Log("HUD: graph dumps asked for at %d ticks", (int)graphDumpRanges.size());
        }
        hasReadGraphDumps = true;
    }
    for (const HudGraphDumpRange& range : graphDumpRanges) {
        if (tick >= range.first && tick < range.first + range.count) {
            return true;
        }
    }
    return false;
}
