#pragma once

#include <string>

#include "hud_history_file.h"
#include "hud_kills.h"
#include "xlsx.h"

// The kill sheet (kill review, 6 Nov 2026): one row per kill in the match, numbered as the panel's kill steps count
// them (hud_kills.h), with what the panel's rules say about both players' shots in the fight, and two empty columns for
// the viewer's own call and notes. A video maker counts by hand how often a kill came from an inaccurate shot, kill by
// kill, at several skill levels; the sheet is where he writes it down, and the filled-in column is his stat. Where it
// goes and how it's written: shared/kill_sheet.h. Pure, for the unit tests.

// The sheet's rows from the file's review (HudReviewFile, with its kills): players' names from the file.
XlsxSheet KillSheetFor(const HudHistoryFile& file, const HudFileReview& fileReview);

// A shot's verdict as the sheet writes it: the panel's word in lower case ("accurate", "at limit").
std::string HudKillSheetWord(HudShotVerdict verdict);

// Reviews the whole file and makes the sheet. False, with why, when the file has no kill table or can't be read.
bool BuildKillSheet(const HudHistoryFile& file, XlsxSheet* sheet, int* kills, std::string* error);
