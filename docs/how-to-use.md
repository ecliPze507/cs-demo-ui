# How to use cs-demo-ui

cs-demo-ui adds a panel to CS2 demo playback. For the player you're watching, it shows whether they could shoot accurately, how far they are over or under their weapon's speed limit, and how each shot was timed against their stop.

![CS2 playing a demo of FURIA vs NaVi. The cs-demo-ui panel is at the right edge of the screen.](images/how-to-use/demo-with-panel.jpg)

*b1t (NaVi) on Ancient, FURIA vs NaVi, IEM Beijing 2026. His last shot was at 209 u/s, 94 ms before he slowed below the M4A4's limit. Now he's almost still (14 u/s): ACCURATE.*

Screenshots: this demo, version 1.1.0; the menu: map 2 of the same match, Nuke, version 1.9.0.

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

The console window (titled "cs-demo-ui: keep this window open while CS2 runs") says what the launcher did, and what the HUD is doing in CS2:

```
cs-demo-ui <version>
CS2: C:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive (from Steam)
CS2 1.41.9.6: the version this release was checked on.
The camera follows you (the Steam account signed in, 7656…) when you're in the demo ("player = off" in hud-launcher.ini turns it off).
Panel settings: …\game\csgo\cfg\csdm_settings.json (…). Change them with CS2 closed: hud-launcher --settings opens the file.
Installed the plugin for this session (…).
Starting: "…\cs2.exe" -insecure -novid +cl_demo_predict 2 +playdemo "C:\demos\match.dem"
CS2 is running (process 12345). Keep this window open: it removes the plugin when CS2 closes.
Graph history ready after 15 s: a seek now shows the seconds before it.
The HUD is running in CS2.
The followed player is in this demo: the camera stays on them, also after a death or a seek. …
Bad shots indexed for the whole demo: with the cursor out, ◁ ▷ at the panel's top step through the bad shots of the player on screen.
Kills indexed: 177 in the match. To step through them instead of the bad shots, open the panel's menu (≡, top right) and pick STEP THROUGH: KILLS. Write kill sheet in the same menu makes a spreadsheet of them next to the demo.
Kill sheet: C:\demos\match.kills.xlsx, 177 kills numbered as the panel steps through them.
CS2 closed. Cleaning up.
Clean: no cs-demo-ui files or lines are left in C:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive.
HUD cost per frame: 81 µs drawing the panel, 62 µs reading the game (a frame at 144 fps is 6,944 µs); unreadable memory reads: 1.

Your first shots in this demo (each burst's first, warmup left out):
  45 first shots: 34 accurate (76%), 3 of them tagged, 6 too early (median 16 ms), 2 kept moving, 1 in the air, 1 still recovering from a landing, draw or scope, 1 moving with no stop seen
  One thing to practise: 5 of your 9 moving first shots went mid counter-strafe, a median 16 ms too early. Wait a moment longer before you fire.
  Your other demo: 61% accurate of 120 first shots.
  Added to C:\Users\…\AppData\Local\cs-demo-ui\progress.csv.
```

> **VAC is off for that session.** CS2 loads plugins only in `-insecure` mode, so you can't join VAC-secured servers. To play again, close CS2 and start it from Steam.

**The camera starts on you.** When the Steam account signed in played in the demo, the camera goes to that player when the demo starts, and back to them after they die (at the next round) or after a seek. Switch to someone else with CS2's controls while that player is alive, or jump to someone else's shot with ◁ ▷ or a click on the graph, and the camera follows the new one instead. To follow someone else from the start, add their SteamID64 (17 digits): `hud-launcher match.dem --player 76561198246607476`, or `player = 76561198246607476` in `hud-launcher.ini`. `player = off` leaves the camera to CS2.

Use CS2's demo controls at the bottom of the screen for pause, speed, rounds and which player to follow. The panel shows the player you're spectating.

