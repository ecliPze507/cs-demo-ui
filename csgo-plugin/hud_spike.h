#pragma once

// Called once when the plugin loads.
void SpikeLoad();
// Called from the FrameStageNotify hook, on the game's main thread. clientDll is the VClient018 object.
void SpikeFrameStage(void* clientDll, int stage);
