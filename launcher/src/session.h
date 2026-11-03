#pragma once

// Installing the plugin into one CS2 folder for one session, and removing every trace of it again.
//
// Order of an install: journal first, then the DLL, then the gameinfo.gi line. A crash at any point leaves a journal,
// and the next start (or --restore) sweeps that folder. Clean-up removes only what cs-demo-ui added.

#include <functional>
#include <string>
#include <vector>

#include "journal.h"

struct GamePaths {
    std::wstring root;          // the folder holding game\bin\win64\cs2.exe
    std::wstring binFolder;     // game\bin\win64: working folder, and where the plugin writes its log
    std::wstring exe;           // game\bin\win64\cs2.exe
    std::wstring gameinfo;      // game\csgo\gameinfo.gi
    std::wstring gameinfoTemp;  // written, then renamed over gameinfo.gi
    std::wstring pluginFolder;  // game\csgo\cs_demo_ui
    std::wstring pluginBin;     // game\csgo\cs_demo_ui\bin
    std::wstring pluginDll;     // game\csgo\cs_demo_ui\bin\server.dll
    std::wstring pluginMovie;   // game\csgo\cs_demo_ui\movie, where startmovie writes (the first Game search path)
    std::wstring csdmFolder;    // game\csgo\csdm, CS Demo Manager's plugin folder
};

GamePaths MakeGamePaths(const std::wstring& root);

using SayFn = std::function<void(const std::string&)>;

struct SessionEnv {
    std::wstring journalFolder;  // %LOCALAPPDATA%\cs-demo-ui\sessions
    // Where startmovie recordings are moved before the plugin folder goes: Videos\cs-demo-ui, or hud-launcher.ini's
    // "recordings". Empty: recordings stay where they are, and so does the plugin folder.
    std::wstring recordingsFolder;
    SayFn say;
};

// Whether the folder holds anything cs-demo-ui adds: a session line, the plugin folder or a temp file.
bool HasLeftovers(const GamePaths& paths);

// CS Demo Manager's "Game csgo/csdm" line is in gameinfo.gi: its plugin would load ahead of ours.
bool HasCsdmInstall(const GamePaths& paths);

struct InstalledSession {
    std::string id;
    std::wstring journalPath;
    Journal journal;
};

// Checks pluginSource against expectedSha256 (hex, any case), then installs. On failure, *error says why and the
// caller must run CleanUpGameFolder. The folder must have no leftovers.
bool InstallSession(const GamePaths& paths, const std::wstring& pluginSource, const std::string& expectedSha256,
                    const SessionEnv& env, InstalledSession* session, std::string* error);

struct CleanupResult {
    bool clean = false;           // no session line and no plugin folder left
    int linesRemoved = 0;
    bool folderRemoved = false;
    bool dllLocked = false;       // server.dll couldn't be deleted: something still has it loaded
    bool matchesOriginal = true;  // gameinfo.gi is byte-identical to before the session (when a journal says)
    int recordingsSaved = 0;      // startmovie recordings moved to SessionEnv::recordingsFolder
    std::string problem;          // why it isn't clean
};

// Removes the session line(s), the plugin folder and stale temp files from one folder, retrying a locked server.dll
// for up to lockWaitSeconds. Deletes that folder's journals once it is clean.
//
// startmovie recordings in the plugin folder are moved to env.recordingsFolder first. When that fails, the folder
// stays, without server.dll and without the line CS2 would load it through, so the next start can try again.
CleanupResult CleanUpGameFolder(const GamePaths& paths, const SessionEnv& env, int lockWaitSeconds);

// Game folders named by journals of earlier sessions that didn't finish cleaning up.
std::vector<std::wstring> JournaledGameRoots(const SessionEnv& env);

// A new session id: local date and time plus the process id, e.g. 20261103-142501-8124.
std::string MakeSessionId();
