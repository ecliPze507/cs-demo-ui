#pragma once

#include <string>
#include <vector>

#include "events.h"
#include "kill_sheet.h"

class HudLogWatch {
   public:
    std::vector<EventLine> Feed(const std::string& text);
    std::string CostLine() const;

   private:
    std::vector<EventLine> SentencesFor(const std::string& line);
    void FollowLine(const std::string& line, std::vector<EventLine>* said);
    bool IsFollowedPlayer(const std::string& line) const;

    std::string partial_;
    bool hasSaidRunning_ = false;
    bool hasSaidInactive_ = false;
    bool hasSaidPlayers_ = false;
    bool hasSaidFields_ = false;
    bool hasSaidBadShots_ = false;
    bool hasSaidKills_ = false;
    bool hasSaidFollowPresent_ = false;
    bool hasSaidFollowMissing_ = false;
    std::string followPlayer_;
    double panelMicroseconds_ = -1.0;
    double updateMicroseconds_ = -1.0;
    int unreadableProbes_ = 0;
};

std::string KillSheetSentence(KillSheetResult result, const std::string& path, int kills, const std::string& error);

std::string Cs2PatchVersion(const std::string& steamInf);
int CompareVersions(const std::string& a, const std::string& b);
std::string Cs2VersionLine(const std::string& version, const std::string& checked);

// policy: the code integrity policy's name, as Windows logs it.
std::string PluginBlockedLine(const std::string& file, const std::string& policy, const std::string& game);

std::vector<std::string> HudSettingsIn(const std::string& json);
