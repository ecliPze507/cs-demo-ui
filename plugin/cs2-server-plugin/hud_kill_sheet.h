#pragma once

#include <string>

#include "hud_history_file.h"
#include "hud_kills.h"
#include "xlsx.h"

XlsxSheet KillSheetFor(const HudHistoryFile& file, const HudFileReview& fileReview);

std::string HudKillSheetWord(HudShotVerdict verdict);

bool BuildKillSheet(const HudHistoryFile& file, XlsxSheet* sheet, int* kills, std::string* error);
