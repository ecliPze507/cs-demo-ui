#pragma once

#include <string>
#include <vector>

#include "kill_sheet.h"

class HudLogWatch {
   public:
    std::vector<std::string> Feed(const std::string& text);
    std::string CostLine() const;

   private:
    std::vector<std::string> Line(const std::string& line);
    void FollowLine(const std::string& line, std::vector<std::string>* said);
    bool IsFollowedPlayer(const std::string& line) const;

    std::string partial_;
    bool hasSaidRunning_ = false;
    bool hasSaidInactive_ = false;
    bool hasSaidPlayers_ = false;
    bool hasSaidFields_ = false;
    bool hasSaidIndexed_ = false;
    bool hasSaidKills_ = false;
    bool hasSaidFollowPresent_ = false;
    bool hasSaidFollowMissing_ = false;
    std::string followPlayer_;
    double panelMicroseconds_ = -1.0;
    double updateMicroseconds_ = -1.0;
    int unreadableProbes_ = 0;
};

// The event kind of a sentence from HudLogWatch::Feed: hud, warning or step.
const char* LogSentenceKind(const std::string& sentence);

std::string KillSheetSentence(KillSheetResult result, const std::string& path, int kills, const std::string& error);

std::string Cs2PatchVersion(const std::string& steamInf);
int CompareVersions(const std::string& a, const std::string& b);
std::string Cs2VersionLine(const std::string& version, const std::string& checked);

std::vector<std::string> HudSettingsIn(const std::string& json);
