#include "hud_keys.h"

namespace {

struct KeysEntry {
    int tick = 0;
    uint64_t buttons = 0;
    uint32_t predictionOffsetX256 = 0;
    bool isUsed = false;
};

struct SlotKeys {
    bool hasCommand = false;
    int lastCommand = 0;
    bool isValid = false;
    uint64_t latest = 0;
    int latestTick = -1;
    KeysEntry history[kHudKeysHistoryTicks];
};

SlotKeys slots[kHudKeysMaxSlots];

int HistoryIndex(int tick) {
    int index = tick % kHudKeysHistoryTicks;
    return index < 0 ? index + kHudKeysHistoryTicks : index;
}

void ClearHistory(SlotKeys& keys) {
    for (KeysEntry& entry : keys.history) {
        entry.isUsed = false;
    }
}

}  // namespace

void HudKeysOnCommand(int playerSlot, int commandNumber, int executedTick, uint64_t buttons, bool isFull,
                      uint32_t predictionOffsetX256) {
    if (playerSlot < 0 || playerSlot >= kHudKeysMaxSlots) {
        return;
    }

    SlotKeys& keys = slots[playerSlot];
    // Demos repeat command numbers at times.
    int gap = commandNumber - keys.lastCommand;
    bool follows = keys.hasCommand && gap >= 0 && gap <= kHudKeysMaxCommandGap;
    if (!follows) {
        ClearHistory(keys);
        keys.isValid = false;
        keys.latestTick = -1;
    }
    if (isFull) {
        keys.isValid = true;
    }

    keys.hasCommand = true;
    keys.lastCommand = commandNumber;
    keys.latest = buttons;
    keys.latestTick = executedTick;
    if (keys.isValid) {
        KeysEntry& entry = keys.history[HistoryIndex(executedTick)];
        entry.tick = executedTick;
        entry.buttons = buttons;
        entry.predictionOffsetX256 = predictionOffsetX256;
        entry.isUsed = true;
    }
}

static const KeysEntry* EntryAt(int playerSlot, int serverTick) {
    if (playerSlot < 0 || playerSlot >= kHudKeysMaxSlots || !slots[playerSlot].isValid) {
        return nullptr;
    }

    const KeysEntry* best = nullptr;
    for (const KeysEntry& entry : slots[playerSlot].history) {
        if (entry.isUsed && entry.tick <= serverTick && entry.tick > serverTick - kHudKeysHistoryTicks &&
            (best == nullptr || entry.tick > best->tick)) {
            best = &entry;
        }
    }
    return best;
}

bool HudKeysAt(int playerSlot, int serverTick, uint64_t* buttons) {
    const KeysEntry* entry = EntryAt(playerSlot, serverTick);
    if (entry == nullptr) {
        return false;
    }

    *buttons = entry->buttons;
    return true;
}

bool HudLatencyAt(int playerSlot, int serverTick, float* ticks) {
    const KeysEntry* entry = EntryAt(playerSlot, serverTick);
    if (entry == nullptr || entry->predictionOffsetX256 == 0) {
        return false;
    }

    *ticks = (float)entry->predictionOffsetX256 / 256.f;
    return true;
}

bool HudKeysLatest(int playerSlot, uint64_t* buttons) {
    if (playerSlot < 0 || playerSlot >= kHudKeysMaxSlots || !slots[playerSlot].isValid) {
        return false;
    }

    *buttons = slots[playerSlot].latest;
    return true;
}

int HudKeysLatestTick(int playerSlot) {
    return playerSlot >= 0 && playerSlot < kHudKeysMaxSlots ? slots[playerSlot].latestTick : -1;
}

void HudKeysReset() {
    for (SlotKeys& keys : slots) {
        keys = SlotKeys();
    }
}
