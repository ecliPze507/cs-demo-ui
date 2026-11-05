# How to use cs-demo-ui

cs-demo-ui adds a panel to CS2's demo playback. For the player you're watching, it shows whether they could shoot accurately at that moment, how far they were over or under their weapon's speed limit, and how each shot was timed against their stop.

![CS2 playing a demo of FURIA vs NaVi. The cs-demo-ui panel is at the right edge of the screen.](images/how-to-use/demo-with-panel.jpg)

*b1t (NaVi) on Ancient, FURIA vs NaVi, IEM Beijing 2026. The panel is on the right. His last shot was fired at 209 u/s, 94 ms before he slowed below the M4A4's limit. Now he's almost still (14 u/s), so the panel says ACCURATE.*

All screenshots in this guide come from CS2 playing this demo with version 1.1.0.

## What you need

- Windows, with CS2 installed through Steam.
- Steam running and signed in.
- A CS2 demo (`.dem`): from your match history, FACEIT, HLTV, or any other source.

## Install

1. Download `cs-demo-ui-<version>-windows-x64.zip` from the [releases page](https://github.com/kauffinger/cs-demo-ui/releases).
2. Unzip it anywhere, such as `C:\Tools\cs-demo-ui`. Keep `hud-launcher.exe` and `server.dll` in the same folder.

You don't install anything into CS2 yourself. The launcher adds the plugin to CS2 when you start a demo and removes it when CS2 closes.

## Watch a demo

1. Start Steam.
2. Drag the `.dem` file onto `hud-launcher.exe`.
3. A console window opens and CS2 starts with the demo. **Leave the console window open** while you watch. When CS2 closes, the launcher removes the plugin again.

The console window shows what the launcher did:

```
cs-demo-ui 1.1.0
CS2: C:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive (from Steam)
Installed the plugin for this session (…).
Starting: "…\cs2.exe" -insecure -novid +playdemo "C:\demos\match.dem"
CS2 is running (process 12345). Keep this window open: it removes the plugin when CS2 closes.
CS2 closed. Cleaning up.
Clean: no cs-demo-ui files or lines are left in C:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive.
```

> **VAC is off for that session.** CS2 only loads plugins in `-insecure` mode, so the launcher starts it that way. You can watch demos but can't join VAC-secured servers. Close CS2 when you're done, then start it from Steam as usual to play again.

You control playback with CS2's own demo controls at the bottom of the screen: pause, speed, rounds, and which player to follow. The panel always shows the player you're spectating.

Pausing keeps the graph, so you can look back at what just happened. CS2's play button normally resumes at 1x. If you paused in slow motion (0.1x, 0.25x or 0.5x), cs-demo-ui switches back to that speed as playback resumes. To return to 1x, pick 1x on the speed bar while the demo plays.

**Replay 2 seconds:** while the mouse cursor is showing, two buttons at the panel's top left jump back or forward 2 seconds and keep the demo playing, even from a pause. See [Adjust the panel](#adjust-the-panel).

## Read the panel

![The panel with its five parts numbered](images/how-to-use/panel-parts.png)

The panel answers four questions, from top to bottom, and the keys panel under it shows the keys:

| | Part | What it tells you |
|---|---|---|
| 1 | **State and speed** | Whether the player could shoot accurately right now: **ACCURATE** (green), **MOVING** (amber, red near full speed) or **IN AIR** (red), next to their speed in units per second. |
| 2 | **Distance to the limit** | "63 under limit" or "48 over limit", and a bar of speed against the weapon's top speed, with the limit marked (77 here). The weapon and its limit are in the top corner ("M4A4 · limit 77"). The limit is 34% of the weapon's current top speed. |
| 3 | **The last shot** | Whether the first shot of the latest burst was accurate, and how it was timed: "stopped 31 ms before" (good), "94 ms too early" (fired before slowing down), or "no stop within 0.5 s". "tagged 47 ms before" (pink) means the player was only slow enough because they had just been hit: the hit made the stop, not their own counter-strafe. Underneath: the speed at the shot, the number of shots in the burst, and how long ago it was. |
| 4 | **The last seconds** | Speed over time, newest on the right, with the dashed limit line: 2 seconds, or up to 10 if you stretch the panel (see [Adjust the panel](#adjust-the-panel)). Each shot is a marker: a green dot (accurate), a yellow "=" (at the limit), an amber cross (moving) or a red chevron (in the air). Below it, one lane each for W, A, S, D, walk and duck shows when the key was held; you can fold the lanes away. The shaded band is the gap between a shot and the moment the player became accurate. A pink drop with an impact mark is a hit: being damaged slows a player down in CS2. |
| 5 | **Keys panel** | The keys and mouse buttons held right now, laid out like your hand on the keys: W on top, A S D under it, WALK DUCK JUMP at the bottom, and the two mouse buttons on the right. A held key lights up green. It's a panel of its own: it sits under the main panel until you drag it somewhere else. |

The two buttons at the top left, **KEYS** and the short bar on the left edge are the panel's controls. They show while the mouse cursor does: see [Adjust the panel](#adjust-the-panel).

### Three moments

| Mid-strafe | Shot fired too early | Clean counter-strafe |
|---|---|---|
| ![Panel showing MOVING at 152 u/s, 75 over the limit](images/how-to-use/panel-moving.png) | ![Panel showing the last shot as MOVING, 94 ms too early](images/how-to-use/panel-too-early.png) | ![Panel showing the last shot as ACCURATE, stopped 31 ms before](images/how-to-use/panel-accurate.png) |
| b1t has just fired at 209 u/s and is still moving at 152. The shot is the amber cross at the right of the graph, and the shot row says **MOVING**. | 0.14 s later he's below the limit. Now the shot row can say how early the shot was (94 ms), and the shaded band in the graph shows that gap. | Eight seconds later, with a Galil: he fired 31 ms after his speed dropped under the limit. He's moving again, but the shot row keeps the verdict. |

### Good to know

- **AT LIMIT** (yellow) means the speed was within 0.05 u/s of the limit. A demo can't show which side of the limit the game's own speed was on, so the shot "may be inaccurate".
- **UNKNOWN** (grey) means the panel couldn't read whether the player was on the ground, which can happen after a CS2 update. Shots aren't judged until a new version can read it.
- Knives, grenades and the Zeus have no accuracy limit. The panel shows their speed only.
- Times are counted in demo ticks (15.6 ms each). Every value on the panel comes from the demo tick on screen. Pausing freezes it, and slow motion stretches it.
- At 2x or 4x speed, CS2 skips ticks. A shot whose verdict can't be proven then reads "tick skipped, play slower". Use 1x or slower to judge shots.

## Adjust the panel

**Move it:** drag it with the mouse. An outline shows while the mouse is over it. The position is saved for next time.

**Move the keys apart:** the keys panel moves on its own. Drag it anywhere, for example to the bottom of the screen; from then on each panel keeps its own place, both saved for next time. Until you first move it, it stays under the main panel and moves along with it. To put it back under the main panel, remove the `"hud_keys_pos"` line from `csdm_settings.json` (see below) with CS2 closed, or type `hud_keys_pos -1 -1` in the console.

![The keys panel dragged to the bottom of the screen, apart from the main panel](images/how-to-use/keys-moved.jpg)

While the mouse cursor is showing (with CS2's demo controls open, for example), the panel also has its own controls:

![The panel under the mouse, with its outline, and its controls marked A, B and C](images/how-to-use/panel-controls.png)

- **A: replay 2 seconds.** The left button jumps back 2 seconds and the right one forward 2 seconds. Both keep the demo playing, and both start it again if it was paused. After a jump the graph still shows the seconds before it, as after any skip in the demo or a switch of player. The launcher reads the demo for that while CS2 starts; the first seconds of watching line it up.
- **B: fold the key lanes away.** Click **KEYS** to hide the lanes under the graph, and the panel gets shorter. Click it again to bring them back. This is saved for next time.
- **C: show more time.** Drag the short bar on the panel's left edge to the left to stretch the graph and its key lanes, up to 10 seconds, and drag it back to show less. While you drag, the edge lights up and the panel says how many seconds it shows. The rest of the panel stays where it is, and the length is saved for next time.

![The panel stretched to show 6 seconds, while its edge is being dragged](images/how-to-use/panel-stretched.png)

The controls only show while the mouse cursor does, so plain watching and recordings show the panel without them.

**Hide the keys, or both panels:** with CS2 closed, open `csdm_settings.json` in `game\csgo\cfg` in your CS2 folder, for example:

```
C:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive\game\csgo\cfg\csdm_settings.json
```

and change these lines:

```json
"hud_keyboard": false,
"csdm_buttons_overlay": false,
```

`hud_keyboard` hides the keys panel, and `csdm_buttons_overlay` hides both panels. Set them back to `true` to show them again. If you have CS2's developer console enabled, `hud_keyboard 0` and `csdm_buttons_overlay 0` do the same while you watch. The same file keeps the graph's length (`"hud_graph_seconds": 2.0`, from 2 to 10) and whether the key lanes show (`"hud_key_lanes": true`); the console commands are `hud_graph_seconds 6` and `hud_key_lanes 0`. Once you've moved the keys panel, its place is `"hud_keys_pos"` (the console command is `hud_keys_pos 0.6 0.85`, fractions of the screen from the top left).

## Record a clip

- **With the panel:** record CS2 with OBS using a Game Capture source. The panel is drawn on top of the game, so OBS records it.
- **Without the panel:** CS2's `startmovie` command leaves the panel out. When CS2 closes, the launcher moves those recordings to `Videos\cs-demo-ui`. To use another folder, create `hud-launcher.ini` next to `hud-launcher.exe` with a line like `recordings = D:\clips`.

## If something goes wrong

If the launcher refuses to start, it says why in its console window:

| Message | What to do |
|---|---|
| `Steam isn't running. Start Steam first.` | Start Steam, then drag the demo onto the launcher again. |
| `CS2 is already running` | Close CS2 first. The launcher has to start CS2 itself. |
| `faceit.exe is running` (or ESEA) | Close the FACEIT or ESEA client. Their anti-cheat blocks CS2 plugins. |
| `CS2 can't play demos from a path with non-ASCII characters` | Move or rename the demo, for example to `C:\demos\match.dem`. |
| `don't run hud-launcher as administrator` | Start it normally, not with "Run as administrator". Steam mustn't run as administrator either. |
| `CS Demo Manager's plugin is installed in this CS2 folder` | Close CS2 from CS Demo Manager so it removes its plugin, then try again. |
| `server.dll isn't next to hud-launcher.exe` | Keep both files from the zip in the same folder. |

**CS2 isn't in Steam's default place, or you want another copy:** add `game = D:\Games\Counter-Strike Global Offensive` to `hud-launcher.ini`, or run `hud-launcher match.dem --game "D:\Games\Counter-Strike Global Offensive"`.

**CS2 crashed, or you closed the console window early:** the next start of the launcher cleans up first. To clean up without starting a demo, run:

```bash
hud-launcher --restore
```

**The panel doesn't appear:** check that `csdm_buttons_overlay` isn't `false` in `csdm_settings.json` (see [Adjust the panel](#adjust-the-panel)). After a CS2 update, the plugin may need an update too.

`hud-launcher --help` lists every option.

## Safety

- cs-demo-ui never asks you to disable antivirus, add exclusions, run as administrator, open password-protected archives, or sign in to Steam. Neither file makes network connections.
- The launcher only loads the `server.dll` it was built with. `hud-launcher --version` prints that file's SHA-256, and `SHA256SUMS.txt` on the release page lists the checksum of every download.
- What the launcher changes in CS2, and how it undoes it, is described in [launcher/README.md](../launcher/README.md).
