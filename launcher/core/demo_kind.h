#pragma once

#include <cstdint>
#include <string>

enum class DemoGame { Unknown, Cs2, Csgo, OtherSource1 };

inline constexpr size_t kDemoMagicBytes = 8;
inline constexpr size_t kSource1PathBytes = 260;
inline constexpr size_t kSource1MapOffset = kDemoMagicBytes + 2 * sizeof(int32_t) + 2 * kSource1PathBytes;
inline constexpr size_t kDemoGameFolderOffset = kSource1MapOffset + kSource1PathBytes;
inline constexpr size_t kDemoHeaderBytes = kDemoGameFolderOffset + kSource1PathBytes;

DemoGame DemoGameOf(const std::string& header);

const char* DemoGameName(DemoGame game);
