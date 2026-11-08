#pragma once

// CS2 sends stages past the SDK enum's last, 6. Outside this range the hooked slot isn't FrameStageNotify.
constexpr int kMinFrameStage = -1;
constexpr int kMaxFrameStage = 63;

constexpr bool IsPlausibleFrameStage(int stage) { return stage >= kMinFrameStage && stage <= kMaxFrameStage; }
