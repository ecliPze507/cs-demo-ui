#include "status.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace {

bool Has(const std::string& line, const char* text) { return line.find(text) != std::string::npos; }

std::string Trim(const std::string& text) {
    size_t first = text.find_first_not_of(" \t\r\n");
    size_t last = text.find_last_not_of(" \t\r\n");
    return first == std::string::npos ? "" : text.substr(first, last - first + 1);
}

// The plugin's words for what it can't read (hud_fields.h, HudFormatFieldsLog), for a player.
std::string FeatureWords(const std::string& word) {
    if (word == "weapon") {
        return "which weapon is out (no limit)";
    }
    if (word == "shots") {
        return "shots";
    }
    if (word == "scope") {
        return "scoping (a scoped gun's state and shots read unknown)";
    }
    if (word == "hits") {
        return "hits (no hit marks or \"tagged\")";
    }
    if (word == "ground") {
        return "on the ground or in the air (read unknown)";
    }
    if (word == "speed") {
        return "the demo's speed (estimated from movement instead)";
    }
    return word;
}

}  // namespace

std::vector<std::string> HudLogWatch::Feed(const std::string& text) {
    std::vector<std::string> said;
    partial_ += text;
    size_t start = 0;
    size_t end;
    while ((end = partial_.find('\n', start)) != std::string::npos) {
        std::string line = partial_.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        for (const std::string& sentence : Line(line)) {
            said.push_back(sentence);
        }
        start = end + 1;
    }
    partial_.erase(0, start);
    return said;
}

bool HudLogWatch::IsFollowedPlayer(const std::string& line) const {
    return followPlayer_.empty() || Has(line, ("HUD: follow: player " + followPlayer_ + " ").c_str());
}

