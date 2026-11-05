# cs-demo-ui

An in-game HUD for CS2 demo playback. It shows the spectated player's speed against their weapon's accuracy threshold, whether each shot was fired at accurate speed, the active weapon, and their keys.

Download it from the [releases page](https://github.com/kauffinger/cs-demo-ui/releases). [docs/how-to-use.md](docs/how-to-use.md) shows how to use it, with screenshots.

- `plugin/`: fork of CS Demo Manager's CS2 server plugin (MIT, © AkiVer), imported with its history. See [UPSTREAM.md](UPSTREAM.md).
- `launcher/`: `hud-launcher.exe`, which installs the plugin for one `-insecure` session only and removes it afterwards. See [launcher/README.md](launcher/README.md).
- `shared/`: the `gameinfo.gi` line editing used by both.

## Watching a demo

New here? [docs/how-to-use.md](docs/how-to-use.md) walks through it with screenshots.

Keep `hud-launcher.exe`, `server.dll` and `hud-history.exe` together, start Steam, and drag a `.dem` file onto `hud-launcher.exe`. Leave its window open: when CS2 closes, it removes the plugin again. Recordings made with `startmovie` are moved to `Videos\cs-demo-ui` first (`recordings = <folder>` in `hud-launcher.ini` picks another). `startmovie` leaves the HUD panel out, so to record the panel, use OBS with a Game Capture source.

## The panel

It appears at the right edge of the screen during demo playback, drawn like part of CS2's own HUD: no box, a black fade behind the text, everything right-aligned so "now" sits at the screen edge. Drag it to move it; it shows an outline while the mouse is over it. Top to bottom it answers, in order:

1. **Can the player shoot accurately right now?** **ACCURATE**, **MOVING** or **IN AIR**, with an icon, and the speed in u/s in the same color: green under the weapon's accuracy threshold (34% of its current max speed), amber above it, red near full speed or in the air. Within 0.05 u/s of the threshold either way it says **AT LIMIT** in yellow, "may be inaccurate": the demo can't show which side the game's speed was on, and the side decides. Crouch-walking at full speed is right there, and the game penalises it on about half the guns (docs/validation.md, finding 33). Green, yellow, amber and red mean the accuracy state and nothing else on the panel. If the demo's ground state can't be read (a CS2 update renamed the field), it says **UNKNOWN** in grey, "ground state unknown", and no shot is judged rather than guessed.
2. **How far off?** "27 under limit", "48 over limit", "just under limit" or "may be inaccurate", and a bar of speed against the max speed with the limit marked. The weapon and its limit are above the number ("AK-47 · limit 73", with "scoped" while scoped in).
3. **The last shot.** The verdict and the timing first ("MOVING 31 ms too early", "ACCURATE stopped 47 ms before", "no stop within 0.5 s", or "AT LIMIT may be inaccurate"), then its speed, how many shots the burst had and how long ago it was. It describes the first shot of the latest burst (shots less than 250 ms apart), and dims once it has left the graph. A shot is judged by the weapon and scope it was fired with: an AWP or scout unscopes on the tick it fires, and a player can switch weapons on that tick. When the player only got under the limit because a hit slowed them, the timing says **tagged** ("tagged 47 ms before", in pink) instead of "stopped": the hit made the stop, not the player.
4. **Why.** The last two seconds of demo ticks (labelled), newest on the right, or up to ten when the panel is stretched (below): speed over the dashed limit line, neutral while accurate and amber or red above it, with each gun shot marked as a green dot (accurate), a yellow "=" (at the limit), an amber cross (moving) or a red chevron (in the air). Under it, on the same time axis, a lane each for W, A, S, D, walk and duck shows when the key was held (the **KEYS** toggle folds them away). Their letters light up while the key is held right now. The gap between the last shot and the moment the player became accurate is shaded through the graph and the lanes and labelled ("31 ms early"). A hit (CS2 slows a player it damages) shows as a pink drop with an impact mark above it. It freezes on pause and stretches in slow motion. A tick the game drew no frame for still shows its keys, with a faint mark under the graph. After a seek or a switch of player it shows the seconds before the tick landed on, markers and shot row included: from what was watched in the last 32 seconds, and anywhere in the demo from the history file the launcher writes while CS2 starts ([docs/history.md](docs/history.md)).
5. **Which keys.** A panel of its own, laid out like the hand on the keys: W, then A S D, then WALK DUCK JUMP, with the two mouse buttons on the right, green while held (see below). The first-shot count that used to end the panel was removed in 1.1.0 (tester feedback); the per-tick log still counts first shots per round and per demo (`round_accurate` to `demo_total` in `hud-ticks.csv`).

The **keys panel** shows the keys held right now as CS2 key prompts (W; A, S, D; walk, duck, jump; the mouse buttons beside them), a held key lit green. It sits under the main panel until it's dragged somewhere else; from then on it keeps its own place (`hud_keys_pos`, saved like the main panel's). It's on by default; turn it off with `"hud_keyboard": false` in `game/csgo/cfg/csdm_settings.json` (with CS2 closed) or `hud_keyboard 0` in the console. The plugin's playback toolbar also has it (gear icon, **Keyboard** under **Pressed keys**), but that toolbar only shows after the `csdm_ui` console command; the toolbar CS2 shows by default is its own. The lanes read "no key data in this demo" until the demo has sent a full user command for the player; after a seek that's usually straight away.

