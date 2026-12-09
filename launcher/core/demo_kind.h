#pragma once

#include <string>

enum class DemoGame { Unknown, Cs2, Csgo, OtherSource1 };

inline constexpr size_t kDemoGameFolderOffset = 8 + 4 + 4 + 260 * 3;
inline constexpr size_t kDemoHeaderBytes = kDemoGameFolderOffset + 260;

DemoGame DemoGameOf(const std::string& header);

const char* DemoGameName(DemoGame game);
