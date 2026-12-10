# Spike: the panel as a Panorama script

Could the in-game panel be a script in CS2's own demo bar, fed by the history file, instead of `server.dll`?
Two days, 10 Dec 2026. Nothing here ran in the game: this was written on Linux without CS2.

Each statement is marked **[files]** (read in Valve's files as tracked by GameTracking-CS2 at `02649c8`,
7 Dec 2026, or in this repo), **[others]** (reported by another project, not checked) or **[untested]**.

## Recommendation: no-go as a replacement, go for one in-game run

- **Not a replacement.** The panel's accuracy rests on two things Panorama can't read: which file tick is on screen
  (the plugin lines the file up by comparing speeds, [history.md](../../docs/history.md)) and the spectated
  player's lead under TrueView (finding 55). Both would become constants or a rule worked out from the demo, and
  neither is proven. Live reading without a file, CS:GO, the validation logs and the mouse features are lost
  outright. And it doesn't remove the two things users trip over besides the DLL: the `gameinfo.gi` line and
  (as far as anyone has shown) `-insecure`.
- **Worth one run.** The DLL-free path is real: a script appended to the game's own demo controller, built per
  session from the installed game, with a JS-drawable canvas in Valve's files. If the run below shows the tick and
  the lead can be had to the plugin's standard, a "no DLL" mode for machines where Smart App Control blocks
  `server.dll` is a fair next step, with the plugin staying the measured product and the source of proof.
- **Decide after the run** on: nTick = the plugin's demo tick (B), the lead rule's hit rate against `panel_tick`
  (C), and the canvas working at frame rate (A). If B or C fails, stop.

## How the prototype works

CS2 loads Panorama files only compiled (`.vxml_c`, `.vcss_c`, `.vjs_c`/`.vts_c`) **[others, files]**. A compiled
script is a small header around the plain script text; a compiled layout is a binary tree only Valve's
`resourcecompiler.exe` (Workshop Tools) writes, and none of the projects wrote an encoder **[others]**. So:

- `build.py` takes the game's own `panorama/scripts/hud/huddemocontroller.vts_c` (from `pak01_dir.vpk` of the
  install it will run in), appends the data, `panel/core.js` and `panel/panel.js` to the script text, fixes the
  resource's sizes (`vres.py`) and writes a version 2 VPK holding that one file (`vpk.py`).
- No layout, no stylesheet, no copy of Valve's files in the repo. Valve's bar runs unchanged; our code runs after it
  in the same script, so `$.GetContextPanel()` is `CSGOHudDemoController`. It makes its own panels under the HUD
  root with `$.CreatePanel` and inline styles (CS2-insight-agent builds its whole HUD this way **[others]**).
