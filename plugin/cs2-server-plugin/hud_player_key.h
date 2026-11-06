#pragma once

#include <cstdint>

// One player across the HUD's records: the Steam ID, or for a bot (Steam ID 0) its controller's entity index with a
// mark no Steam ID has.
constexpr uint64_t kHudBotKeyMark = 0xB0700000000ULL;

inline uint64_t HudPlayerKey(uint64_t steamId, int controllerIndex) {
    return steamId != 0 ? steamId : kHudBotKeyMark | (uint64_t)controllerIndex;
}
inline bool HudIsBotKey(uint64_t key) { return (key >> 32) == (kHudBotKeyMark >> 32); }
// What the key was made from: a bot's Steam ID 0 and its controller index; a human's Steam ID, controller index 0.
inline uint64_t HudKeySteamId(uint64_t key) { return HudIsBotKey(key) ? 0 : key; }
inline int HudKeyControllerIndex(uint64_t key) { return HudIsBotKey(key) ? (int)(key & 0xFFFFFFFF) : 0; }
