#pragma once

// Installing the plugin into one CS2 folder for one session, and removing every trace of it again.
//
// Order of an install: journal first, then the DLL, then the gameinfo.gi line. A crash at any point leaves a journal,
// and the next start (or --restore) sweeps that folder. Clean-up removes only what cs-demo-ui added.

#include <functional>
#include <string>
#include <vector>

struct GamePaths {
    std::wstring root;           // the folder holding game\bin\win64\cs2.exe
    std::wstring binFolder;      // game\bin\win64: CS2's working folder
    std::wstring exe;            // game\bin\win64\cs2.exe
    std::wstring log;            // game\bin\win64\csdm.log, the plugin's log
    std::wstring gameinfo;       // game\csgo\gameinfo.gi
    std::wstring gameinfoTemp;   // written, then renamed over gameinfo.gi
    std::wstring steamInf;       // game\csgo\steam.inf, with CS2's version
    std::wstring settings;       // game\csgo\cfg\csdm_settings.json, the panel's settings
    std::wstring pluginFolder;   // game\csgo\cs_demo_ui
    std::wstring pluginBin;      // game\csgo\cs_demo_ui\bin
    std::wstring pluginDll;      // game\csgo\cs_demo_ui\bin\server.dll
    std::wstring pluginDllTemp;  // written, then renamed to server.dll
    std::wstring pluginMovie;    // game\csgo\cs_demo_ui\movie, where startmovie writes (the first Game search path)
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

// Whether the folder holds anything cs-demo-ui adds: a session line, the plugin folder or the gameinfo.gi temp file.
bool HasLeftovers(const GamePaths& paths);

// CS Demo Manager's "Game csgo/csdm" line is in gameinfo.gi: its plugin would load ahead of ours.
bool HasCsdmInstall(const GamePaths& paths);

// Checks pluginSource against expectedSha256 (hex, any case), then installs. *sessionId: the id in the journal's name
// and the gameinfo.gi line. On failure, *error says why and the caller must run CleanUpGameFolder. The folder must
// have no leftovers, and the caller has checked HasCsdmInstall.
bool InstallSession(const GamePaths& paths, const std::wstring& pluginSource, const std::string& expectedSha256,
                    const SessionEnv& env, std::string* sessionId, std::string* error);

struct CleanupResult {
    bool clean = false;      // no leftovers (HasLeftovers)
    bool dllLocked = false;  // server.dll couldn't be deleted: something still has it loaded
    std::string problem;     // why it isn't clean
};

// Removes the session line(s), the plugin folder and the temp file from one folder, retrying a locked server.dll for
// up to lockWaitSeconds. Deletes that folder's journals once it is clean.
//
// startmovie recordings in the plugin folder are moved to env.recordingsFolder first. When that fails, the folder
// stays, without server.dll and without the line CS2 would load it through, so the next start can try again.
CleanupResult CleanUpGameFolder(const GamePaths& paths, const SessionEnv& env, int lockWaitSeconds);

// Game folders named by journals of earlier sessions that didn't finish cleaning up.
std::vector<std::wstring> JournaledGameRoots(const SessionEnv& env);

// The folders to clean before a session: each one a journal names, and `current` when it has leftovers.
std::vector<std::wstring> FoldersToSweep(const GamePaths& current, const SessionEnv& env);
