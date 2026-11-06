#pragma once

#include <cstddef>
#include <cstdint>

// What the game hands the HUD (hud_state.cpp). Free of the HUD's own headers, for the hooks.

// Game thread, after the frame hook's FRAME_START work (hud_frame_hook.cpp).
void HudOnFrameStart();

// Game thread, after FRAME_NET_UPDATE_POSTDATAUPDATE_END: notes the spectated player's weapon, ground state and shots
// as the demo sent them, before TrueView's prediction can change them (HudCaptureSpectated, hud_game_read.h).
void HudOnNetworkUpdate();

// Game thread, where the engine unserializes a demo's messages (net_messages.cpp): a CMsgTEFireBullets, the engine's
// protobuf object (CNetMessage::AsProto), kept for joining to the shot it records.
void HudOnFireBulletsMessage(const void* engineMessage);