While the mouse cursor is out (CS2's demo controls), the panel adds its own controls; they're hidden otherwise, so recordings don't show them. Top left, over the graph's left edge, **back 2 s** and **forward 2 s** jump through the demo and keep it playing, from a pause too (`demo_gototick`, then `demo_resume`; the graph keeps the seconds before the jump, as after any seek). **KEYS**, left of the graph, shows or hides the key lanes (`hud_key_lanes`). A grip on the panel's left edge stretches the graph and its lanes to show 2 to 10 seconds at the same scale (`hud_graph_seconds`); the rest of the panel stays put. Both settings are saved in `csdm_settings.json`.

Times are counted in demo ticks (15.6 ms each at 64 ticks). A shot is the weapon's magazine going down, so knives, grenades and the Zeus have none: they show speed only, against 250 u/s, with "no accuracy limit". Nothing on the panel moves on its own: every mark is the demo's value for the tick on screen.

At normal speed the game reads every tick, and every value is checked against the demo to the tick ([docs/validation.md](docs/validation.md)). At fast playback (2x, 4x) it reads only every few ticks. A shot then still lands on its own tick, from the weapon's last shot time, but its verdict is given only when the ticks around it prove it (the speed can't climb faster than the game's acceleration); otherwise it reads "tick skipped, play slower". Its speed shows as approximate ("~108 u/s") and its timing is left out.

The panel uses Saira Semi Condensed, embedded in the DLL (SIL Open Font License, see [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)). It's on by default. To turn it off, set `"csdm_buttons_overlay": false` in `game/csgo/cfg/csdm_settings.json`, or run `csdm_buttons_overlay 0` in the console.

## Building (Windows)

Needs Visual Studio 2026 (or its Build Tools) with the C++ desktop workload, which provides toolset v145, and Go 1.21 or later for the history reader (it fetches the pinned Go 1.27.3 itself).

```bash
git submodule update --init --recursive
msbuild plugin/cs2-server-plugin.sln -p:Configuration=Release -p:Platform=x64
powershell -NoProfile -ExecutionPolicy Bypass -File tools/history/build.ps1
msbuild launcher/launcher.vcxproj -p:Configuration=Release -p:Platform=x64
msbuild tests/tests.vcxproj -p:Configuration=Release -p:Platform=x64
out/tests-Release/hud_tests.exe
```

- The plugin builds to `out/plugin-hud-Release/server.dll`.
- The history reader builds to `out/history/hud-history.exe`, the same bytes on any machine. Its build leaves out the demo parser's only network code (a live-broadcast reader) and fails if any is left ([`build.ps1`](tools/history/build.ps1)).
- The launcher builds to `out/launcher-Release/hud-launcher.exe`, with copies of that `server.dll` and `hud-history.exe` beside it. It accepts only the two it was built with, so rebuild it after either.
- `-p:HudMinimal=false` builds upstream CSDM's behaviour instead, into `out/plugin-upstream-Release/`, for comparison.
- Build settings live in [`plugin/cs2-server-plugin/hud.props`](plugin/cs2-server-plugin/hud.props).

## Tools

- **Weapon max speeds** come from CS2's own weapon data. [`weapons.yml`](.github/workflows/weapons.yml) checks every night and proposes an update on the `weapons/update` branch when the table changes. By hand, from a GameTracking-CS2 commit at least 3 days old:

  ```bash
  python -I tools/gen_weapon_speeds.py --commit <GameTracking-CS2 sha>
  ```

- **Third-party code:** [`tools/third_party.py`](tools/third_party.py) lists what's inside the binaries. It writes `THIRD-PARTY-NOTICES.md`, which CI checks is current, and each release's SBOM. `go-check` checks `hud-history.exe` links exactly the Go modules it lists, with the licence texts kept in `tools/history/licences`.

- **Per-tick logs:** start the game with the environment variable `HUD_CSV=1`, or set `hud_csv 1` in the console. The plugin then writes `hud-ticks.csv` (the spectated player) and `hud-players.csv` (every player) next to `cs2.exe`, plus `hud-shots.csv` (every shot the first-shot count took), `hud-undrawn.csv` (ticks the game drew no frame for) and, in slow motion, `hud-frames.csv` (each frame). `tools/analyze_hud_csv.py` summarises them for tests T1 and T4.
- **Replaying a run offline:** `out/tests-Release/hud_tests.exe --replay [--spikes] hud-ticks.csv` feeds a logged run's inputs through the speed tracker with the networked velocity hidden, and scores it against that velocity. This tunes the position fallback without starting CS2.
- **Previewing the panel offline:** `msbuild tools\hud_preview\hud_preview.vcxproj -p:Configuration=Release -p:Platform=x64` builds `out/hud_preview-Release/hud_preview.exe`, which draws the panel with the plugin's own code on an offscreen Direct3D 11 target from a run logged with `HUD_CSV=1`, and saves PNGs: `hud_preview --game <CS2>\game --csv hud-ticks.csv --backdrop screenshot.png --crop --at 69672 panel.png`. `--frames FROM TO dir` saves every frame between two ticks (with `--timescale 0.25` for slow motion), `--hover`, `--no-input`, `--no-player out.png`, `--keyboard on|off`, `--keys-pos X,Y` (the keys panel moved away; docked under the panel otherwise), `--keys-hover`, `--lanes on|off` and `--graph-seconds 2..10` show the other states, `--controls` draws the panel's buttons as when the cursor is out, `--cursor X,Y` hovers one of them (screen pixels) and `--active replay_back|replay_forward|lanes_toggle|graph_resize` presses it, and `--bench N` times the panel's CPU cost, controls included when those flags are given. The game folder is only read for the fallback font (the panel's own fonts are embedded).
- **[`tools/testbench.ps1`](tools/testbench.ps1)** installs a local build into a *separate copy* of CS2, plays a demo with `-insecure`, collects the logs and removes everything afterwards. It refuses to touch Steam's own install.
- **[`tools/launcher_safety.ps1`](tools/launcher_safety.ps1)** runs the launcher's safety tests S1–S3 against that copy.
- **Graph history:** [`tools/history`](tools/history/main.go) builds `hud-history.exe`, which reads a demo into the file the plugin fills the graph from after a seek; the launcher runs it. `tools/compare_graph.py` checks a graph rebuilt after a seek against the one watching left ([docs/history.md](docs/history.md)).
- **Validation (M4):** [`docs/validation.md`](docs/validation.md) checks the HUD's per-tick log against an independent parser (`tools/reference`, demoinfocs-golang) on the demos listed in [`validation/corpus.json`](validation/corpus.json).
- **Shot report:** [`docs/shot-report.md`](docs/shot-report.md). `python -I tools/shot_report.py manifest.json` reads a set of demos with the HUD's rules and writes, for every gun shot and duel, whether the shooter was over the accuracy line, how early, and who won, with summary tables and a page of charts comparing groups of demos (skill levels) and named players. `tools/watch_list.py` turns a player's chosen duels into a playlist the plugin plays with the HUD on screen.

## Releasing

Only [`release.yml`](.github/workflows/release.yml) builds release files, never a local machine:

```bash
git tag v1.0.0
git push origin v1.0.0
```

Or, for a draft from the current `main` whose tag is made on publishing: `gh workflow run release.yml -f version=1.0.0-rc.1`.

The workflow builds `server.dll`, `hud-history.exe` and `hud-launcher.exe` twice in two folders and requires identical binaries. It then runs the tests and packages the zip, symbols, SBOM and `SHA256SUMS.txt`, attests them (public repository only), and saves a **draft** release. Review the draft, then publish it on GitHub. [docs/code-signing.md](docs/code-signing.md) explains how a download can be checked.

## Licence

cs-demo-ui is MIT licensed ([LICENSE](LICENSE)). `plugin/` is CS Demo Manager's plugin, under its own MIT licence ([plugin/LICENSE](plugin/LICENSE), © AkiVer). [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) covers everything in the release binaries, including Valve's SDK headers, which are not open source.

## Never

The real tool never asks you to disable antivirus, add exclusions, run as admin, open password-protected archives, or log in to Steam.