**When CS2 closes,** the console sums up the followed player's first shots in the whole demo (by the panel's own rules, warmup left out), names the one habit behind most of the moving ones, and adds a row to `progress.csv` in `%LOCALAPPDATA%\cs-demo-ui` (watching the same demo again replaces its row). Compare demos pooled, as the console does: one demo's 40 or 50 first shots swing by about 14 points on their own.

Pausing keeps the graph. If you paused in slow motion (0.1x, 0.25x or 0.5x), playback resumes at that speed instead of CS2's usual 1x. For 1x, pick 1x on the speed bar while the demo plays.

**Replay or skip 2, 5 or 10 seconds** with the buttons on top of the panel: see [Adjust the panel](#adjust-the-panel).

## Read the panel

![The panel with its five parts numbered](images/how-to-use/panel-parts.png)

| | Part | What it tells you |
|---|---|---|
| 1 | **State and speed** | Can the player shoot accurately now: **ACCURATE** (green), **MOVING** (amber, red near full speed) or **IN AIR** (red). Next to it: speed in units per second. Pink **TAGGED** on the left: a hit has slowed the player and still does; "slowed to 31%" is how much of their normal top speed they can reach, back to 100% within 2 s. |
| 2 | **Distance to the limit** | "63 under limit" or "48 over limit", and a bar of speed against the weapon's top speed with the limit marked (77 here). Top corner: weapon and limit ("M4A4 · limit 77"). The limit is 34% of the weapon's current top speed. |
| 3 | **The last shot** | Folded away until you click **INFO** under the graph's left end. Was the burst's first shot accurate, and how was it timed, in large type in the verdict's colour: ✓ "stopped 31 ms before" (green, good), ✕ "94 ms too early" (amber, fired before slowing down) or ✕ "no stop within 0.5 s". Pink "tagged 47 ms before": the player was slow only because they had just been hit, not from their own counter-strafe. Pink "punched 1.4° · clean in 60 ms" at the end of the line below: a hit's aim punch threw the bullet 1.4° off, more than the gun's spread, and 60 ms later it wouldn't have. The pink strip along the bottom edge is that punch, from the hit (left) to when it's gone (right): solid while it throws a bullet outside the gun's spread, faint after, with a white tick at the shot. Until the timing is known the row names the verdict instead (✕ MOVING), and a shot in the air always does (IN AIR). Below: speed at the shot, shots in the burst, how long ago. A burst is the shots fired before the gun recovered from the one before (CS2's recovery time: 0.37 s for an AK-47 tap, longer after a spray), so its first shot is a fresh one. |
| 4 | **The last seconds** | Speed over time, newest on the right, with the dashed limit line: 2 seconds, up to 10 if you stretch the panel. Shots: a dot when the player was accurate, a cross when moving or still recovering, "=" at the limit, a chevron in the air; white, or green when the shot did damage to an enemy (from the demo's damage, once the launcher's reading of the demo has lined up). Below: a lane each for W, A, S, D, walk and duck shows when it was held (can be folded away). Pink impact mark on the drop: a hit (damage slows a player in CS2). The pink "+26 ms" above it: how long that hit's aim punch moved the player's bullets; "+0 ms" for a hit with none (arms, legs, a helmeted head). |
| 5 | **Keys panel** | Keys and mouse buttons held now: W on top, A S D under it, WALK DUCK JUMP at the bottom, mouse buttons on the right. Held keys light up green. It sits under the main panel until you drag it elsewhere. |

The controls (the buttons on top of the panel, **KEYS**, **INFO**, the short bar on the left edge, **≡**) show only with the mouse cursor: see [Adjust the panel](#adjust-the-panel).

### Three moments

| Mid-strafe | Shot fired too early | Clean counter-strafe |
|---|---|---|
| ![Panel showing MOVING at 152 u/s, 75 over the limit](images/how-to-use/panel-moving.png) | ![Panel showing the last shot as MOVING, 94 ms too early](images/how-to-use/panel-too-early.png) | ![Panel showing the last shot as ACCURATE, stopped 31 ms before](images/how-to-use/panel-accurate.png) |
| b1t just fired at 209 u/s and is still moving at 152. The shot is the amber cross at the graph's right; the shot row says **✕ MOVING** until he slows down. | 0.14 s later he's below the limit, so the shot row shows how early the shot was: **✕ 94 ms too early**. | Eight seconds later, Galil: he fired 31 ms after dropping under the limit. He's moving again; the shot row keeps the verdict. |

### Good to know

- **AT LIMIT** (yellow): speed within 0.05 u/s of the limit. A demo can't show which side of the limit the game's own speed was on, so the shot "may be inaccurate".
- **UNKNOWN** (grey): the panel couldn't read whether the player was on the ground, or whether a scoped gun was scoped (can happen after a CS2 update). Shots aren't judged until a new version can read it; the shot row says which ("ground state unknown", "scope unknown").
- **After a CS2 update** the panel says what it can't read rather than show a wrong number: the top line ends with "hits off" or "off: shots, scope, hits", a scoped gun's limit reads "limit ?", the shot row "can't read shots: CS2 update", and with nothing readable the top line says "can't read players: CS2 update". The console says the same in words. Look for a newer cs-demo-ui.
- Knives, grenades and the Zeus have no accuracy limit: speed only.
- Times are in demo ticks (15.6 ms each). Every value comes from the tick on screen: pausing freezes it, slow motion stretches it.
- **The player's own view.** With the graph history (`hud-history.exe` next to the launcher), the launcher turns on CS2's TrueView (`cl_demo_predict 2`): the demo shows the player you follow as they saw themselves, a few ticks ahead of the server (1 to 3 on LAN, up to 7 in matchmaking). Once the graph history is ready, the panel shows that tick too, the moment on screen, from the demo's own values. To watch the server's view instead: `hud-launcher match.dem -- +cl_demo_predict 0`.
- At 2x or 4x CS2 skips ticks, and a shot that can't be proven reads "tick skipped, play slower". Judge shots at 1x or slower.

## Adjust the panel

**Move it:** drag it. An outline shows while the mouse is over it. The position is saved.

**Move the keys panel:** drag it anywhere, e.g. the bottom of the screen. Until you first move it, it follows the main panel; after that each keeps its own saved place. To put it back under the main panel, type `hud_keys_pos -1 -1` in the console, or remove the `"hud_keys_pos"` line from `csdm_settings.json` (below) with CS2 closed.

![The keys panel dragged to the bottom of the screen, apart from the main panel](images/how-to-use/keys-moved.jpg)

**Move the buttons:** the strip on top of the panel (the replay buttons, ◁ ▷, the kill line) is a panel of its own too. Drag it by its empty part or its counter anywhere, e.g. nearer CS2's demo controls (mind the player's health and ammo bar at the bottom middle). It keeps its place; drop it back on top of the main panel and it snaps there again and follows it.

The panel's own controls show only while the mouse cursor does (e.g. with CS2's demo controls open), so plain watching and recordings don't show them:

![The panel under the mouse, with its outline, and its controls marked A, B and C](images/how-to-use/panel-controls.png)

- **A: replay or skip 2, 5 or 10 seconds.** Left column: back; right column: forward. 2 s in the row beside ◁ ▷, 5 and 10 s stacked above it. All keep the demo playing, or start it if paused, at 1x if it was faster (at 2x or 4x shots can't be judged). After a jump, as after any seek or switch of player, the graph still shows the seconds before it. (The launcher reads the demo for this while CS2 starts; the first seconds of watching line it up.)
- **◁ 4/17 ▷: jump between bad shots.** The player on screen's first shots of a burst that went moving, in the air or still recovering (from a landing, a re-draw or a scope change), in the whole demo (warmup left out): 4 of 17 here. ▷ goes to the next, ◁ to the one before. Each jump plays the 1.5 seconds before the shot at 1x and pauses half a second after it, when its timing is known; while paused there, the shot row stays on that shot even if the player fired again. Greyed: the demo's history isn't read or lined up yet, or there's none that way.
- **Point at a shot on the graph** to see that burst in the shot row (with INFO open), with a ring round its mark; **click it** to replay it the same way.
- **Mouse wheel over the graph: zoom.** Wheel up shows less time across the same width, down to a quarter of a second, so the ticks around a shot spread out; wheel down goes back. The newest tick stays at the right, and the time axis labels in milliseconds when zoomed in. Not saved.
- **B: fold the key lanes.** Click **KEYS** to hide the lanes under the graph (the panel gets shorter); click again to show them. Saved.
- **INFO: the shot row.** Click **INFO** under the graph's left end to show the shot row (verdict, details, punch); click again to fold it away. Folded at first. Saved.
- **C: show more time.** Drag the short bar on the left edge to the left to stretch the graph and key lanes, up to 10 seconds; drag back for less. While you drag, the edge lights up and the panel shows the seconds. The rest of the panel stays put. Saved.
- **≡ (top right): the menu.** What ◁ ▷ step through (**KILLS** or **BAD SHOTS**, see [Review every kill](#review-every-kill)), **Write kill sheet** (the spreadsheet of every kill, [below](#review-every-kill)), and the parts of the panel to turn off, to show only what a clip is about: the replay buttons, the weapon and limit, the state word and speed, the distance to the limit, TAGGED, the hit marks on the graph, the key lanes, the time axis, the shot row (as INFO), its verdict line, its details line (speed, burst, how long ago), the punch line, the punch strip and the keys panel, in the order they sit on the panel. The shot row's lines are greyed while it's folded. The panel closes up round a part turned off. Click a row to switch it; a check means on. With the weapon off, what a CS2 update left unreadable ("hits off") still shows at the top. A click anywhere else closes the menu, and so does putting the cursor away. Saved.

![The panel stretched to show 6 seconds, while its edge is being dragged](images/how-to-use/panel-stretched.png)

![The panel's menu open: what ◁ ▷ step through, Write kill sheet, then a check by each part of the panel that's on](images/how-to-use/panel-menu.png)

**Settings file:** with CS2 closed, run `hud-launcher --settings` to open it in Notepad, or edit `csdm_settings.json` in `game\csgo\cfg` in your CS2 folder, e.g.:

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
| `"hud_buttons_pos"` | the buttons' place, once moved (`-1 -1`: on top of the panel) | `hud_buttons_pos 0.6 0.9` |
| `"hud_steps": 1` | ◁ ▷ step through every kill (`0`: the bad shots, the default) | `hud_steps 1` |
| `"hud_kills_of_player": true` | with `hud_steps 1`, only the player on screen's kills | `hud_kills_of_player 1` |
| `"hud_replay_buttons": false` | hides the replay buttons | `hud_replay_buttons 0` |
| `"hud_weapon_line": false` | hides the weapon and limit at the top | `hud_weapon_line 0` |
| `"hud_speed_readout": false` | hides the state word (ACCURATE…) and the speed | `hud_speed_readout 0` |
| `"hud_limit_distance": false` | hides "62 under limit" | `hud_limit_distance 0` |
| `"hud_tagged": false` | hides TAGGED and "slowed to 45%" | `hud_tagged 0` |
| `"hud_hit_marks": false` | hides the hit marks and their "+26 ms" on the graph | `hud_hit_marks 0` |
| `"hud_time_axis": false` | hides the time axis under the graph | `hud_time_axis 0` |
| `"hud_shot_info": true` | shows the shot row (INFO) | `hud_shot_info 1` |
| `"hud_shot_verdict": false` | hides the shot row's verdict line ("94 ms too early") | `hud_shot_verdict 0` |
| `"hud_shot_details": false` | hides the shot row's details line | `hud_shot_details 0` |
| `"hud_punch": false` | hides "punched … · clean in … ms" | `hud_punch 0` |
| `"hud_punch_strip": false` | hides the punch strip | `hud_punch_strip 0` |

Console commands work while you watch if CS2's developer console is enabled. The menu (≡) changes the keys panel, the key lanes and every line from `hud_steps` down.

## Review every kill

To go through a demo kill by kill, everyone's: open the menu (≡) and pick **STEP THROUGH: KILLS**. The steps then read **◁ KILL 14/177 ▷**: the 14th of the 177 kills in the match (warmup, deaths by falling or the bomb, and suicides left out).

- **▷** plays the next kill's fight from 2 seconds before the killer's first shot, at 1x, with the camera on the killer, and pauses 1 second after the kill. **◁** goes back one. The replay buttons work from there as usual.
- **The kill line** above the buttons names it while you're on it: round and CS2's clock at the kill ("R14 1:37", or "bomb" once it's planted), killer ▸ victim, weapon, and what sets it apart (HS, wallbang, through smoke, no scope, blind, team kill). The buttons stay where they are when it comes and goes.
- **KILLER / VICTIM** at its right: replay the same fight through the other player's eyes.
- **Only one player's kills** (donk's, say): turn on **Only this player's kills** in the menu while the camera is on them.

A grenade, knife or fire kill has no fight of shots, so its jump starts 3 seconds before the kill.

**The kill sheet.** Click **Write kill sheet** in the menu (≡) and the panel writes `match.kills.xlsx` next to `match.dem` (in `%LOCALAPPDATA%\cs-demo-ui\sheets` if that folder can't be written; the row then says IN APPDATA): one row per kill, numbered like the steps, for Excel or Google Sheets. The row says WRITTEN when it's done, and the launcher's window says where. Greyed: the demo isn't read yet, or it has no kills. Its columns: round, clock, killer, victim, weapon, how (HS, wallbang…), distance in metres, the killer's first shot of the fight as the panel judges it (accurate, moving, in air, recovering; "no shot" for a grenade or knife) with its timing ("94 ms too early"), the killer's shots in the fight, whether the victim fired in the fight (first, back or no: at anyone, from 2 s before the killer's first shot) and how, and the demo tick. **Your call** offers accurate, inaccurate and unsure (other words are fine), and **Notes** is free. The header row stays put and every column filters. Nothing writes over an existing sheet, so your notes stay (the row says ALREADY THERE); delete or rename it to get a fresh one.

**Sheets for many demos, without watching:** `hud-launcher --sheet a.dem b.dem c.dem` reads each demo (about 10 s each) and writes its sheet, without starting CS2.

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

**CS2 crashed right after loading a FACEIT demo:** some recordings, FACEIT's among them, have a fault CS2 crashes on, with or without the HUD. Since 1.10.0 the launcher plays a copy without it and says so in its console. The copy goes in `%LOCALAPPDATA%\cs-demo-ui\playable` (next to the demo if that path has non-ASCII characters), needs as much free disk space as the demo, and is deleted when CS2 closes.

**CS2 crashed, or you closed the console early:** the launcher cleans up on its next start. To clean up without starting a demo:

```bash
hud-launcher --restore
```

**No panel:** check that `csdm_buttons_overlay` isn't `false` in `csdm_settings.json` (see [Adjust the panel](#adjust-the-panel)). After a CS2 update, the plugin may need an update too: the console's second line says when CS2 is newer than the version a release was checked on, and while CS2 runs it says what the HUD can't read.

`hud-launcher --help` lists every option.

## Safety

- cs-demo-ui never asks you to disable antivirus, add exclusions, run as administrator, open password-protected archives, or sign in to Steam. Neither file makes network connections.
- The launcher only loads the `server.dll` it was built with. `hud-launcher --version` prints that file's SHA-256; `SHA256SUMS.txt` on the release page lists every download's checksum.
- What the launcher changes in CS2, and how it undoes it: [launcher/README.md](../launcher/README.md).
