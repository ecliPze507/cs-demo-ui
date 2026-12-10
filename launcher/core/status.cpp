#include "status.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <nlohmann/json.hpp>
#include <sstream>

#include "events.h"
#include "hud_contract.h"
#include "text.h"

namespace {

bool Has(const std::string& line, const std::string& text) { return line.find(text) != std::string::npos; }

std::string After(const std::string& line, const char* label) { return line.substr(line.find(label) + strlen(label)); }

const struct {
    const char* word;
    const char* words;
} kFeatures[] = {
    {kHudFeatureWeapon, "which weapon is out (no limit)"},
    {kHudFeatureShots, "shots"},
    {kHudFeatureScope, "scoping (a scoped gun's state and shots read unknown)"},
    {kHudFeatureHits, "hits (no hit marks or \"tagged\")"},
    {kHudFeatureGround, "on the ground or in the air (read unknown)"},
    {kHudFeatureSpeed, "the demo's speed (estimated from movement instead)"},
};

std::string FeatureWords(const std::string& word) {
    for (const auto& feature : kFeatures) {
        if (word == feature.word) {
            return feature.words;
        }
    }
    return word;
}

}  // namespace

std::vector<EventLine> HudLogWatch::Feed(const std::string& text) {
    std::vector<EventLine> said;
    partial_ += text;
    size_t start = 0;
    size_t end;
    while ((end = partial_.find('\n', start)) != std::string::npos) {
        std::string line = partial_.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        for (const EventLine& sentence : SentencesFor(line)) {
            said.push_back(sentence);
        }
        start = end + 1;
    }
    partial_.erase(0, start);
    return said;
}

bool HudLogWatch::IsFollowedPlayer(const std::string& line) const {
    return followPlayer_.empty() || Has(line, kHudLogFollowPlayer + followPlayer_ + " ");
}

std::vector<EventLine> HudLogWatch::SentencesFor(const std::string& line) {
    std::vector<EventLine> said;
    if (Has(line, kHudLogFirstFrame) && !hasSaidRunning_) {
        hasSaidRunning_ = true;
        said.push_back({kEventHud, "The HUD is running in CS2."});
    } else if (Has(line, kHudLogInactive) && !hasSaidInactive_) {
        hasSaidInactive_ = true;
        said.push_back({kEventWarning,
                        "The HUD is off for this session: this CS2 version changed what the plugin hooks into. Look "
                        "for a newer cs-demo-ui."});
    } else if (Has(line, std::string(kHudLogFieldsOff) + kHudFeaturePlayers) || Has(line, kHudLogSchemaMissing)) {
        if (!hasSaidPlayers_) {
            hasSaidPlayers_ = true;
            said.push_back({kEventWarning,
                            "CS2 update: the HUD can't read the players, so the panel stays empty. Look for a newer "
                            "cs-demo-ui."});
        }
    } else if (Has(line, kHudLogFieldsOff) && !hasSaidFields_) {
        hasSaidFields_ = true;
        std::stringstream words(After(line, kHudLogFieldsOff));
        std::string word;
        std::string features;
        while (std::getline(words, word, ',')) {
            features += (features.empty() ? "" : ", ") + FeatureWords(Trim(word));
        }
        said.push_back({kEventWarning, "CS2 update: the HUD can't read " + features +
                                           ". The panel's top line says what's off. Look for a newer cs-demo-ui."});
    } else if (Has(line, kHudLogBadShotsIndexed) && !hasSaidBadShots_) {
        hasSaidBadShots_ = true;
        said.push_back({kEventStep,
                        "Bad shots indexed for the whole demo: with the cursor out, \xE2\x97\x81 \xE2\x96\xB7 in the "
                        "panel's menu (\xE2\x89\xA1, top right) step through the bad shots of the player on screen in "
                        "duels: rifle and Deagle shots in the 2 s before a kill or death."});
    } else if (Has(line, kHudLogKillsIndexed) && !hasSaidKills_) {
        hasSaidKills_ = true;
        long kills = strtol(After(line, kHudLogKillsIndexed).c_str(), nullptr, 10);
        said.push_back({kEventStep, "Kills indexed: " + std::to_string(kills) +
                                        " in the match. To step through them instead of the bad shots, pick STEP "
                                        "THROUGH: KILLS in the same menu. Write kill sheet there makes a spreadsheet "
                                        "of them next to the demo."});
    } else if (Has(line, kHudLogKillSheetWritten)) {
        std::string rest = After(line, kHudLogKillSheetWritten);
        size_t open = rest.rfind(" (");
        std::string path = open == std::string::npos ? rest : rest.substr(0, open);
        int kills = open == std::string::npos ? 0 : (int)strtol(rest.c_str() + open + 2, nullptr, 10);
        said.push_back({kEventStep, KillSheetSentence(KillSheetResult::Written, path, kills, "")});
    } else if (Has(line, kHudLogKillSheetKept)) {
        said.push_back(
            {kEventStep, KillSheetSentence(KillSheetResult::AlreadyThere, After(line, kHudLogKillSheetKept), 0, "")});
    } else if (Has(line, kHudLogKillSheetFailed)) {
        said.push_back(
            {kEventStep, KillSheetSentence(KillSheetResult::Failed, "", 0, After(line, kHudLogKillSheetFailed))});
    } else if (Has(line, kHudLogFollowPlayer)) {
        FollowLine(line, &said);
    }

    auto microsecondsAfter = [&](const char* label, double* value) {
        const char* at = strstr(line.c_str(), label);
        if (at == nullptr) {
            return false;
        }
        char* end = nullptr;
        *value = strtod(at + strlen(label), &end);
        return end != at + strlen(label) && strncmp(end, kHudLogAverage, strlen(kHudLogAverage)) == 0;
    };
    double microseconds = 0.0;
    if (microsecondsAfter(kHudLogPanelCost, &microseconds)) {
        panelMicroseconds_ = microseconds;
    }
    if (microsecondsAfter(kHudLogUpdateCost, &microseconds)) {
        updateMicroseconds_ = microseconds;
        const char* frames = strstr(line.c_str(), kHudLogFrames);
        if (frames != nullptr) {
            const char* number = frames + strlen(kHudLogFrames);
            char* end = nullptr;
            long probes = strtol(number, &end, 10);
            if (end != number && strncmp(end, kHudLogProbes, strlen(kHudLogProbes)) == 0) {
                unreadableProbes_ += (int)probes;
            }
        }
    }
    return said;
}

