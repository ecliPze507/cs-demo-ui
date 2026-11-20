#pragma once

#include "interface.h"

// Called once when the plugin loads, before ConVar_Register. engineFactory gives the engine's interfaces.
void HudCsgoLoad(CreateInterfaceFn engineFactory);
// Called from the FrameStageNotify hook, on the game's main thread. clientDll is the VClient018 object.
void HudCsgoFrameStage(void* clientDll, int stage);