- Each frame (`$.Schedule(0, …)`, Valve's own idiom **[files]**): `GetDemoControllerState()` gives `nTick`, pause,
  speed and the spectated pawn; the player is found by `GameStateAPI.GetHudPlayerXuid()`, else `GetDemoPlayers()`
  (pawn → controller), else the pawn index the file had. The panel shows weapon, speed, the word, the limit line and
  a 128-tick graph (curve, dashed limit, shot marks, key lanes) from the file's values for that tick.
- `encode.py` works the word out with float32 arithmetic from the plugin's own weapon table. It is a second port of
  the rules, unchecked against the plugin: fine for a spike, against measurement-spec rule 5 for a product.

```
python -I spikes/panorama/build.py --game "<cs2-test>\game\csgo" --history <demo>.hudhist --out cs_demo_ui_pano.vpk
python -I -m unittest discover -s spikes/panorama -p "test_*.py"
```

Tests (34, not in CI): the VPK bytes against the documented layout, the resource rewrite, the encoder, and the
appended script run in Node against a stand-in for Panorama (`panel/fake_panorama.js`): label texts for 520 ticks,
the three ways to find the player, the slow-motion glide, the fallback without a canvas. Checked by hand, not in the
tests (Valve's file isn't in the repo): on the real `huddemocontroller.vts_c` of October 2026 the rewrite keeps the
`RED2` and `STAT` blocks and round-trips byte for byte, and the combined 98 KB script passes `node --check`.

VPK details the others got wrong first **[others]**: cs2-demo-analyst crashed CS2 with the 48-byte MD5 block before
the file data and with a wrong tree; it also says version 1 fails, but SwiftDemoUIPro ships a version 1 session VPK.
The three projects end the file three different ways (48 bytes with the last MD5 zero; no MD5 section; VPKEdit's).
Ours writes all three MD5s as the format defines them, which none of them tested as such **[untested]**.

## Answers

### 1. Drawing

- CS2 has a `UICanvas` panel with `DrawSoftLinePointsJS(count, [x, y, …], width, softness, colour)` and
  `ClearJS(colour)` **[files]**: `hudwinpanel.js` draws the round's win-chance line with it, once per round, on a
  canvas the game creates. `LineGraph` (`SetData`, `SetGraphOptions`) draws the Premier rating history. No other
  polyline call is used from JS; `DrawLine`, `DrawPoly` exist only as C++ names.
- Whether a script can create a `UICanvas` with `$.CreatePanel`, and what redrawing about 55 polylines per tick
  costs, is **[untested]**. The JS side is cheap: laying out the graph takes 0.04 ms for 128 ticks and 0.15 ms for
  640 (Node 22 on this container, the same engine family). The panel redraws only when the tick or player changes
  and shows its own average draw time.
- Without a canvas: thin panels. The prototype falls back to one 3 px panel per tick (speed only). The others draw
  lines as rotated panels (`transform: rotateZ`), a fixed pool updated per frame **[others]**; CS2's CSS has
  `border: … dashed` **[files]**. CS2-insight-agent notes heavy work on `Schedule(0)` once took the client to about
  5 fps **[others]**, so 640 panels a tick is a risk, not a plan.

### 2. Data

- 6 bytes a tick (float32 speed, state byte, key byte) plus short change lists for weapon and pawn and the shot
  ticks: 1.4 MB per player-hour raw, 1.8 MB as base64 in the script, against 6.5 MB in the history file.
- A 66-minute map with 10 players (synthetic, 252,000 ticks): 20.6 MB of script. V8 compiles it in 34 ms; a
  4,096-tick chunk decodes in 1.5 ms on first use, all 620 chunks in 40 ms (Node 22, **[untested]** in CS2's V8 and
  in whatever CS2 does to a 20 MB resource on load).
- Loading per player on a switch: no way found. `$.AsyncWebRequest` is removed, there is no file read
  (`GameInterfaceAPI.FindFiles` returns names only), and a script reaches the game only through a layout's include
  or by being the layout's own script **[files]**. `BLoadLayout` could pull in a second layout with its own script,
  but that needs a compiled layout. So: everything in the one script, decoded lazily (as built), or only the
  players asked for (`--players`).
- The file changes per demo, so the VPK is written per session, like SwiftDemoUIPro's **[others]**. It fits the
  launcher's existing session folder `game\csgo\cs_demo_ui`; whether a plain file there is enough, without a VPK, is
  run 2 below **[untested]**.
- Shot verdicts, timing, hits, kills and the tally aren't encoded. They'd either be ported to JS (a second
  implementation of every rule) or worked out by `hud-history.exe` and stored per shot.

### 3. Which tick

Three separate gaps, all **[untested]**:

- **nTick against the file.** The plugin never trusts a fixed offset: the game's demo tick is a tick or two off the
  parser's and the state on screen trails it by 1 to 3 ticks at 4x, so it lines the file up by speed
  (findings 3, 26, 50). Panorama has no speed (`GameStateAPI` has ping, weapon, team; no velocity **[files]**), so
  it can only use a constant per playback speed (`--tick-offset`), measured once against the plugin. One tick off is
  the difference between ACCURATE and MOVING at a counter-strafe.
- **The lead under TrueView.** The plugin reads it from the pawn's simulation time. Every command in the demo
  carries how far ahead the client ran (`prediction_offset_ticks_x256`, finding 60, what TrueView replays by), so
  the history file could carry it per tick and the panel could solve "the newest tick whose command the client had
  made by the time on screen". `lead_rule.py` scores that and simpler rules (constant, demo tick + rounded latency)
  against the plugin's `panel_tick` in an existing `hud-ticks.csv`, per playback speed. It needs no game run: any
  TrueView log with `latency_ticks` will do (`m4/changelog-v2/val1`), with `tools/reference -usercmds` for the
  per-tick table. Bar to clear: the plugin's own panel tick is the drawn position's on 92.4% of moving rows at 1x.
  The plugin also waits for 4 ticks of running ahead and holds a life's last tick; a rule from the file has neither
  signal, only `cl_demo_predict`'s value, which a script can read **[files]**.
- **The glide.** With whole ticks, the share of a tick is the frame time since `nTick` changed, times the speed
  (`Glide` in `core.js`, `Date.now()` as Valve's script uses). It is right only if `nTick` changes on the frame the
  picture does, and it knows nothing after a pause between two ticks (finding 61). Check: `hud-frames.csv`'s
  `tick_fraction` against the readout's "glide" on screenshots at 0.25x.

### 4. `-insecure`

Unknown. All three VPK projects pass it and none says why or tried without **[others]**. The override touches no
DLL, but CS2 may still refuse changed search paths in secure mode.

A safe test (run 3): the CS2 test copy, a Steam account you can afford to lose, Steam offline, a demo only, no
server joined, no plugin DLL; `ingame.ps1 -NoInsecure -ThrowawayAccount`. The readout says "insecure no" if the
script ran. **Don't** try it on the main account or connect to any VAC-secured server with the line in
`gameinfo.gi`: what VAC or the server's file checks make of a replaced HUD script is not known, and the launcher's
rule that CS2 never runs without `-insecure` while our files are mounted should stay until someone shows otherwise.

### 5. CS2 updates

- `huddemocontroller.{xml,js,css}` changed in 9 commits in 2026 (3 in 2025) **[files]**. Two were rewrites
  (21 Jan: settings panel; 14 Oct: speed slider, player list, `GetDemoPlayers`, `SpectatePlayer`,
  `SetDemoTimeScale` added). One changed the state's shape (9 Feb: `HighlightIntervals`). On 23 Sep every layout's
  include suffix changed (`.vts_c` → `.vts`).
- Who that breaks: a shipped copy of the layout (SwiftDemoUIPro, cs2-demo-analyst) or of the script
  (CS2-insight-agent) goes stale with every one of those; SwiftDemoUIPro's bar stopped when the new script met its
  old layout **[others]**. Appending to the installed game's script at session time survives layout and script
  changes; it breaks only when a field we read changes. Of what the prototype reads, `nTick`, `bIsPaused`,
  `fTimeScale`, `nSpectatingPlayerId` held through 2026; `GetDemoPlayers` is two months old.
- Beside rather than over: yes, as built (own panels under the HUD root, Valve's layout untouched). Other routes:
  `hud.xml` (3 small changes in 2026) needs a compiled layout; the official `CSGOCustomHud` (24 Aug 2026) allows
  only Panel, Label, Image and Button, no scripts, and is driven by a server entity **[files]**.
- The `gameinfo.gi` line stays, with what it brings: cs2-demo-analyst saw Steam re-verify all files after changes
  **[others]**.

### 6. Lost and gained

| Lost | |
| --- | --- |
| Live reading | Nothing without a history file, nothing before protocol 14089, nothing until the file is written (15 s for 450 MB). The plugin shows the game's own values from the first frame. |
| CS:GO | No Panorama demo controller there. |
| Validation | `hud-ticks.csv`, `hud-frames.csv`, graph dumps: a script can only print to the console. The plugin would stay as the measuring tool. |
| Lining up | The file by speed, the lead by simulation time (3). |
| Mouse | Graph zoom, the menu, ◁ ▷: Panorama has clicks and sliders but no mouse-move event in HUD scripts **[others]**; each would be rebuilt from Valve's controls. |
| Fonts and exact drawing | Inline styles only, CS2's fonts. |

| Gained | |
| --- | --- |
| No DLL | Nothing for Smart App Control to block, no signing, no hooks or schema fields to break (58, 62). |
| Updates | 4 state fields and 3 calls instead of about 45 schema fields and 4 hooks. |
| Linux | The panel and `hud-history` are portable; the launcher isn't yet. |
| CS2's own controls | `GotoTick`, `SpectatePlayer`, `SetDemoTimeScale`, `SetPaused` from script. |

## The in-game run

Needs your OK and your Windows machine with the CS2 test copy. `ingame.ps1` was written from `tools\testbench.ps1`
and has never run: read it first. It refuses Steam's own install, builds the VPK from the test copy's own script,
adds marked lines to `gameinfo.gi`, and `-Cleanup` removes everything and checks the file's hash
(`tools\testbench.ps1 -CleanupOnly` also removes the lines).

**Run 1** (the one that matters): both panels side by side, TrueView on.

```
hud-history.exe -demo <demo> -out <demo>.hudhist
tools\reference -demo <demo> -out ref.csv -usercmds commands.csv
powershell -NoProfile -ExecutionPolicy Bypass -File spikes\panorama\ingame.ps1 -Demo <demo> -History <demo>.hudhist -PluginDll out\plugin-hud-Release\server.dll -Csv -TrueView
```

In the game, with CS2's demo bar: play 20 s of a round at 1x on a player who strafes; pause and step 5 ticks with
the plugin's ◁ TICK ▷, a screenshot each (`tools\ingame\capture.ps1`); 10 s at 0.25x with two screenshots; 10 s at
4x; switch player; seek back 15 s. Then:

```
powershell -NoProfile -ExecutionPolicy Bypass -File spikes\panorama\ingame.ps1 -Cleanup
python -I spikes\panorama\console_ticks.py <cs2-test>\pano-console.log <cs2-test>\pano.csv
python -I spikes\panorama\lead_rule.py <cs2-test>\pano.csv commands.csv
```

| | Look at | Means |
| --- | --- | --- |
| A | A second panel bottom left with a white curve; readout "canvas yes", "graph N ms" | Canvas from script works; N under 0.5 ms is fine. "canvas no" with bars: thin panels only. No panel and no `csdemoui` line in the log: the override didn't load (try run 2; check the log for a resource error). CS2 exits on load: the VPK or resource form is wrong. |
| B | `console_ticks.py`'s last line; paused screenshots: readout "nTick" against the plugin's tick under its graph | "nTick is the plugin's demo_tick": every existing log can stand in for Panorama, and C decides. Otherwise the offset per speed has to be measured first. |
| C | `lead_rule.py`'s best rule per speed | At or above 92% exact at 1x: the lead can come from the file. Well below: the panel would trail or lead the body, no-go. |
| D | Paused screenshots: both panels' speed, word and weapon | Same on every one once `--tick-offset` is the constant from B: the data path is right. |
| E | 0.25x screenshots: the two speeds; the readout's "glide" against `tick_fraction` in `pano.frames.csv` | Within a unit: the glide is good enough. |
| F | Frame rate with and without the VPK (CS2's own counter), 1x and 4x | The cost of the per-frame script. |
| G | Does CS2's own bar still work (seek, speed, player list)? | Appending didn't disturb Valve's script. |

**Run 2**, a minute: the same with `-Mount loose` and no plugin. A panel means a plain file in the session folder
is enough and the VPK writer isn't needed.

**Run 3**, only on a throwaway account (question 4): `-NoInsecure -ThrowawayAccount`, no plugin.

## Files

| | |
| --- | --- |
| `vpk.py` | VPK version 2 writer and reader; reads one file out of the game's `pak01` |
| `vres.py` | Compiled script resources: read and replace the script text |
| `hudhist.py` | History file reader; a synthetic file for tests |
| `encode.py` | Records → 6 bytes a tick, the word, the index |
| `build.py` | The generator |
| `panel/core.js`, `panel/panel.js` | The panel: logic, and the Panorama side |
| `panel/fake_panorama.js` | Stand-in for Panorama, for the tests |
| `lead_rule.py` | Scores lead rules against a plugin log (question 3) |
| `console_ticks.py` | Reads the panel's console lines; compares with the plugin's log |
| `ingame.ps1` | The run above |

Sources: [SwiftDemoUIPro](https://github.com/nicedayzhu/SwiftDemoUIPro),
[cs2-demo-analyst](https://github.com/B-LIPSTICK/cs2-demo-analyst) (`findings.md` 16 to 20),
[CS2-insight-agent](https://github.com/DrEAmSs59/CS2-insight-agent) (`pov/`, `backend/app/panorama_resource.py`),
[SourceMVM](https://github.com/Wockstajit/SourceMVM) (a DLL that injects script; not a VPK project),
[GameTracking-CS2](https://github.com/SteamDatabase/GameTracking-CS2).