void HudLogWatch::FollowLine(const std::string& line, std::vector<EventLine>* said) {
    if (Has(line, " (" + std::string(kHudEnvFollowPlayer) + ")")) {
        std::string rest = After(line, kHudLogFollowPlayer);
        followPlayer_ = rest.substr(0, rest.find(' '));
        return;
    }
    if (!IsFollowedPlayer(line)) {
        return;
    }
    if (Has(line, kHudLogFollowIsIn) && !hasSaidFollowPresent_) {
        hasSaidFollowPresent_ = true;
        said->push_back(
            {kEventStep, std::string(hasSaidFollowMissing_ ? "The followed player has joined the demo after all"
                                                           : "The followed player is in this demo") +
                             ": the camera stays on them, also after a death or a seek. Switch to "
                             "someone else while they're alive to follow them instead."});
    } else if (Has(line, kHudLogFollowIsNotIn) && !hasSaidFollowPresent_ && !hasSaidFollowMissing_) {
        hasSaidFollowMissing_ = true;
        said->push_back({kEventWarning, "The followed player isn't in this demo: the camera is left as CS2 sets it."});
    }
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

std::string KillSheetSentence(KillSheetResult result, const std::string& path, int kills, const std::string& error) {
    switch (result) {
        case KillSheetResult::Written:
        case KillSheetResult::WrittenToFallback:
            return "Kill sheet: " + path + ", " + std::to_string(kills) +
                   " kills numbered as the panel steps through them.";
        case KillSheetResult::AlreadyThere:
            return "Kill sheet: " + path + " is there already, kept as it is. Delete or rename it for a new one.";
        default:
            return "No kill sheet: " + error + ".";
    }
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

std::string PluginBlockedLine(const std::string& file, const std::string& policy, const std::string& game) {
    std::string after = " " + game + " hangs on that, so it was closed.";
    if (policy == "VerifiedAndReputableDesktop") {
        return "Error: Windows Smart App Control blocked " + file +
               ", the panel's file, because it isn't code-signed yet." + after +
               " Until the files are signed, cs-demo-ui doesn't run with Smart App Control on.";
    }
    return "Error: Windows blocked " + file + ", the panel's file (code integrity policy \"" + policy + "\")." + after;
}

static std::string SettingText(const nlohmann::json& value) {
    if (value.is_array()) {
        std::string text;
        for (const nlohmann::json& item : value) {
            text += (text.empty() ? "" : ", ") + SettingText(item);
        }
        return "[" + text + "]";
    }
    std::string text = value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    size_t dot = text.find('.');
    if (value.is_number_float() && dot != std::string::npos && text.size() - dot - 1 > 2 &&
        text.find_first_not_of("0123456789", dot + 1) == std::string::npos) {
        char shorter[32];
        snprintf(shorter, sizeof(shorter), "%.2f", value.get<double>());
        return shorter;
    }
    return text;
}

std::vector<std::string> HudSettingsIn(const std::string& json) {
    std::vector<std::string> settings;
    nlohmann::json parsed = nlohmann::json::parse(json, nullptr, false);
    if (!parsed.is_object()) {
        return settings;
    }
    for (const char* name : kHudShownSettings) {
        auto value = parsed.find(name);
        if (value != parsed.end()) {
            settings.push_back(std::string(name) + " " + SettingText(*value));
        }
    }
    return settings;
}
