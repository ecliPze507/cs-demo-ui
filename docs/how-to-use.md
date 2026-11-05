# How to use cs-demo-ui

cs-demo-ui adds a panel to CS2 demo playback. For the player you're watching, it shows whether they could shoot accurately, how far they are over or under their weapon's speed limit, and how each shot was timed against their stop.

![CS2 playing a demo of FURIA vs NaVi. The cs-demo-ui panel is at the right edge of the screen.](images/how-to-use/demo-with-panel.jpg)

*b1t (NaVi) on Ancient, FURIA vs NaVi, IEM Beijing 2026. His last shot was at 209 u/s, 94 ms before he slowed below the M4A4's limit. Now he's almost still (14 u/s): ACCURATE.*

All screenshots: this demo, version 1.1.0.

## What you need

- Windows, with CS2 installed through Steam.
- Steam running and signed in.
- A CS2 demo (`.dem`) from anywhere: match history, FACEIT, HLTV.

## Install

1. Download `cs-demo-ui-<version>-windows-x64.zip` from the [releases page](https://github.com/kauffinger/cs-demo-ui/releases).
2. Unzip it anywhere, e.g. `C:\Tools\cs-demo-ui`. Keep `hud-launcher.exe` and `server.dll` in the same folder.

Nothing goes into CS2 by hand: the launcher adds the plugin when you start a demo and removes it when CS2 closes.

## Watch a demo

1. Start Steam.
2. Drag the `.dem` file onto `hud-launcher.exe`.
3. A console window opens and CS2 starts the demo. **Leave the console window open** while you watch: it removes the plugin when CS2 closes.

The console shows what the launcher did:

```
cs-demo-ui 1.1.0
CS2: C:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive (from Steam)
Installed the plugin for this session (…).
Starting: "…\cs2.exe" -insecure -novid +playdemo "C:\demos\match.dem"
CS2 is running (process 12345). Keep this window open: it removes the plugin when CS2 closes.
CS2 closed. Cleaning up.
Clean: no cs-demo-ui files or lines are left in C:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive.
```

> **VAC is off for that session.** CS2 loads plugins only in `-insecure` mode, so you can't join VAC-secured servers. To play again, close CS2 and start it from Steam.

Use CS2's demo controls at the bottom of the screen for pause, speed, rounds and which player to follow. The panel shows the player you're spectating.

Pausing keeps the graph. If you paused in slow motion (0.1x, 0.25x or 0.5x), playback resumes at that speed instead of CS2's usual 1x. For 1x, pick 1x on the speed bar while the demo plays.

**Replay 2 seconds** with the buttons at the panel's top left: see [Adjust the panel](#adjust-the-panel).

## Read the panel

![The panel with its five parts numbered](images/how-to-use/panel-parts.png)

| | Part | What it tells you |
|---|---|---|
| 1 | **State and speed** | Can the player shoot accurately now: **ACCURATE** (green), **MOVING** (amber, red near full speed) or **IN AIR** (red). Next to it: speed in units per second. |
| 2 | **Distance to the limit** | "63 under limit" or "48 over limit", and a bar of speed against the weapon's top speed with the limit marked (77 here). Top corner: weapon and limit ("M4A4 · limit 77"). The limit is 34% of the weapon's current top speed. |
| 3 | **The last shot** | Was the burst's first shot accurate, and how was it timed: "stopped 31 ms before" (good), "94 ms too early" (fired before slowing down) or "no stop within 0.5 s". Pink "tagged 47 ms before": the player was slow only because they had just been hit, not from their own counter-strafe. Below: speed at the shot, shots in the burst, how long ago. |
| 4 | **The last seconds** | Speed over time, newest on the right, with the dashed limit line: 2 seconds, up to 10 if you stretch the panel. Shots: green dot (accurate), yellow "=" (at the limit), amber cross (moving), red chevron (in the air). Below: a lane each for W, A, S, D, walk and duck shows when it was held (can be folded away). Shaded band: the gap between a shot and the moment the player became accurate. Pink drop with an impact mark: a hit (damage slows a player in CS2). |
| 5 | **Keys panel** | Keys and mouse buttons held now: W on top, A S D under it, WALK DUCK JUMP at the bottom, mouse buttons on the right. Held keys light up green. It sits under the main panel until you drag it elsewhere. |

The controls (two buttons at the top left, **KEYS**, the short bar on the left edge) show only with the mouse cursor: see [Adjust the panel](#adjust-the-panel).

### Three moments

| Mid-strafe | Shot fired too early | Clean counter-strafe |
|---|---|---|
| ![Panel showing MOVING at 152 u/s, 75 over the limit](images/how-to-use/panel-moving.png) | ![Panel showing the last shot as MOVING, 94 ms too early](images/how-to-use/panel-too-early.png) | ![Panel showing the last shot as ACCURATE, stopped 31 ms before](images/how-to-use/panel-accurate.png) |
| b1t just fired at 209 u/s and is still moving at 152. The shot is the amber cross at the graph's right; the shot row says **MOVING**. | 0.14 s later he's below the limit, so the shot row shows how early the shot was (94 ms). The shaded band is that gap. | Eight seconds later, Galil: he fired 31 ms after dropping under the limit. He's moving again; the shot row keeps the verdict. |

### Good to know

- **AT LIMIT** (yellow): speed within 0.05 u/s of the limit. A demo can't show which side of the limit the game's own speed was on, so the shot "may be inaccurate".
- **UNKNOWN** (grey): the panel couldn't read whether the player was on the ground (can happen after a CS2 update). Shots aren't judged until a new version can read it.
- Knives, grenades and the Zeus have no accuracy limit: speed only.
- Times are in demo ticks (15.6 ms each). Every value comes from the demo tick on screen: pausing freezes it, slow motion stretches it.
- At 2x or 4x CS2 skips ticks, and a shot that can't be proven reads "tick skipped, play slower". Judge shots at 1x or slower.

## Adjust the panel

**Move it:** drag it. An outline shows while the mouse is over it. The position is saved.

**Move the keys panel:** drag it anywhere, e.g. the bottom of the screen. Until you first move it, it follows the main panel; after that each keeps its own saved place. To put it back under the main panel, type `hud_keys_pos -1 -1` in the console, or remove the `"hud_keys_pos"` line from `csdm_settings.json` (below) with CS2 closed.

![The keys panel dragged to the bottom of the screen, apart from the main panel](images/how-to-use/keys-moved.jpg)

The panel's own controls show only while the mouse cursor does (e.g. with CS2's demo controls open), so plain watching and recordings don't show them:

![The panel under the mouse, with its outline, and its controls marked A, B and C](images/how-to-use/panel-controls.png)

- **A: replay 2 seconds.** Left button: back 2 seconds; right: forward 2 seconds. Both keep the demo playing, or start it if paused. After a jump, as after any seek or switch of player, the graph still shows the seconds before it. (The launcher reads the demo for this while CS2 starts; the first seconds of watching line it up.)
- **B: fold the key lanes.** Click **KEYS** to hide the lanes under the graph (the panel gets shorter); click again to show them. Saved.
- **C: show more time.** Drag the short bar on the left edge to the left to stretch the graph and key lanes, up to 10 seconds; drag back for less. While you drag, the edge lights up and the panel shows the seconds. The rest of the panel stays put. Saved.

![The panel stretched to show 6 seconds, while its edge is being dragged](images/how-to-use/panel-stretched.png)

**Settings file:** with CS2 closed, edit `csdm_settings.json` in `game\csgo\cfg` in your CS2 folder, e.g.:

```
C:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive\game\csgo\cfg\csdm_settings.json
```

| Line | Does | Console command |
|---|---|---|
| `"hud_keyboard": false,` | hides the keys panel (`true` shows it) | `hud_keyboard 0` |
| `"csdm_buttons_overlay": false,` | hides both panels (`true` shows them) | `csdm_buttons_overlay 0` |
| `"hud_graph_seconds": 2.0` | graph length, 2 to 10 | `hud_graph_seconds 6` |
| `"hud_key_lanes": true` | key lanes shown | `hud_key_lanes 0` |
| `"hud_keys_pos"` | keys panel's place, once moved: fractions of the screen from the top left | `hud_keys_pos 0.6 0.85` |

Console commands work while you watch if CS2's developer console is enabled.

## Record a clip

- **With the panel:** record CS2 in OBS with a Game Capture source. The panel is drawn on top of the game, so OBS records it.
- **Without the panel:** use CS2's `startmovie` command. When CS2 closes, the launcher moves those recordings to `Videos\cs-demo-ui`. For another folder, create `hud-launcher.ini` next to `hud-launcher.exe` with a line like `recordings = D:\clips`.

## If something goes wrong

If the launcher refuses to start, its console says why:

| Message | What to do |
|---|---|
| `Steam isn't running. Start Steam first.` | Start Steam, then drag the demo onto the launcher again. |
| `CS2 is already running` | Close CS2. The launcher has to start it. |
| `faceit.exe is running` (or ESEA) | Close the FACEIT or ESEA client. Their anti-cheat blocks CS2 plugins. |
| `CS2 can't play demos from a path with non-ASCII characters` | Move or rename the demo, e.g. to `C:\demos\match.dem`. |
| `don't run hud-launcher as administrator` | Start it normally, not with "Run as administrator". Steam mustn't run as administrator either. |
| `CS Demo Manager's plugin is installed in this CS2 folder` | Close CS2 from CS Demo Manager so it removes its plugin, then try again. |
| `server.dll isn't next to hud-launcher.exe` | Keep all files from the zip in the same folder. |

**CS2 is elsewhere, or you want another copy:** add `game = D:\Games\Counter-Strike Global Offensive` to `hud-launcher.ini`, or run `hud-launcher match.dem --game "D:\Games\Counter-Strike Global Offensive"`.

**CS2 crashed, or you closed the console early:** the launcher cleans up on its next start. To clean up without starting a demo:

```bash
hud-launcher --restore
```

**No panel:** check that `csdm_buttons_overlay` isn't `false` in `csdm_settings.json` (see [Adjust the panel](#adjust-the-panel)). After a CS2 update, the plugin may need an update too.

`hud-launcher --help` lists every option.

## Safety

- cs-demo-ui never asks you to disable antivirus, add exclusions, run as administrator, open password-protected archives, or sign in to Steam. Neither file makes network connections.
- The launcher only loads the `server.dll` it was built with. `hud-launcher --version` prints that file's SHA-256; `SHA256SUMS.txt` on the release page lists every download's checksum.
- What the launcher changes in CS2, and how it undoes it: [launcher/README.md](../launcher/README.md).
