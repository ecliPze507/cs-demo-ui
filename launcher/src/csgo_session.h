#pragma once

#include <string>
#include <vector>

#include "session.h"

// A CS:GO session: the plugin as csgo\addons\cs_demo_ui.dll and the cs_demo_ui.vdf that makes CS:GO load it. The
// plugin deletes the vdf once loaded; the launcher removes both when CS:GO closes.
struct CsgoPaths {
    std::wstring root;
    std::wstring exe;
    std::wstring log;
    std::wstring addons;
    std::wstring dll;
    std::wstring dllTemp;
    std::wstring vdf;
    std::wstring vdfTemp;
    std::wstring csdmVdf;
};

CsgoPaths MakeCsgoPaths(const std::wstring& root);

bool HasCsgoLeftovers(const CsgoPaths& paths);

// CS Demo Manager's own CS:GO plugin, which CS:GO would load next to ours.
bool HasCsdmCsgoInstall(const CsgoPaths& paths);

bool InstallCsgoSession(const CsgoPaths& paths, const std::wstring& pluginSource, const std::string& expectedSha256,
                        const SessionEnv& env, std::string* sessionId, std::string* error);

CleanupResult CleanUpCsgoFolder(const CsgoPaths& paths, const SessionEnv& env, int lockWaitSeconds);

std::vector<std::wstring> CsgoFoldersToSweep(const CsgoPaths& current, const SessionEnv& env);
