# Upstream sync

`plugin/` is CS Demo Manager's `cs2-server-plugin/` folder, imported with `git subtree` so its history and authorship are kept.

- Upstream: https://github.com/akiver/cs-demo-manager
- Imported from: `main` @ `cdb45a8` (2 Nov 2026), split commit `afd65d6`
- Last synced: `main` @ `01f655f` (3 Nov 2026), split commit `1b704e9`. The newest plugin change in it is `c0a0cb9`, the #1458 fix

## Pulling upstream changes

Splitting needs a full clone of CSDM. It walks the whole history, which takes about 10 minutes.

```bash
git -C ../upstream/cs-demo-manager fetch origin
git -C ../upstream/cs-demo-manager subtree split --prefix=cs2-server-plugin origin/main -b split/cs2-server-plugin
git subtree pull --prefix=plugin ../upstream/cs-demo-manager split/cs2-server-plugin
```

`git subtree pull` refuses to run with uncommitted changes. Conflicts are almost always in `main.cpp`: keep upstream's version and re-apply the hook points in the table below.

Then update `.gitmodules` if upstream added or moved submodules, since the split doesn't carry `.gitmodules`.

Finally, set `UPSTREAM_COMMIT` in `tools/third_party.py` to the new upstream commit, and run `python -I tools/third_party.py notices`. CI fails until `THIRD-PARTY-NOTICES.md` is current.

## Rules that keep rebases cheap

- New code goes in new `hud_*` files; build settings go in `hud.props`.
- Upstream files get only small hook points, guarded by the `HUD_MINIMAL` build flag.
- Fixes useful to CSDM go upstream as PRs from a separate plain fork, `kauffinger/cs-demo-manager`. One is waiting there, not yet sent: restoring `gameinfo.gi` when `-insecure` is missing.

## Where this fork touches upstream files

Keep this list current. These are the places a `git subtree pull` can conflict.

| File | Change |
|---|---|
| `cs2-server-plugin.vcxproj` | One line: `<Import Project="hud.props" …/>` before `Microsoft.Cpp.targets` |
| `main.cpp` | `#ifndef HUD_MINIMAL` around the commands CSDM forces on the game: `demo_ui_mode 0` and `spec_usenumberkeys_nobinds 1`, queued in `Connect`, and `sv_cheats 1` at each playback start. The HUD leaves the player's settings alone |
| `main.cpp` | Under `HUD_MINIMAL`, `HookFrameStageNotify` patches the wrapper from `HudFrameHook` (hud_frame_hook.cpp) into the slot instead of `NewFrameStageNotify`. The wrapper checks the frame stage is plausible (unhooks if not), calls `NewFrameStageNotify`, then the HUD's `HudOnFrameStart` |
| `main.cpp` | Under `HUD_MINIMAL`, `Connect` calls `HudRemoveSessionLine` (hud_gameinfo.cpp) instead of `RestoreGameinfoFile`, and `AssertInsecureParameterIsPresent` calls it before quitting, so only the launcher's line is removed, and a leftover line can't load the plugin twice |
| `schema.h` | `#include "hud_schema_fields.h"` and `HUD_SCHEMA_FIELDS(X)` appended to `SCHEMA_FIELDS`; all HUD fields are optional |
| `player_controllers.cpp` | `SPECTATED_PLAYER_REFRESH_FRAMES` is 1 under `HUD_MINIMAL` (8 upstream) |
| `buttons_overlay.cpp` | Under `HUD_MINIMAL`, `ButtonsOverlayDrawFrame` draws `DrawHudPanel` (hud_panel.cpp) in the buttons panel's place, with its position, dragging, scale and opacity, then `DrawHudKeysPanel`, the keys in a panel of their own with their own position (`hud_keys_pos`, docked under the main panel until first moved) and dragging. The Windows mouse handlers hit-test the keys panel first, then the main panel's own controls (hud_panel_layout.h: replay 2 s back and forward, the KEYS toggle, the left edge's grip), and fall back to moving the main panel |
| `user_commands.cpp` | Under `HUD_MINIMAL`, `HandleUserCommand` passes each decoded command to `HudKeysOnCommand` (hud_keys.cpp), which keeps the keys by the server tick they ran on, so the HUD shows the keys of the tick on screen |
| `memory.cpp` | Under `HUD_MINIMAL` on Windows, `IsReadableMemory` probes under SEH (`hud_memory_probe.cpp`) instead of calling `VirtualQuery`, which cost ~1 ms per call in CS2 |
| `overlay_windows.cpp` | Under `HUD_MINIMAL`, `InitializeImGui` calls `HudLoadFonts` (hud_fonts.cpp) after `LoadOverlayFont`, which adds the panel's embedded Saira Semi Condensed faces |
| `settings.cpp` | Under `HUD_MINIMAL`, `hud_keyboard` and `hud_key_lanes` are two more boolean settings, `hud_graph_seconds` one more float setting (`booleanConvarNames`, `floatConvarNames`, `GetSettings`) and `hud_keys_pos` one more position, written only once the keys panel was moved |
| `overlay_positions.cpp` | Under `HUD_MINIMAL`, `UpdateOverlayPositionConVars` also mirrors the keys panel's position into `hud_keys_pos`, once it has one |
| `ui/playback_settings_menu.cpp` | Under `HUD_MINIMAL`, a **Keyboard** checkbox indented under **Pressed keys** |
| `ui/playback_panel.h`, `ui/playback_controls.h` | `isHudKeyboardVisible` in `PlaybackPanelState`; `PLAYBACK_ACTION_TOGGLE_HUD_KEYBOARD` appended last to `PlaybackActionType`, so upstream's values don't move |
| `playback_overlay.cpp`, `playback_overlay_windows.cpp` | Under `HUD_MINIMAL`, the toggle action queues `hud_keyboard 0/1`, and the panel state reads `HudIsKeyboardVisible` |

The Linux `Makefile` doesn't know `HUD_MINIMAL` yet (v1.1).

CSDM fixed #1458 itself in akiver/cs-demo-manager#1483: `Connect` loads `client.dll` and hooks `FrameStageNotify` straight away. This fork's own fix, which polled for the client interface from `Connect` (`hud_hook_bootstrap.cpp`), was retired when that was pulled in on 3 Nov 2026.

## Release age

Pin submodules, Actions and tools to releases at least 3 days old.

Exception: the 3 Nov 2026 sync pulled upstream `c0a0cb98` the day it landed, at the owner's request, to adopt CSDM's #1458 fix.