std::vector<std::string> HudLogWatch::Line(const std::string& line) {
    std::vector<std::string> said;
    if (Has(line, "First hooked frame") && !hasSaidRunning_) {
        hasSaidRunning_ = true;
        said.push_back("The HUD is running in CS2.");
    } else if (Has(line, "plugin is inactive for this session") && !hasSaidInactive_) {
        hasSaidInactive_ = true;
        said.push_back(
            "The HUD is off for this session: this CS2 version changed what the plugin hooks into. Look "
            "for a newer cs-demo-ui.");
    } else if (Has(line, "HUD fields: off: players") || Has(line, "Schema: some fields are missing")) {
        if (!hasSaidPlayers_) {
            hasSaidPlayers_ = true;
            said.push_back(
                "CS2 update: the HUD can't read the players, so the panel stays empty. Look for a newer "
                "cs-demo-ui.");
        }
    } else if (Has(line, "HUD fields: off: ") && !hasSaidFields_) {
        hasSaidFields_ = true;
        std::string list = line.substr(line.find("HUD fields: off: ") + strlen("HUD fields: off: "));
        std::stringstream words(list);
        std::string word;
        std::string features;
        while (std::getline(words, word, ',')) {
            features += (features.empty() ? "" : ", ") + FeatureWords(Trim(word));
        }
        said.push_back("CS2 update: the HUD can't read " + features +
                       ". The panel's top line says what's off. Look for a newer cs-demo-ui.");
    } else if (Has(line, "HUD: bad shots indexed") && !hasSaidIndexed_) {
        hasSaidIndexed_ = true;
        said.push_back(
            "Bad shots indexed for the whole demo: with the cursor out, \xE2\x97\x81 \xE2\x96\xB7 at the "
            "panel's top step through the bad shots of the player on screen.");
    } else if (Has(line, "HUD: kills indexed: ") && !hasSaidKills_) {
        hasSaidKills_ = true;
        // "HUD: kills indexed: 178 to step through"
        long kills =
            strtol(line.c_str() + line.find("HUD: kills indexed: ") + strlen("HUD: kills indexed: "), nullptr, 10);
        said.push_back("Kills indexed: " + std::to_string(kills) +
                       " in the match. To step through them instead of the bad shots, open the panel's menu "
                       "(\xE2\x89\xA1, top right) and pick STEP THROUGH: KILLS. Write kill sheet in the same menu "
                       "makes a spreadsheet of them next to the demo.");
    } else if (Has(line, "HUD: kill sheet written: ")) {
        // "HUD: kill sheet written: C:\demos\match.kills.xlsx (177 kills)", with "; the demo's folder ..." when it
        // went to the fallback.
        std::string rest = line.substr(line.find("HUD: kill sheet written: ") + strlen("HUD: kill sheet written: "));
        size_t open = rest.rfind(" (");
        std::string path = open == std::string::npos ? rest : rest.substr(0, open);
        long kills = open == std::string::npos ? 0 : strtol(rest.c_str() + open + 2, nullptr, 10);
        said.push_back("Kill sheet: " + path + ", " + std::to_string(kills) +
                       " kills numbered as the panel steps through them.");
    } else if (Has(line, "HUD: kill sheet already there, kept as it is: ")) {
        const char* label = "HUD: kill sheet already there, kept as it is: ";
        said.push_back("Kill sheet: " + line.substr(line.find(label) + strlen(label)) +
                       " is there already, kept as it is. Delete or rename it for a new one.");
    } else if (Has(line, "HUD: kill sheet not written: ")) {
        const char* label = "HUD: kill sheet not written: ";
        said.push_back("No kill sheet: " + line.substr(line.find(label) + strlen(label)));
    } else if (Has(line, "HUD: follow: player ") && Has(line, " (HUD_FOLLOW_PLAYER)")) {
        // "HUD: follow: player 76561198000000001 (HUD_FOLLOW_PLAYER)"
        size_t at = line.find("HUD: follow: player ") + strlen("HUD: follow: player ");
        followPlayer_ = line.substr(at, line.find(' ', at) - at);
    } else if (Has(line, "HUD: follow: player ") && !IsFollowedPlayer(line)) {
        // Someone a jump made the camera follow.
    } else if (Has(line, "HUD: follow: player ") && Has(line, " is in this demo") && !hasSaidFollowPresent_) {
        hasSaidFollowPresent_ = true;
        // "The followed player": the same words whether that's you or someone set with --player. Said even after
        // "isn't in this demo": a player can join a demo recorded on the server late.
        said.push_back(std::string(hasSaidFollowMissing_ ? "The followed player has joined the demo after all"
                                                         : "The followed player is in this demo") +
                       ": the camera stays on them, also after a death or a seek. Switch to someone else while "
                       "they're alive to follow them instead.");
    } else if (Has(line, "HUD: follow: player ") && Has(line, "isn't in this demo") && !hasSaidFollowPresent_ &&
               !hasSaidFollowMissing_) {
        hasSaidFollowMissing_ = true;
        said.push_back("The followed player isn't in this demo: the camera is left as CS2 sets it.");
    }

    // "HUD panel: 26.6 us average, ..." and "HUD update: 140.2 us average, ... frames, 0 unreadable probes".
    auto microsecondsAfter = [&](const char* label, double* value) {
        const char* at = strstr(line.c_str(), label);
        if (at == nullptr) {
            return false;
        }
        char* end = nullptr;
        *value = strtod(at + strlen(label), &end);
        return end != at + strlen(label) && strncmp(end, " us average", 11) == 0;
    };
    double microseconds = 0.0;
    if (microsecondsAfter("HUD panel: ", &microseconds)) {
        panelMicroseconds_ = microseconds;
    }
    if (microsecondsAfter("HUD update: ", &microseconds)) {
        updateMicroseconds_ = microseconds;
        const char* frames = strstr(line.c_str(), " frames, ");
        if (frames != nullptr) {
            const char* number = frames + strlen(" frames, ");
            char* end = nullptr;
            long probes = strtol(number, &end, 10);
            if (end != number && strncmp(end, " unreadable probes", 18) == 0) {
                unreadableProbes_ += (int)probes;
            }
        }
    }
    return said;
}

std::string HudLogWatch::CostLine() const {
    if (panelMicroseconds_ < 0.0 && updateMicroseconds_ < 0.0) {
        return "";
    }
    char line[200];
    snprintf(line, sizeof(line),
             "HUD cost per frame: %.0f \xC2\xB5s drawing the panel, %.0f \xC2\xB5s reading the game (a frame at 144 "
             "fps is 6,944 \xC2\xB5s); unreadable memory reads: %d.",
             panelMicroseconds_ > 0.0 ? panelMicroseconds_ : 0.0, updateMicroseconds_ > 0.0 ? updateMicroseconds_ : 0.0,
             unreadableProbes_);
    return line;
}

