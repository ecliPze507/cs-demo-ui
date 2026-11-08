#pragma once

#include <cstdint>

// The keys each player pressed, kept by the server tick their user command ran on. Pure, so the unit tests use it.
//
// The game decodes user commands a few ticks before it shows the snapshot they produced, so the latest decoded keys
// ran 4 ticks ahead of the speed on screen (M4, 64-tick GOTV demos). Keeping each command by its
// CMsgServerUserCmd.server_tick_executed lets the HUD show the keys of the tick it displays.
//
// Commands are delta encoded and numbered without gaps. A delta whose number doesn't follow the previous command (a
// seek, or a dropped stretch) was applied to a stale baseline, so the player's keys stay unknown until a full command
// arrives. That's all a seek needs: the game reports several tick jumps during one seek, some after it has already
// decoded the full commands of the snapshot it jumped to, and clearing on each jump threw those away.

constexpr int kHudKeysMaxSlots = 64;
// Commands kept per player, by tick: more than the few ticks the decoding runs ahead of the screen.
constexpr int kHudKeysHistoryTicks = 64;
// A jump in command numbers larger than this, or backwards, means the commands in between were never decoded.
constexpr int kHudKeysMaxCommandGap = 64;

// A decoded command: its slot, number, the server tick it ran on, the buttonstate1 mask, and whether it was a full
// snapshot (CMsgServerUserCmd.data) rather than a delta.
void HudKeysOnCommand(int playerSlot, int commandNumber, int executedTick, uint64_t buttons, bool isFull);

// The keys of the latest command that ran at or before serverTick, within kHudKeysHistoryTicks of it. False when
// they aren't known: no full command since the last break, or nothing decoded for that stretch.
bool HudKeysAt(int playerSlot, int serverTick, uint64_t* buttons);

// The latest decoded command's keys, for when the displayed tick isn't known. False when they aren't known.
bool HudKeysLatest(int playerSlot, uint64_t* buttons);

// The server tick the latest decoded command ran on, -1 none since the last break. TrueView runs the spectated player
// on the decoded commands, ahead of the tick on screen (hud-drawn.csv).
int HudKeysLatestTick(int playerSlot);

// HudKeysAt the tick on screen, or HudKeysLatest when it's -1 (unknown).
inline bool HudKeysShown(int playerSlot, int shownTick, uint64_t* buttons) {
    return shownTick != -1 ? HudKeysAt(playerSlot, shownTick, buttons) : HudKeysLatest(playerSlot, buttons);
}

// Forgets everything, e.g. when a demo stops: slots are reused by the next one.
void HudKeysReset();
