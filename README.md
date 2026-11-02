# cs-demo-ui

An in-game HUD for CS2 demo playback. It shows the spectated player's speed against their weapon's accuracy threshold, the active weapon, and their keys.

Work in progress; nothing here is released yet.

- `plugin/`: fork of CS Demo Manager's CS2 server plugin (MIT, © AkiVer), imported with its history. See [UPSTREAM.md](UPSTREAM.md).
- `launcher/` (planned): installs the plugin for one `-insecure` session only and cleans up afterwards.

## Building (Windows)

Needs Visual Studio 2026 (or its Build Tools) with the C++ desktop workload, which provides toolset v145.

```bash
git submodule update --init --recursive
msbuild plugin/cs2-server-plugin.sln -p:Configuration=Release -p:Platform=x64
msbuild tests/tests.vcxproj -p:Configuration=Release -p:Platform=x64
out/tests-Release/hud_tests.exe
```

- The plugin builds to `out/plugin-hud-Release/server.dll`.
- `-p:HudMinimal=false` builds upstream CSDM's behaviour instead, into `out/plugin-upstream-Release/`, for comparison.
- Build settings live in [`plugin/cs2-server-plugin/hud.props`](plugin/cs2-server-plugin/hud.props).

## Never

The real tool never asks you to disable antivirus, add exclusions, run as admin, open password-protected archives, or log in to Steam.
