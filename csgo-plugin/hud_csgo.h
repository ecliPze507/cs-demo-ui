#pragma once

// Called once when the plugin loads.
void HudCsgoLoad();
// Called from the FrameStageNotify hook, on the game's main thread. clientDll is the VClient018 object.
void HudCsgoFrameStage(void* clientDll, int stage);
