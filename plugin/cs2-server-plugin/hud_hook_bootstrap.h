#pragma once

// Installs the Source2Client002::FrameStageNotify hook, the plugin's game loop (#1458).
//
// Upstream installs it only from the first ClientFullyConnect, which since the 19 Aug 2026 CS2 build doesn't always
// fire at demo start, leaving the plugin with no game loop. Here it is also installed by a poll started from Connect,
// which waits for client.dll to expose Source2Client002. Whichever site gets there first installs it; the other
// becomes a no-op.

// Installs the hook if Source2Client002 is available. Idempotent and safe from any thread: the patch is a single
// aligned pointer store. site is logged so the log shows which path won. Returns true once installed.
bool TryInstallFrameHook(const char* site, int frameStageNotifyVtableIndex);

// Called from Connect: tries once, then polls on a background thread every 50 ms for up to 120 s.
void StartFrameHookPolling(int frameStageNotifyVtableIndex);

// Called from Shutdown: stops and joins the polling thread.
void StopFrameHookPolling();
