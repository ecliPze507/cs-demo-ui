#pragma once

// Pure helper for the frame hook's self-check (hud_frame_hook.cpp), kept free of SDK headers so the unit tests can
// include it.

// The stages a real Source2Client002::FrameStageNotify receives. The SDK enum stops at 6 (FRAME_RENDER_END), but CS2
// has been seen sending stages up to 12, so anything in -1..63 is accepted. A value outside that range means the
// hooked vtable slot isn't FrameStageNotify any more (a CS2 update moved it), and the hook must be removed.
constexpr int kMinFrameStage = -1;
constexpr int kMaxFrameStage = 63;

constexpr bool IsPlausibleFrameStage(int stage) {
    return stage >= kMinFrameStage && stage <= kMaxFrameStage;
}
