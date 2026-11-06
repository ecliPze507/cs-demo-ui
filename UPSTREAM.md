# Upstream sync

`plugin/` is CS Demo Manager's `cs2-server-plugin/` folder, imported with `git subtree` (history and authorship kept).

- Upstream: https://github.com/akiver/cs-demo-manager
- Imported from: `main` @ `cdb45a8` (2 Nov 2026), split commit `afd65d6`
- Last synced: `main` @ `upstream_commit` in [`tools/pins.txt`](tools/pins.txt) (3 Nov 2026), split commit `1b704e9`. Newest plugin change in it: `c0a0cb9`, the #1458 fix

## Pulling upstream changes

Needs a full clone of CSDM; the split walks the whole history (~10 minutes).

```bash
git -C ../upstream/cs-demo-manager fetch origin
git -C ../upstream/cs-demo-manager subtree split --prefix=cs2-server-plugin origin/main -b split/cs2-server-plugin
git subtree pull --prefix=plugin ../upstream/cs-demo-manager split/cs2-server-plugin
```

1. `git subtree pull` refuses to run with uncommitted changes. Conflicts are almost always in `main.cpp`: keep upstream's version and re-apply the hook points below.
2. Update `.gitmodules` if upstream added or moved submodules (the split doesn't carry it).
3. Set `upstream_commit` in `tools/pins.txt` to the new upstream commit and run `python -I tools/third_party.py notices`. CI fails until `THIRD-PARTY-NOTICES.md` is current.

## Rules that keep rebases cheap

- New code goes in new `hud_*` files; build settings in `hud.props`.
- Upstream files get only small hook points, guarded by the `HUD_MINIMAL` build flag.
- Fixes useful to CSDM go upstream as PRs from a separate plain fork, `kauffinger/cs-demo-manager`. One is waiting there, not yet sent: restoring `gameinfo.gi` when `-insecure` is missing.

## Where this fork touches upstream files

Keep current: these are where a `git subtree pull` can conflict.

| File | Change |
|---|---|
| `cs2-server-plugin.vcxproj` | One line: `<Import Project="hud.props" …/>` before `Microsoft.Cpp.targets` |
| `main.cpp` | `#ifndef HUD_MINIMAL` around the commands CSDM forces on the game (`demo_ui_mode 0` and `spec_usenumberkeys_nobinds 1` queued in `Connect`, `sv_cheats 1` at each playback start), so the HUD leaves the player's settings alone |
| `main.cpp` | Under `HUD_MINIMAL`, `HookFrameStageNotify` patches the wrapper from `HudFrameHook` (hud_frame_hook.cpp) into the slot instead of `NewFrameStageNotify`. The wrapper checks the frame stage is plausible (unhooks if not), calls `NewFrameStageNotify`, then `HudOnFrameStart` at the frame's start and `HudOnNetworkUpdate` after a network update |
| `main.cpp` | Under `HUD_MINIMAL`, `Connect` calls `HudRemoveSessionLine` (hud_gameinfo.cpp) instead of `RestoreGameinfoFile`, and `AssertInsecureParameterIsPresent` calls it before quitting: only the launcher's line is removed, and a leftover line can't load the plugin twice |
| `schema.h` | Unguarded (a macro list can't hold `#ifdef`): `#include "hud_schema_fields.h"` and `HUD_SCHEMA_FIELDS(X)` appended last to `SCHEMA_FIELDS`; all HUD fields optional. `AreRequiredSchemaFieldsMissing()` declared |
| `schema.cpp` | Unguarded: `ResolveSchemaFields` notes when the schema was found without a required field (`AreRequiredSchemaFieldsMissing`, so the panel can say "can't read players: CS2 update"). Under `HUD_MINIMAL`, a field `HudIsFieldHidden` names (`HUD_DEV_HIDE_FIELD`, hud_dev.h, test runs only) is treated as not found |
| `player_controllers.cpp` | `SPECTATED_PLAYER_REFRESH_FRAMES` is 1 under `HUD_MINIMAL` (8 upstream) |
| `buttons_overlay.cpp` | Under `HUD_MINIMAL`, the Windows `ButtonsOverlayDrawFrame` and mouse handlers hand over at their top to hud_overlay.cpp: the HUD's panels take the buttons panel's place, with its position (`csdm_buttons_overlay_pos`), scale and opacity. `ButtonsOverlayCancelDrag` also calls `HudOverlayCancelDrag` |
| `user_commands.cpp` | Under `HUD_MINIMAL`, `HandleUserCommand` passes each decoded command to `HudKeysOnCommand` (hud_keys.cpp), which stores the keys by the server tick they ran on, so the HUD shows the keys of the tick on screen |
| `net_messages.cpp` | Under `HUD_MINIMAL`, the unserialize hook also finds `CMsgTEFireBullets` (id 452) and passes each one's bytes to `HudOnFireBulletsMessage` (hud_state.h): the game's own record of each shot. The hook installs when only that message is found, and the log says whether it was |
| `memory.cpp` | Under `HUD_MINIMAL` on Windows, `IsReadableMemory` probes under SEH (`hud_memory_probe.cpp`) instead of `VirtualQuery`, which cost ~1 ms per call in CS2 |
| `overlay_windows.cpp` | Under `HUD_MINIMAL`, `InitializeImGui` calls `HudLoadFonts` (hud_fonts.cpp) after `LoadOverlayFont`, adding the embedded Saira Semi Condensed faces |
| `settings.cpp` | Under `HUD_MINIMAL`, `GetSettings` calls `HudWriteSettings` and `ApplySettings` ends with `HudReadSettings` (hud_convars.cpp), which write and read the HUD's settings (hud_settings.h) |
| `overlay_positions.cpp` | Under `HUD_MINIMAL`, `UpdateOverlayPositionConVars` also mirrors the keys and buttons panels' positions into `hud_keys_pos` and `hud_buttons_pos`: the keys panel's once it has one, the buttons panel's back to -1 -1 when it docks again |
| `ui/playback_settings_menu.cpp` | Under `HUD_MINIMAL`, a **Keyboard** checkbox indented under **Pressed keys** |
| `ui/playback_panel.h`, `ui/playback_controls.h` | Unguarded: `isHudKeyboardVisible` in `PlaybackPanelState`; `PLAYBACK_ACTION_TOGGLE_HUD_KEYBOARD` appended last to `PlaybackActionType` so upstream's values don't move |
| `playback_overlay.cpp`, `playback_overlay_windows.cpp` | Under `HUD_MINIMAL`, the toggle action (its `case` label unguarded) queues `HudFlipCommand(HudToggle::KeysPanel)`; the panel state reads `HudIsOn(HudToggle::KeysPanel)` |

`plugin/LICENSE` is upstream's MIT licence, which upstream keeps at its root.

The Linux `Makefile` doesn't build the HUD: it knows neither `HUD_MINIMAL` nor the `hud_*` files.

#1458: fixed upstream in akiver/cs-demo-manager#1483 (`Connect` loads `client.dll` and hooks `FrameStageNotify` at once). This fork's own fix (`hud_hook_bootstrap.cpp`, polling for the client interface from `Connect`) was retired when that was pulled in on 3 Nov 2026.

## Release age

Pin submodules, Actions and tools to releases at least 3 days old.

Exception: the 3 Nov 2026 sync pulled upstream `c0a0cb98` the day it landed, at the owner's request, to adopt CSDM's #1458 fix.
