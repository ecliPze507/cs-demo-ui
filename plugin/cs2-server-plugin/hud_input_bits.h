#pragma once

#include <cstdint>

// The keys of a user command (InputBitMask_t) the HUD reads, as in ui/buttons_panel.cpp.
constexpr uint64_t kHudInAttack = 0x1;
constexpr uint64_t kHudInJump = 0x2;
constexpr uint64_t kHudInDuck = 0x4;
constexpr uint64_t kHudInForward = 0x8;
constexpr uint64_t kHudInBack = 0x10;
constexpr uint64_t kHudInMoveLeft = 0x200;
constexpr uint64_t kHudInMoveRight = 0x400;
constexpr uint64_t kHudInAttack2 = 0x800;
constexpr uint64_t kHudInSpeed = 0x10000;  // walk
