#pragma once

#include <nlohmann/json_fwd.hpp>

void HudWriteSettings(nlohmann::json* settings);
void HudReadSettings(const nlohmann::json& settings);

void HudMirrorPanelPositions();

bool HudIsPanelHiddenInSettings();

void HudSetSpectatingConVars();
void HudRestoreSpectatingConVars();
void HudRestoreSpectatingConVarsAtQuit();
