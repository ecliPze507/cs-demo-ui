#pragma once

constexpr int kMinFrameStage = -1;
constexpr int kMaxFrameStage = 63;

constexpr bool IsPlausibleFrameStage(int stage) { return stage >= kMinFrameStage && stage <= kMaxFrameStage; }
