#pragma once

#include <string>
#include <vector>

#include "hud_history_file.h"
#include "hud_kills.h"
#include "xlsx.h"

// The kill sheet (kill review, 6 Nov 2026): one row per kill in the match, numbered as the panel's kill steps count
// them (hud_kills.h), with what the panel's rules say about both players' shots in the fight, and two empty columns for
// the viewer's own call and notes. A video maker counts by hand how often a kill came from an inaccurate shot, kill by
// kill, at several skill levels; the sheet is where he writes it down, and the filled-in column is his stat. Written
// next to the demo when asked for (the panel's menu, ≡: "Write kill sheet"; hud-launcher --sheet for many demos), never
// over one that exists: it holds his notes. Shared by the plugin and the launcher; all but WriteKillSheetFile is pure,
// for the unit tests.

// The columns, for the tests and the docs.
enum KillSheetColumn : int {
    kKillSheetNumber,
    kKillSheetRound,
    kKillSheetClock,
    kKillSheetKiller,
    kKillSheetVictim,
    kKillSheetWeapon,
    kKillSheetHow,
    kKillSheetDistance,
    kKillSheetKillerShot,
    kKillSheetKillerTiming,
    kKillSheetKillerShots,
    kKillSheetVictimShot,
    kKillSheetVictimFirstShot,
    kKillSheetTick,
    kKillSheetCall,
    kKillSheetNotes,
    kKillSheetColumns,
};

// The answers the call column offers; anything else can still be typed.
extern const char* const kKillSheetCalls[3];

// The sheet's rows from the reviewed kills (HudReviewKills): players' names from the file.
XlsxSheet KillSheetFor(const HudHistoryFile& file, const std::vector<HudKillReview>& reviews);

// Reads the whole file (the kill table, every player's bursts by the panel's rules) and makes the sheet. False, with
// why, when the file has no kill table or can't be read.
bool BuildKillSheet(const HudHistoryFile& file, XlsxSheet* sheet, int* kills, std::string* error);

// Next to the demo: C:\demos\match.dem gives C:\demos\match.kills.xlsx.
std::wstring KillSheetPathFor(const std::wstring& demo);
// Where a sheet goes when the demo's folder can't be written: %LOCALAPPDATA%\cs-demo-ui\sheets.
std::wstring KillSheetFallbackFolder(const std::wstring& localAppData);

enum class KillSheetResult { Written, WrittenToFallback, AlreadyThere, Failed };
struct KillSheetWrite {
    KillSheetResult result = KillSheetResult::Failed;
    std::wstring path;  // where it is: written, or the one already there
    std::string error;  // why it failed
};
// Writes the sheet at path, or in fallbackFolder (made if it's missing) where path's folder can't be written. A sheet
// already at either place is kept as it is, and nothing ever replaces a file: written in full under another name, then
// renamed into place only if nothing has appeared there meanwhile.
KillSheetWrite WriteKillSheetFile(const std::wstring& path, const std::wstring& fallbackFolder,
                                  const std::string& bytes);
// UTF-8, for logs and the launcher's window.
std::string KillSheetUtf8(const std::wstring& text);
