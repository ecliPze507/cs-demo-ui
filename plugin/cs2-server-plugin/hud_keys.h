#pragma once

#include <cstdint>

// CS2 decodes user commands ahead of the snapshot on screen: keys go by CMsgServerUserCmd.server_tick_executed.
// Commands are delta encoded and numbered without gaps: after a break, keys stay unknown until a full command. Not
// cleared on tick jumps: CS2 reports several in one seek, some after decoding the new snapshot's full commands.

constexpr int kHudKeysMaxSlots = 64;
constexpr int kHudKeysHistoryTicks = 64;
constexpr int kHudKeysMaxCommandGap = 64;

void HudKeysOnCommand(int playerSlot, int commandNumber, int executedTick, uint64_t buttons, bool isFull,
                      uint32_t predictionOffsetX256 = 0);

bool HudKeysAt(int playerSlot, int serverTick, uint64_t* buttons);

bool HudKeysLatest(int playerSlot, uint64_t* buttons);

int HudKeysLatestTick(int playerSlot);

inline bool HudKeysShown(int playerSlot, int shownTick, uint64_t* buttons) {
    return shownTick != -1 ? HudKeysAt(playerSlot, shownTick, buttons) : HudKeysLatest(playerSlot, buttons);
}

// How far ahead of the server the player's client ran when it made the command the server ran on that tick, in ticks
// (CBaseUserCmdPB.prediction_offset_ticks_x256, what TrueView replays by; finding 60). False when the demo doesn't say.
bool HudLatencyAt(int playerSlot, int serverTick, float* ticks);

void HudKeysReset();