std::string Cs2PatchVersion(const std::string& steamInf) {
    std::stringstream lines(steamInf);
    std::string line;
    while (std::getline(lines, line)) {
        if (line.rfind("PatchVersion=", 0) == 0) {
            return Trim(line.substr(strlen("PatchVersion=")));
        }
    }
    return "";
}

int CompareVersions(const std::string& a, const std::string& b) {
    std::stringstream left(a);
    std::stringstream right(b);
    std::string x, y;
    while (true) {
        bool hasX = (bool)std::getline(left, x, '.');
        bool hasY = (bool)std::getline(right, y, '.');
        if (!hasX && !hasY) {
            return 0;
        }
        long numberX = hasX ? strtol(x.c_str(), nullptr, 10) : 0;
        long numberY = hasY ? strtol(y.c_str(), nullptr, 10) : 0;
        if (numberX != numberY) {
            return numberX < numberY ? -1 : 1;
        }
    }
}

std::string Cs2VersionLine(const std::string& version, const std::string& checked) {
    if (version.empty()) {
        return "";
    }
    int order = CompareVersions(version, checked);
    if (order > 0) {
        return "CS2 " + version + " is newer than " + checked +
               ", the last version this release was checked on. If a number on the panel looks wrong, look for a "
               "newer cs-demo-ui.";
    }
    if (order == 0) {
        return "CS2 " + version + ": the version this release was checked on.";
    }
    return "CS2 " + version + " (this release was checked on " + checked + ").";
}

// Numbers with more than 2 decimals to 2: CS2 saves a slider's float as "0.6274510025978088" (in game, 5 Nov 2026),
// which reads as noise in the window.
static std::string ShortDecimals(const std::string& value) {
    std::string out;
    size_t i = 0;
    while (i < value.size()) {
        size_t end = i;
        while (end < value.size() && (isdigit((unsigned char)value[end]) || value[end] == '.' || value[end] == '-')) {
            end++;
        }
        if (end == i) {
            out += value[i++];
            continue;
        }
        std::string number = value.substr(i, end - i);
        size_t dot = number.find('.');
        char* parsed = nullptr;
        double x = strtod(number.c_str(), &parsed);
        if (dot != std::string::npos && number.size() - dot - 1 > 2 && parsed == number.c_str() + number.size()) {
            char shorter[32];
            snprintf(shorter, sizeof(shorter), "%.2f", x);
            number = shorter;
        }
        out += number;
        i = end;
    }
    return out;
}

std::vector<std::string> HudSettingsIn(const std::string& json) {
    static const char* const kNames[] = {"csdm_buttons_overlay",
                                         "hud_graph_seconds",
                                         "hud_key_lanes",
                                         "hud_keyboard",
                                         "hud_keys_pos",
                                         "hud_buttons_pos",
                                         "hud_steps",
                                         "hud_kills_of_player",
                                         "hud_replay_buttons",
                                         "hud_hit_marks",
                                         "hud_punch",
                                         "hud_shot_details",
                                         "csdm_overlay_scale",
                                         "csdm_overlay_background_opacity"};
    std::vector<std::string> settings;
    for (const char* name : kNames) {
        std::string key = std::string("\"") + name + "\"";
        size_t at = json.find(key);
        if (at == std::string::npos) {
            continue;
        }
        size_t colon = json.find(':', at + key.size());
        if (colon == std::string::npos) {
            continue;
        }
        size_t from = json.find_first_not_of(" \t\r\n", colon + 1);
        if (from == std::string::npos) {
            continue;
        }
        size_t close = json[from] == '[' ? json.find(']', from) : std::string::npos;
        size_t to = close != std::string::npos ? close + 1 : json.find_first_of(",}\n", from);
        std::string value = Trim(json.substr(from, to == std::string::npos ? std::string::npos : to - from));
        // CS2 writes an array over several lines (in game, 6 Nov 2026): on one, "[0.51, 0.88]".
        std::string flat;
        for (char c : value) {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                if (!flat.empty() && flat.back() != ' ' && flat.back() != '[') {
                    flat += ' ';
                }
                continue;
            }
            if (c == ']' && !flat.empty() && flat.back() == ' ') {
                flat.pop_back();
            }
            flat += c;
        }
        settings.push_back(std::string(name) + " " + ShortDecimals(flat));
    }
    return settings;
}
