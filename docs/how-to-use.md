# How to use cs-demo-ui

cs-demo-ui adds a panel to CS2 demo playback, and to CS:GO's ([CS:GO demos](#csgo-demos)). For the player you're watching it shows whether they can shoot accurately, how far they are from their weapon's speed limit, and how each shot was timed against their stop.

![CS2 playing a demo of FURIA vs NaVi. The cs-demo-ui panel is at the right edge of the screen.](images/how-to-use/demo-with-panel.jpg)

*b1t (NaVi) on Ancient, FURIA vs NaVi, IEM Beijing 2026.*

## Install

You need Windows, CS2 installed through Steam, Steam running and signed in, and a CS2 demo (`.dem`) from anywhere: match history, FACEIT, HLTV.

1. Download `cs-demo-ui-<version>-windows-x64.zip` from the [releases page](https://github.com/kauffinger/cs-demo-ui/releases).
2. Unzip it anywhere, e.g. `C:\Tools\cs-demo-ui`. Keep `cs-demo-ui.exe`, `hud-launcher.exe`, `server.dll`, `hud-csgo.dll` and `hud-history.exe` in one folder.

Nothing goes into CS2 by hand: cs-demo-ui adds the HUD when a demo starts and removes it when CS2 closes.

## Watch a demo

1. Start Steam.
2. Open `cs-demo-ui.exe` and drop the `.dem` file on its window, or click **Open demo…** or one of the recent demos. Dragging the demo onto `cs-demo-ui.exe` works too.
3. The window reads the demo (10 to 20 s the first time) and shows your results, with CS2 not started: your first-shot score, the one habit to practise, and your bad shots in duels.
4. Click **Watch in CS2**, or click a shot to start CS2 on it: the camera on you, 1.5 s before the shot at 1x, paused 0.5 s after. While CS2 runs, a click on another shot jumps there.
5. When CS2 closes, the window removes the HUD. Closing the window while CS2 runs only minimizes it.

**Details** shows every message. The console version works too: drag the demo onto `hud-launcher.exe`, which starts CS2 at once, or run it with the options below.

> **VAC is off while you watch.** CS2 runs the HUD only in `-insecure` mode, so you can't join VAC-secured servers. To play, close CS2 and start it from Steam.

CS2's demo controls at the bottom of the screen pause, change speed and pick the round and the player.

- **Camera:** starts on you (the Steam account signed in) if you're in the demo, and comes back to you after you die (at the next round) or a seek. Switching to a living player with CS2's controls, or jumping to someone's shot (the strip's ◁ ▷, a click on the graph), follows them instead. To follow someone from the start: pick **Camera follows: a player** in the window and enter their SteamID64 (17 digits). From the console: `hud-launcher match.dem --player <SteamID64>`, or `player = <SteamID64>` in `hud-launcher.ini` next to `hud-launcher.exe`. **nobody** (`player = off`) leaves the camera to CS2.
- **The results:** the followed player's first shots in the whole demo (warmup left out), the most common habit behind the moving ones as one thing to practise (when at least 3 share it), and a row in `%LOCALAPPDATA%\cs-demo-ui\progress.csv` (opening the same demo again replaces it). Judge a player over several demos, as the summary does: one demo's 40 or 50 first shots swing by about 14 points. For someone else's results, pick **Camera follows: a player** before opening the demo.
- **Bad shots in duels:** the shots the strip's ◁ BAD SHOT ▷ steps through ([the menu](#the-menu)), each with its round and clock, the weapon, and the panel's words for it ("94 ms too early", "no stop within 0.5 s", IN AIR, RECOVERING "landed 47 ms before"). From the console: `hud-launcher --results match.dem` lists them with their ticks, and `hud-launcher match.dem --shot <tick>` starts CS2 on one.
- **Reading the whole demo:** cs-demo-ui reads the whole demo once (15 to 20 s for a long pro demo) and keeps what it read. With it the graph shows the seconds before any seek or switch of player, and the steps, the kill sheet and the summary work.
- **The player's own view:** cs-demo-ui turns on CS2's TrueView: the followed player is drawn as they saw themselves, 1 to 3 ticks ahead of the server on LAN, up to 7 in matchmaking. Once the whole demo is read, the panel shows that tick too. For the server's view: `hud-launcher match.dem -- +cl_demo_predict 0`.
- **Free camera:** with no player on screen the panel is hidden. Move the cursor to its place to bring it out, e.g. to move it.
- **Pause** keeps the graph. A pause in slow motion (0.1x, 0.25x, 0.5x) resumes at that speed, not at 1x; for 1x, pick 1x on the speed bar while the demo plays.
- **When CS2 closes,** the window shows the results again; a click on a shot starts CS2 on it. The console version prints the summary then.

