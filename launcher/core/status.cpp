#include "status.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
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
    {kHudFeatureWeapon, "the weapon, so no limit"},
    {kHudFeatureShots, "shots"},
    {kHudFeatureScope, "scoping"},
    {kHudFeatureHits, "hits"},
    {kHudFeatureGround, "jumps"},
    {kHudFeatureSpeed, "the exact speed, only an estimate"},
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
        said.push_back({kEventWarning, "The HUD is off: this CS2 needs a newer cs-demo-ui."});
    } else if (Has(line, std::string(kHudLogFieldsOff) + kHudFeaturePlayers) || Has(line, kHudLogSchemaMissing)) {
        if (!hasSaidPlayers_) {
            hasSaidPlayers_ = true;
            said.push_back({kEventWarning, "The panel stays empty: this CS2 needs a newer cs-demo-ui."});
        }
    } else if (Has(line, kHudLogFieldsOff) && !hasSaidFields_) {
        hasSaidFields_ = true;
        std::stringstream words(After(line, kHudLogFieldsOff));
        std::string word;
        std::string features;
        while (std::getline(words, word, ',')) {
            features += (features.empty() ? "" : ", ") + FeatureWords(Trim(word));
        }
        said.push_back({kEventWarning, "The panel can't show " + features + ": this CS2 needs a newer cs-demo-ui."});
    } else if (Has(line, kHudLogBadShotsIndexed) && !hasSaidBadShots_) {
        hasSaidBadShots_ = true;
        said.push_back({kEventStep,
                        "\xE2\x97\x81 BAD SHOT \xE2\x96\xB7 above the panel now steps through the moving shots of "
                        "the player on screen in their duels."});
    } else if (Has(line, kHudLogKillsIndexed) && !hasSaidKills_) {
        hasSaidKills_ = true;
        long kills = strtol(After(line, kHudLogKillsIndexed).c_str(), nullptr, 10);
        said.push_back({kEventStep, std::to_string(kills) +
                                        " kills in the match: to step through them, pick STEP THROUGH: KILLS in the "
                                        "panel's menu (\xE2\x89\xA1). Save kill sheet there lists them in a "
                                        "spreadsheet."});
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
                             "someone alive to follow them instead."});
    } else if (Has(line, kHudLogFollowIsNotIn) && !hasSaidFollowPresent_ && !hasSaidFollowMissing_) {
        hasSaidFollowMissing_ = true;
        said->push_back({kEventWarning, "The followed player isn't in this demo: the camera is left to CS2."});
    }
}

std::string KillSheetSentence(KillSheetResult result, const std::string& path, int kills, const std::string& error) {
    switch (result) {
        case KillSheetResult::Written:
        case KillSheetResult::WrittenToFallback:
            return "Kill sheet saved: " + path + ". Its " + std::to_string(kills) +
                   " kills have the numbers \xE2\x97\x81 KILL \xE2\x96\xB7 shows.";
        case KillSheetResult::AlreadyThere:
            return "Kill sheet already saved: " + path + ". Delete or rename it for a new one.";
        default:
            return "Kill sheet not saved: " + error + ".";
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
    if (CompareVersions(version, checked) <= 0) {
        return "";
    }
    return "CS2 " + version + " is newer than this cs-demo-ui knows (" + checked +
           "). If a number on the panel looks wrong, look for a newer cs-demo-ui.";
}

std::string PluginBlockedLine(const std::string& file, const std::string& policy, const std::string& game) {
    if (policy == "VerifiedAndReputableDesktop") {
        return "Error: Windows' Smart App Control blocked the HUD (" + file +
               ") because cs-demo-ui isn't signed yet, so " + game +
               " was closed. cs-demo-ui can't run while Smart App Control is on.";
    }
    return "Error: Windows blocked the HUD (" + file + ", policy \"" + policy + "\"), so " + game + " was closed.";
}
