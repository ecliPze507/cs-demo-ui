#pragma once

// The one line cs-demo-ui adds to game/csgo/gameinfo.gi for a session, and how to add and remove it.
//
// Pure string code on the file's raw bytes, shared by the launcher (install, restore, sweep) and the plugin (early
// removal in Connect). Removing the line gives back the original file byte for byte, and leaves anything else that
// changed meanwhile (a Steam update) alone.

#include <string>

// The plugin's folder under game/csgo. Differs from CS Demo Manager's "csdm" so neither tool cleans up the other's.
constexpr const char* kSessionFolder = "cs_demo_ui";
// Ends every line cs-demo-ui adds. Any line carrying it is ours to remove.
constexpr const char* kSessionMarker = "// cs-demo-ui session";
// Written next to gameinfo.gi, then renamed over it, so a crash never leaves a half-written file.
constexpr const char* kGameinfoTempSuffix = ".cs-demo-ui.tmp";

// Adds "<indent>Game<TAB>csgo/cs_demo_ui<TAB>// cs-demo-ui session <id>" directly above the first "Game csgo" line of
// the SearchPaths block, with that line's indent and line ending, so the plugin's folder is searched first.
// sessionId may hold only letters, digits and '-'. Fails if a session line is already there (sweep first).
bool InsertSessionLine(const std::string& content, const std::string& sessionId, std::string* result,
                       std::string* insertedLine, std::string* error);

// Removes every line cs-demo-ui added: lines with the marker, and any search path pointing at csgo/cs_demo_ui.
// Returns how many lines were removed; *result is the content without them.
int RemoveSessionLines(const std::string& content, std::string* result);

bool HasSessionLine(const std::string& content);

// CS Demo Manager's own search path line ("Game csgo/csdm"). Its plugin would load ahead of ours.
bool HasCsdmLine(const std::string& content);