## CS:GO demos

CS:GO demos (HLTV, FACEIT) play in CS:GO with the same panel. Install **Counter-Strike: Global Offensive** from your Steam library (the legacy CS:GO), then open the demo in `cs-demo-ui.exe` as above. The launcher sees which game a demo is for and starts CS:GO in `-insecure` mode. If Steam doesn't know where CS:GO is, add `csgo = <folder holding csgo.exe>` to `hud-launcher.ini`.

- **Camera:** a pro or FACEIT demo's camera follows the recorded caster, and the panel follows whoever the camera is on. Left-click once in the game to take the camera: CS:GO's "Caster Camera Control" turns off and the camera moves to the next player, then stays on that player, also after a seek. If the click gives a free view, click again, then press space for first person. Left and right click switch players.
- **Moving the panel:** open the demo player (Shift+F2) or the console, then drag the panel with the left button. It goes back to the right edge at every start.
- **Settings:** CS:GO uses your own config from Steam: your binds, and the console if it's on.
- **Switches:** no menu yet. The panel's parts are console variables with the names CS2's menu uses: `hud_shot_info 1` shows the [shot row](#the-shot-row), `hud_keyboard 0` hides the keys panel. Turn the console on in CS:GO's game settings. They reset at every start.
- **Differences from CS2:**
  - The accuracy limit is 34% of top speed, as in CS2, measured in CS:GO.
  - A hit slows the player on the damage's own tick (CS2: two ticks later), so the impact mark sits there. No "+N ms" yet.
  - FACEIT's 128-tick demos record every second tick, so timing comes in steps of 16 ms.
  - About 1 shot in 10, from a gun picked up off the ground, has no recovery data in the demo: it can't show RECOVERING.
- **Not yet:** replay buttons, the steps, the graph's seconds before a seek, the kill sheet and the summary.

## Read the panel

![The panel with its five parts numbered](images/how-to-use/panel-parts.png)

| | Part | Shows |
|---|---|---|
| 1 | State and speed | **ACCURATE** (green), **MOVING** (amber, red near full speed) or **IN AIR** (red), and the speed in units per second. Pink **TAGGED** on the left while a hit slows the player: "slowed to 31%" is the share of their top speed they can reach, back to 100% within 2 s. |
| 2 | Distance to the limit | "63 under limit" or "48 over limit", and a bar of speed against the weapon's top speed with the limit marked (its number under the mark while the top line is off). Top corner: weapon and limit ("M4A4 · limit 77"). The limit is 34% of the weapon's current top speed. |
| 3 | [Shot row](#the-shot-row) | The latest burst's first shot. Click **INFO** under the graph's left end to show it. |
| 4 | [Graph](#the-graph) | The last 2 s (up to 10) of speed against the dashed limit line, with shots, hits and key lanes. |
| 5 | Keys panel | Keys and mouse buttons held now, lit green. Docked under the main panel until you drag it. |

### The shot row

A burst is the shots fired before the gun recovered from the one before (CS2's recovery time: 0.37 s for an AK-47 tap, longer after a spray), so its first shot is a fresh one. The row shows the latest burst's first shot, or the one you point at on the graph, and dims once that shot has left the graph.

The first line, large and in the verdict's colour, is the timing:

| Line | Means |
|---|---|
| ✓ "stopped 31 ms before" (green) | Accurate: fired 31 ms after dropping under the limit. |
| ✕ "94 ms too early" (amber) | Fired 94 ms before dropping under the limit. |
| ✕ "no stop within 0.5 s" | Still over the limit 0.5 s after the shot. |
| "tagged 47 ms before" (pink) | Under the limit only because a hit had just slowed the player, not from their own counter-strafe. |
| ✕ RECOVERING "landed 47 ms before" | No movement penalty, but the gun was still recovering from a landing 47 ms before ("drew", "scoped": a draw or a scope change). |
| ✕ MOVING; IN AIR | The verdict word shows until the timing is known, and always in the air. |

The line below: speed at the shot, "1st of 4" or "single shot", and how long ago. Pink "punched 1.4° · clean in 60 ms" at its end: a hit's aim punch threw the bullet 1.4° off, more than the gun's spread, and 60 ms later it wouldn't have. The pink strip along the bottom edge is that punch, from the hit (left) to when it's gone (right): solid while it throws a bullet outside the spread, faint after, with a white tick at the shot.

### The graph

- **Shots:** a dot when accurate, a cross when moving or recovering, "=" at the limit, a chevron in the air. White, or green when the shot did damage to an enemy (once the whole demo is read).
- **Hits:** damage slows a player in CS2, and a body or bare-head hit kicks their aim. The pink impact mark is on the tick after the damage, from which the kick moves their bullets; the pink drop a tick later is the server cutting their speed. The "+42 ms" above the mark: how long that hit's aim punch moved the player's bullets; "+0 ms" for none (arms, legs, a helmeted head).
- **Tick numbers** under the graph: the tick shown at the right edge, and a line with its number every 50 ticks (down to 5 zoomed in). They are the demo's ticks, as CS2's own bar shows them; with TrueView the panel is on the player's own tick, a few ahead.
- **Key lanes:** W, A, S, D, walk and duck. A faint mark under the graph: a tick CS2 drew no frame for; its keys still show. "no key presses yet": the demo hasn't sent the player's keys yet (after a seek, usually at once).

### Three moments

| Mid-strafe | Shot fired too early | Clean counter-strafe |
|---|---|---|
| ![Panel showing MOVING at 152 u/s, 75 over the limit](images/how-to-use/panel-moving.png) | ![Panel showing the last shot as MOVING, 94 ms too early](images/how-to-use/panel-too-early.png) | ![Panel showing the last shot as ACCURATE, stopped 31 ms before](images/how-to-use/panel-accurate.png) |
| b1t fired at 209 u/s (the amber cross) and is still at 152. The shot row says **✕ MOVING** until he slows down. | 0.14 s later he's under the limit, and the row shows the timing: **✕ 94 ms too early**. | 8 s later, Galil: he fired 31 ms after dropping under the limit. The row keeps the verdict while he moves again. |

### Good to know

- **AT LIMIT** (yellow): speed within 0.05 u/s of the limit, where the demo can't show which side the game's own speed was on: "may be inaccurate". Full-speed crouch-walking lands here ([finding 33](validation.md)). Shots are judged by the game's own record of each shot where the demo has one ([finding 42](validation.md)), so only a shot without one reads AT LIMIT.
- **UNKNOWN** (grey): the panel can't read whether the player is on the ground, or whether a scoped gun is scoped (after a CS2 update). Shots aren't judged; the shot row says "can't tell if in the air" or "can't tell if scoped".
- **After a CS2 update** the panel says what it can't show instead of showing a wrong number: "can't show hits" or "can't show shots, scope, hits" at the end of the top line, "limit unknown" for a scoped gun, "shots need a newer cs-demo-ui" in the shot row, "this CS2 needs a newer cs-demo-ui" when it can't show anything. The window says the same. Look for a newer cs-demo-ui.
- **Knives, grenades and the Zeus** have no accuracy limit: speed only, the bar up to 250 u/s.
- **Times** are whole demo ticks (15.6 ms each at 64 ticks). Every value is from the tick on screen: pausing freezes it, slow motion stretches it.
- **At 2x or 4x** CS2 skips ticks. A shot on a skipped tick gets a verdict only if the ticks around it prove it, else "too fast to judge: play slower"; its speed reads "~108 u/s" and its timing is left out. Judge shots at 1x or slower.

## Adjust the panel

Drag the panel to move it; an outline shows while the mouse is over it. Two parts move apart from it:

- **Keys panel:** follows the main panel until you first drag it, then keeps its own place. To dock it again: `hud_keys_pos -1 -1` in the console, or remove the `"hud_keys_pos"` line from `csdm_settings.json` with CS2 closed.
- **Button strip** on top (the steps, replay buttons, ◁ TICK ▷, the kill line): drag it by its empty part, e.g. near CS2's demo controls. Drop it back on the main panel and it snaps there and follows it again.

Places are saved.

![The keys panel dragged to the bottom of the screen, apart from the main panel](images/how-to-use/keys-moved.jpg)

The controls show only while the mouse cursor is on or near a panel, so they stay out of the way while you use CS2's demo controls, and recordings leave them out.

![The panel under the mouse, with its outline, and its controls marked A, B and C](images/how-to-use/panel-controls.png)

- **A: replay or skip 2, 5 or 10 s.** Left of ◁ TICK ▷ back, right of it forward, 10 s at the ends. A paused demo stays paused; a playing one plays on, at 1x if it was faster. The graph keeps the seconds before the jump.
- **◁ BAD SHOT 4/17 ▷ or ◁ KILL 14/177 ▷** (the row above): the next or previous bad shot or kill, as picked under STEP THROUGH in [the menu](#the-menu). Greyed: the whole demo isn't read yet, or there's none that way.
- **◁ TICK ▷: one tick back or forward,** paused on it, like frame by frame. Pressed while the demo plays, ▷ pauses it a few ticks on. A step back, and the first step after you paused yourself, take a moment: CS2 replays up to the tick. CS2's own pause stops between two ticks; these stop on one.
- **A shot on the graph:** point at it to see its burst in the shot row (with INFO open); click it to replay it the same way.
- **Mouse wheel over the graph:** zoom, down to 0.25 s across. The newest tick stays at the right; zoomed in, the numbered lines come closer, down to every 5 ticks. Not saved.
- **B: KEYS** folds the key lanes away and back. Saved.
- **INFO** (under the graph's left end) shows or folds the shot row. Folded at first. Saved.
- **C: the short bar on the left edge:** drag it left to stretch the graph and key lanes up to 10 s, back for less. Saved.
- **≡ (top right):** [the menu](#the-menu).

![The panel stretched to show 6 seconds, while its edge is being dragged](images/how-to-use/panel-stretched.png)

### The menu

![The panel's menu open: the steps through kills or bad shots, Save kill sheet, then a check by each part of the panel that's on](images/how-to-use/panel-menu.png)

Click a row to switch it; a check means on. A click elsewhere, or hiding the cursor, closes the menu. Choices are saved. The panel closes up round a part turned off. The shot row's parts sit under Shot info and are greyed while the row is folded. With the weapon line off, what a CS2 update left it unable to show ("can't show hits") still shows at the top.

| Row | Does | Setting |
|---|---|---|
| STEP THROUGH: KILLS / BAD SHOTS | what the strip's ◁ ▷ step through. KILLS: [Review every kill](#review-every-kill). BAD SHOTS: the bursts of the player on screen whose first shot was moving, in the air or recovering, in their duels: with a rifle or the Deagle, in the 2 s before they killed or died (warmup left out). Spam through a smoke isn't in it. Each jump plays the 1.5 s before the shot at 1x and pauses 0.5 s after it, once its timing is known; while paused, the shot row stays on that shot | `hud_steps` 1 / 0 (default) |
| Only this player's kills | with KILLS, only the player on screen's; greyed with BAD SHOTS | `hud_kills_of_player` (off by default) |
| Save kill sheet | saves the [kill sheet](#the-kill-sheet) | |
| Replay buttons | | `hud_replay_buttons` |
| Weapon and limit | the top line | `hud_weapon_line` |
| State and speed | ACCURATE… and the speed | `hud_speed_readout` |
| Distance to limit | "62 under limit" | `hud_limit_distance` |
| TAGGED while slowed | TAGGED and "slowed to 45%" | `hud_tagged` |
| Hit marks on the graph | the marks and their "+42 ms" | `hud_hit_marks` |
| Key lanes | as KEYS | `hud_key_lanes` |
| Tick numbers | under the graph | `hud_time_axis` |
| Every tick on the graph | a faint line at every tick of the graph; zoom in to tell them apart | `hud_all_ticks` (off by default) |
| Shot info | the shot row, as INFO | `hud_shot_info` (off by default) |
| Shot timing line | "94 ms too early" | `hud_shot_verdict` |
| Shot details line | speed, burst, how long ago | `hud_shot_details` |
| Aim punch line | "punched … · clean in … ms" | `hud_punch` |
| Aim punch strip | | `hud_punch_strip` |
| Keys panel | | `hud_keyboard` |
| Latency | top left of the screen, "latency 80 ms · 5.1 ticks": how far ahead of the server the player's client ran, from their own commands in the demo. It is what their view led the server by; the scoreboard's ping is lower | `hud_latency` (off by default) |

### Settings file and console

Settings live in `csdm_settings.json` in `game\csgo\cfg` in your CS2 folder, e.g.:

```
C:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive\game\csgo\cfg\csdm_settings.json
```

With CS2 closed, **Panel settings** in the window's ⋯ menu (or `hud-launcher --settings`) opens it in Notepad. A switch reads `"hud_tagged": false,` in the file (`true`: on) and `hud_tagged 0` in the console (`1`: on); `hud_steps` takes 0 or 1 in both. Console commands work while you watch if CS2's developer console is enabled.

Not in the menu:

| Setting | Does | Console example |
|---|---|---|
| `csdm_buttons_overlay` | both panels (`false` hides them) | `csdm_buttons_overlay 0` |
| `hud_graph_seconds` | graph length, 2 (default) to 10 | `hud_graph_seconds 6` |
| `hud_keys_pos` | the keys panel's place once moved, as fractions of the screen from the top left | `hud_keys_pos 0.6 0.85` |
| `hud_buttons_pos` | the button strip's place once moved (`-1 -1`: on top of the panel) | `hud_buttons_pos 0.6 0.9` |

## Review every kill

Pick **STEP THROUGH: KILLS** in the menu (≡). The button strip then reads **◁ KILL 14/177 ▷**: kill 14 of the match's 177, everyone's (warmup, deaths by falling or the bomb, and suicides left out).

- **▷** plays the next kill's fight at 1x with the camera on the killer, from 2 s before the killer's first shot (3 s before the kill for a grenade, knife or fire kill), and pauses 1 s after the kill. **◁** goes back one.
- **The kill line** above the buttons: round and CS2's clock at the kill ("R14 1:37", or "bomb" once it's planted), killer ▸ victim, weapon, and what sets it apart (HS, wallbang, through smoke, no scope, blind, team kill).
- **KILLER / VICTIM** at its right replays the fight through the other player's eyes.
- **In VICTIM, a line above** from the shot on: "fired at 36 u/s · on screen 155 u/s, 79 ms behind". The first number is the killer's speed when they fired. The second is the killer's speed as the victim's screen drew it when the victim made their last move the server counted before that shot: the screen ran the victim's latency behind, here 79 ms. Red is over the gun's limit. Not shown for a grenade or knife kill, or in a demo that doesn't record latency.
- **One player's kills** (donk's, say): turn on **Only this player's kills** while the camera is on them.

### The kill sheet

**Save kill sheet** in the menu saves `match.kills.xlsx` next to `match.dem`, one row per kill numbered like the steps, for Excel or Google Sheets. The menu row then says **SAVED** (**Kill sheet** in the window opens it), **IN APPDATA** (the demo's folder can't be written to, so it's in `%LOCALAPPDATA%\cs-demo-ui\sheets`), **ALREADY SAVED** (a sheet is never overwritten, so your notes stay; delete or rename it for a fresh one) or **NOT SAVED** (Details in the window says why). Greyed: the whole demo isn't read yet, or has no kills.

Columns: #, Round, Clock, Killer, Victim, Weapon, How (HS, wallbang…), Distance (m), Killer's first shot (as the panel judges it; "no shot" for a grenade or knife) and its Timing, Killer's shots in the fight, Victim shot (first, back or no: whether the victim fired at anyone from 2 s before the killer's first shot) and Victim's first shot, Tick, **Your call** (accurate, inaccurate or unsure from a list; other words are fine) and **Notes**. The header row stays put and every column filters.

**Sheets for many demos, without watching:** `hud-launcher --sheet a.dem b.dem c.dem` reads each demo (about 10 s each) and saves its sheet without starting CS2.

## Record a clip

- **With the panel:** record CS2 in OBS with a Game Capture source.
- **Without the panel:** use CS2's `startmovie`. When CS2 closes, the launcher moves those recordings to `Videos\cs-demo-ui`, or to the folder in a `recordings = D:\clips` line in `hud-launcher.ini` next to `hud-launcher.exe`.

## If something goes wrong

The window waits on these and carries on by itself once they're sorted (**Cancel** stops it). The console version refuses instead:

| Message | What to do |
|---|---|
| `Steam isn't running. Start Steam first.` | Start Steam. |
| `CS2 is already open` | Close CS2: cs-demo-ui has to start it. |
| `FACEIT is running` (or ESEA) | Close the FACEIT or ESEA client: their anti-cheat blocks the HUD. |

These refuse in both:

| Message | What to do |
|---|---|
| `CS2 can't play demos from a path with non-English characters` | Move or rename the demo, e.g. to `C:\demos\match.dem`. |
| `don't run hud-launcher as administrator` | Start it normally. Steam mustn't run as administrator either. |
| `CS Demo Manager's plugin is still in CS2` | Close CS2 from CS Demo Manager so it removes its plugin, then try again. |
| `server.dll is missing` | Unzip the release again and keep all its files in one folder. |
| `hud-launcher.exe is from another cs-demo-ui version` | Unzip the release again: `cs-demo-ui.exe` runs only the `hud-launcher.exe` of its own release. |
| `cs-demo-ui is already playing a demo` | One demo at a time: close the game it started first. |

- **CS2 is elsewhere, or you want another copy:** add `game = D:\Games\Counter-Strike Global Offensive` to `hud-launcher.ini`, or run `hud-launcher match.dem --game "D:\Games\Counter-Strike Global Offensive"`.
- **Windows Smart App Control blocked the HUD:** cs-demo-ui isn't code-signed yet ([the plan](code-signing.md#code-signing-plan)). Until it is, it doesn't run on a PC with Smart App Control on. When Windows blocks the HUD, cs-demo-ui closes CS2 and says so.
- **CS2 crashes right after loading a demo:** some recordings, FACEIT's among them, have a fault CS2 crashes on, with or without the HUD. cs-demo-ui plays a fixed copy and says so. The copy goes in `%LOCALAPPDATA%\cs-demo-ui\playable` (next to the demo if that path has non-English characters), needs as much free disk space as the demo, and is deleted when CS2 closes.
- **CS2 crashed, or cs-demo-ui was ended early:** it removes the HUD at its next start, or now with **Remove the HUD from CS2** in the window's ⋯ menu (`hud-launcher --restore`).
- **The HUD couldn't be removed:** the window says why and offers **Try removing again**. **Details** has the launcher's lines; **Copy log** puts them on the clipboard for a bug report.
- **No panel:** the panel shows only while the camera is on a player. Otherwise check that `csdm_buttons_overlay` isn't `false` in `csdm_settings.json` ([settings](#settings-file-and-console)). After a CS2 update cs-demo-ui may need one too: the window says when CS2 is newer than this cs-demo-ui knows, and while CS2 runs, what the panel can't show.

`hud-launcher --help` lists every option.

## Safety

- cs-demo-ui never asks you to disable antivirus, add exclusions, run as administrator, open password-protected archives, or sign in to Steam. None of its files makes network connections.
- The launcher only runs the `server.dll` and `hud-history.exe` it was built with, and `cs-demo-ui.exe` only the `hud-launcher.exe` it was built with; **About** in the window's ⋯ menu (or `hud-launcher --version`) prints their SHA-256. `SHA256SUMS.txt` on the release page lists every download's checksum. More: [checking a download](code-signing.md#checking-a-download).
- What the launcher changes in CS2 and leaves on your PC, and how it undoes it: [launcher/README.md](../launcher/README.md).
