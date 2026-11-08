#pragma once

#include <functional>
#include <string>
#include <vector>

struct GamePaths {
    std::wstring root;
    std::wstring binFolder;
    std::wstring exe;
    std::wstring log;
    std::wstring gameinfo;
    std::wstring gameinfoTemp;
    std::wstring steamInf;
    std::wstring settings;
    std::wstring pluginFolder;
    std::wstring pluginBin;
    std::wstring pluginDll;
    std::wstring pluginDllTemp;
    std::wstring pluginMovie;
};

GamePaths MakeGamePaths(const std::wstring& root);

using SayFn = std::function<void(const std::string&)>;

struct SessionEnv {
    std::wstring journalFolder;
    std::wstring recordingsFolder;
    SayFn say;
};

bool HasLeftovers(const GamePaths& paths);

bool HasCsdmInstall(const GamePaths& paths);

bool InstallSession(const GamePaths& paths, const std::wstring& pluginSource, const std::string& expectedSha256,
                    const SessionEnv& env, std::string* sessionId, std::string* error);

struct CleanupResult {
    bool clean = false;
    bool dllLocked = false;
    std::string problem;
};

CleanupResult CleanUpGameFolder(const GamePaths& paths, const SessionEnv& env, int lockWaitSeconds);

std::vector<std::wstring> JournaledGameRoots(const SessionEnv& env);

std::vector<std::wstring> FoldersToSweep(const GamePaths& current, const SessionEnv& env);
