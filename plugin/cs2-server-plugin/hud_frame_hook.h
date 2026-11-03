#pragma once

// cs-demo-ui's wrapper around CSDM's FrameStageNotify hook (NewFrameStageNotify in main.cpp). Under HUD_MINIMAL,
// HookFrameStageNotify patches this wrapper into the slot instead. It:
//
// - Checks the slot really is FrameStageNotify: a frame stage outside -1..63 means a CS2 update moved it. The wrapper
//   then puts the original back, and the plugin stays inactive for the session.
// - Runs the HUD data layer (HudOnFrameStart) after CSDM's FRAME_START work.
// - Notes the spectated player's weapon, ground state and shots after each network update (HudOnNetworkUpdate).

// Remembers the slot being hooked, so the self-check can restore it, and returns the function to patch into it.
void* HudFrameHook(void** vtable, int index);
