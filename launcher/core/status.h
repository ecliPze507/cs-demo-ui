#pragma once

// What hud-launcher says in its window while CS2 runs (UX pass, 5 Nov 2026). The window is open the whole session and
// works with the developer console off, so it's where the player learns what the plugin can't show on the panel:
// that the HUD is running at all, what a CS2 update broke, and what the HUD cost.

#include <string>
#include <vector>

#include "kill_sheet.h"

// Reads the plugin's csdm.log as it grows (any chunks) and turns the lines that matter (hud_contract.h) into plain
// sentences.
class HudLogWatch {
   public:
    // New text from the log; returns the sentences to print, in order. Each is said once per session.
    std::vector<std::string> Feed(const std::string& text);
    // The HUD's cost per frame, from the plugin's last cost lines: empty when it never logged one.
    std::string CostLine() const;

   private:
    std::vector<std::string> Line(const std::string& line);
    void FollowLine(const std::string& line, std::vector<std::string>* said);
    // A "HUD: follow: player <id> ..." line about followPlayer_ (any, while it isn't known).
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
    // The player the launcher asked the camera to follow ("... (HUD_FOLLOW_PLAYER)"). A jump to someone else's shot or
    // kill makes the camera follow them, and the lines about them aren't about this one (in game, 6 Nov 2026: "The
    // followed player has joined the demo after all" after a jump to a kill in a pro demo). Empty: not logged yet.
    std::string followPlayer_;
    double panelMicroseconds_ = -1.0;
    double updateMicroseconds_ = -1.0;
    int unreadableProbes_ = 0;
};

// The sentence about a kill sheet, the panel's menu's or --sheet's: written to path with this many kills (either
// place), kept as it is at path, or not written, and why.
std::string KillSheetSentence(KillSheetResult result, const std::string& path, int kills, const std::string& error);

// "1.41.9.6" from steam.inf's PatchVersion line; empty when there's none.
std::string Cs2PatchVersion(const std::string& steamInf);
// Compares dotted versions number by number: -1, 0 or 1. A missing number counts as 0.
int CompareVersions(const std::string& a, const std::string& b);
// The line about the CS2 version: this release was checked on `checked`; empty when the version isn't known.
std::string Cs2VersionLine(const std::string& version, const std::string& checked);

// The panel's settings in csdm_settings.json (kHudShownSettings), "name value" each, for the window: where to change
// them without the console. Empty when the file isn't JSON.
std::vector<std::string> HudSettingsIn(const std::string& json);
