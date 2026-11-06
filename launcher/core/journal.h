#pragma once

// The launcher's record of one session, written before it touches the game folder and deleted once that folder is
// clean again. Any journal still there at the next start names a folder to sweep.
//
// Earlier launchers also wrote session, gameinfo_after, inserted_line and plugin_sha256, which nothing read. Unknown
// keys are ignored, so their journals still parse, and they parse these.

#include <string>

struct Journal {
    std::string gameRoot;        // UTF-8; the folder holding game\bin\win64\cs2.exe
    std::string gameinfoBefore;  // SHA-256 (hex) of gameinfo.gi before the session line went in
};

std::string SerializeJournal(const Journal& journal);
bool ParseJournal(const std::string& text, Journal* journal, std::string* error);
