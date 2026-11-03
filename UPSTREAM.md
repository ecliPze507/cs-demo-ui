# Upstream sync

`plugin/` is CS Demo Manager's `cs2-server-plugin/` folder, imported with `git subtree` so its history and authorship are kept.

- Upstream: https://github.com/akiver/cs-demo-manager
- Imported from: `main` @ `cdb45a8` (2 Nov 2026), split commit `afd65d6`

## Pulling upstream changes

Splitting needs a full clone of CSDM. It walks the whole history, which takes about 10 minutes.

```bash
git -C ../upstream/cs-demo-manager pull
git -C ../upstream/cs-demo-manager subtree split --prefix=cs2-server-plugin -b split/cs2-server-plugin
git subtree pull --prefix=plugin ../upstream/cs-demo-manager split/cs2-server-plugin
```

Then update `.gitmodules` if upstream added or moved submodules, since the split doesn't carry `.gitmodules`.

Finally, set `UPSTREAM_COMMIT` in `tools/third_party.py` to the new upstream commit, and run `python -I tools/third_party.py notices`. CI fails until `THIRD-PARTY-NOTICES.md` is current.

## Rules that keep rebases cheap

- New code goes in new `hud_*` files; build settings go in `hud.props`.
- Upstream files get only small hook points, guarded by the `HUD_MINIMAL` build flag.
- Fixes useful to CSDM, such as #1458, go upstream as PRs from a separate plain fork, `kauffinger/cs-demo-manager`.

## Where this fork touches upstream files

Keep this list current. These are the places a `git subtree pull` can conflict.

| File | Change |
|---|---|
| `cs2-server-plugin.vcxproj` | One line: `<Import Project="hud.props" …/>` before `Microsoft.Cpp.targets` |
| `main.cpp` | `#ifndef HUD_MINIMAL` around the forced `demo_ui_mode 0` and `sv_cheats 1` |
| `main.cpp` | #1458: `Connect` starts `StartFrameHookPolling`, `Shutdown` stops it. `NewClientFullyConnect` only calls `TryInstallFrameHook`; its old setup moved to `OnFrameHookFirstFrame` |
| `main.cpp` | Under `HUD_MINIMAL`, `Connect` calls `HudRemoveSessionLine` (hud_gameinfo.cpp) instead of `RestoreGameinfoFile`, and `AssertInsecureParameterIsPresent` calls it before quitting, so only the launcher's line is removed, and a leftover line can't load the plugin twice |
| `Makefile` | `hud_hook_bootstrap.cpp` added to `SRC_FILES` (Linux build untested) |
| `schema.h` | `#include "hud_schema_fields.h"` and `HUD_SCHEMA_FIELDS(X)` appended to `SCHEMA_FIELDS`; all HUD fields are optional |
| `player_controllers.cpp` | `SPECTATED_PLAYER_REFRESH_FRAMES` is 1 under `HUD_MINIMAL` (8 upstream) |
| `buttons_overlay.cpp` | Under `HUD_MINIMAL`, `ButtonsOverlayDrawFrame` draws `DrawHudPanel` (hud_panel.cpp) in the buttons panel's place, with its position, dragging, scale and opacity |
| `user_commands.h/.cpp` | `HasPlayerButtons(slot)`: whether the decoder has a baseline for that player |
| `memory.cpp` | Under `HUD_MINIMAL` on Windows, `IsReadableMemory` probes under SEH (`hud_memory_probe.cpp`) instead of calling `VirtualQuery`, which cost ~1 ms per call in CS2 |

The Linux `Makefile` doesn't know `HUD_MINIMAL` yet (v1.1).

The #1458 fix (`hud_hook_bootstrap.cpp`, `hud_frame_stage.h` and the `main.cpp` change) is meant to go upstream as a PR (M7). Leave out the `#ifdef HUD_MINIMAL` call to `HudOnFrameStart` in `hud_hook_bootstrap.cpp`, which belongs to this fork.

## Release age

Pin submodules, Actions and tools to releases at least 3 days old.
