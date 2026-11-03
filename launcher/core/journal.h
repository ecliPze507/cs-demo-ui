#pragma once

// The launcher's record of one session, written before it touches the game folder and deleted once that folder is
// clean again. Instead of a whole-file backup of gameinfo.gi it keeps hashes and the inserted line, so restoring never
// overwrites changes Steam made meanwhile. Any journal still present at the next start names a folder to sweep.

#include <string>

struct Journal {
    std::string sessionId;
    std::string gameRoot;        // UTF-8; the folder holding game\bin\win64\cs2.exe
    std::string gameinfoBefore;  // SHA-256 (hex) of gameinfo.gi before the session line went in
    std::string gameinfoAfter;   // SHA-256 (hex) with the session line
    std::string insertedLine;    // the line itself, without its line ending
    std::string pluginSha256;    // SHA-256 (hex) of the server.dll copied in
};

std::string SerializeJournal(const Journal& journal);

// Accepts what SerializeJournal writes; unknown keys are ignored so newer launchers can add fields.
bool ParseJournal(const std::string& text, Journal* journal, std::string* error);
