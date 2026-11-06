#pragma once

#include <string>

// Where the kill sheet (plugin/cs2-server-plugin/hud_kill_sheet.h) goes and how it's written. Written next to the demo
// when asked for (the panel's menu, ≡: "Write kill sheet"; hud-launcher --sheet for many demos), never over one that
// exists: it holds the viewer's notes. Shared by the plugin and the launcher; all but WriteKillSheetFile is pure, for
// the unit tests.

// Next to the demo: C:\demos\match.dem gives C:\demos\match.kills.xlsx.
std::wstring KillSheetPathFor(const std::wstring& demo);
// Where a sheet goes when the demo's folder can't be written: sheets in the data folder (HudDataFolder). Empty without
// a data folder: no fallback.
std::wstring KillSheetFallbackFolder(const std::wstring& dataFolder);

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
