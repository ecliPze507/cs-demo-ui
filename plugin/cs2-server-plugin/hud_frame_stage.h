#pragma once

// Pure helpers for the frame hook, kept free of SDK headers so the unit tests can include them.

// The stages a real Source2Client002::FrameStageNotify receives. The SDK enum stops at 6 (FRAME_RENDER_END), but CS2
// has been seen sending stages up to 12, so anything in -1..63 is accepted. A value outside that range means the
// hooked vtable slot isn't FrameStageNotify any more (a CS2 update moved it), and the hook must be removed.
constexpr int kMinFrameStage = -1;
constexpr int kMaxFrameStage = 63;

constexpr bool IsPlausibleFrameStage(int stage) {
    return stage >= kMinFrameStage && stage <= kMaxFrameStage;
}

// Polling for Source2Client002 after Connect (#1458): every 50 ms, giving up after 120 s.
constexpr int kFrameHookPollIntervalMs = 50;
constexpr int kFrameHookPollTimeoutMs = 120 * 1000;

// True once the poll has run for longer than the timeout.
constexpr bool HasFrameHookPollTimedOut(long long elapsedMs) {
    return elapsedMs >= kFrameHookPollTimeoutMs;
}
