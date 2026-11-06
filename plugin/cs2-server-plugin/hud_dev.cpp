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

// The items of a list in the environment variable, separated by separator, empty ones left out.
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

bool HudIsDeltaForced() {
    static const bool isOn = [] {
        bool on = IsSwitchOn("HUD_DEV_FORCE_DELTA");
        if (on) {
            Log("HUD: networked velocity ignored (HUD_DEV_FORCE_DELTA=1), speed from position deltas only");
        }
        return on;
    }();
    return isOn;
}

bool HudIsFieldHidden(const char* className, const char* fieldName) {
    static const std::string list = [] {
        const char* value = getenv("HUD_DEV_HIDE_FIELD");
        return std::string(value != NULL ? value : "");
    }();
    if (!HudIsFieldHiddenIn(list.c_str(), className, fieldName)) {
        return false;
    }
    // The lookup runs again each frame while a required field is missing.
    static std::set<std::string> logged;
    if (logged.insert(std::string(className) + "::" + fieldName).second) {
        Log("Schema: %s::%s hidden (HUD_DEV_HIDE_FIELD)", className, fieldName);
    }
    return true;
}

bool HudIsGroundUnknownForced() {
    static const bool isOn = [] {
        bool on = IsSwitchOn("HUD_DEV_FORCE_GROUND_UNKNOWN");
        if (on) {
            Log("HUD: ground state read as unknown (HUD_DEV_FORCE_GROUND_UNKNOWN=1)");
        }
        return on;
    }();
    return isOn;
}

void HudRunDevCommands() {
    for (const std::string& command : ListOf(kHudEnvDevExec, ';')) {
        Log("HUD: dev command %s", command.c_str());
        QueueEngineCommand(command);
    }
}

namespace {
struct GraphDumpRange {
    int first;
    int count;
};
}  // namespace

bool HudIsGraphDumpTick(int tick) {
    static const std::vector<GraphDumpRange>& ranges = *[] {
        auto* read = new std::vector<GraphDumpRange>();
        for (const std::string& item : ListOf("HUD_DEV_GRAPH_DUMPS", ',')) {
            int first = 0;
            int count = 8;
            if (sscanf(item.c_str(), "%d:%d", &first, &count) >= 1 && count > 0) {
                read->push_back({first, count});
            }
        }
        if (!read->empty()) {
            Log("HUD: graph dumps asked for at %d ticks", (int)read->size());
        }
        return read;
    }();
    for (const GraphDumpRange& range : ranges) {
        if (tick >= range.first && tick < range.first + range.count) {
            return true;
        }
    }
    return false;
}
