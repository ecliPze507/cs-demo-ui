#pragma once

#include <string>

// Which game a demo is for, from its first bytes: CS2's start "PBDEMS2", Source 1's "HL2DEMO" with the game folder at
// kDemoGameFolderOffset ("csgo" for CS:GO).
enum class DemoGame { Unknown, Cs2, Csgo, OtherSource1 };

inline constexpr size_t kDemoGameFolderOffset = 8 + 4 + 4 + 260 * 3;
inline constexpr size_t kDemoHeaderBytes = kDemoGameFolderOffset + 260;

DemoGame DemoGameOf(const std::string& header);

const char* DemoGameName(DemoGame game);
