# cs-demo-ui

In-game HUD for CS2 demo playback: the spectated player's speed against their weapon's accuracy threshold, whether each shot was at accurate speed, the active weapon, and their keys.

Download from the [releases page](https://github.com/kauffinger/cs-demo-ui/releases). Guide with screenshots: [docs/how-to-use.md](docs/how-to-use.md).

- `plugin/`: fork of CS Demo Manager's CS2 server plugin (MIT, © AkiVer), imported with its history. See [UPSTREAM.md](UPSTREAM.md).
- `launcher/`: `hud-launcher.exe`, installs the plugin for one `-insecure` session and removes it afterwards. See [launcher/README.md](launcher/README.md).
- `shared/`: `gameinfo.gi` line editing used by both.

## Watching a demo

Keep `hud-launcher.exe`, `server.dll` and `hud-history.exe` together, start Steam, and drag a `.dem` file onto `hud-launcher.exe`. Leave its window open: it removes the plugin when CS2 closes.

`startmovie` recordings are moved to `Videos\cs-demo-ui` first (`recordings = <folder>` in `hud-launcher.ini` picks another). `startmovie` leaves the panel out; to record it, use OBS with a Game Capture source.

## The panel

Right edge of the screen during playback, styled like CS2's HUD: no box, a black fade behind the text, right-aligned so "now" is at the screen edge. Drag to move; outlined on hover. Top to bottom:

1. **Can the player shoot accurately now?** **ACCURATE**, **MOVING** or **IN AIR** with an icon, and the speed in u/s in the same color: green under the weapon's accuracy threshold (34% of its current max speed), amber above, red near full speed or in the air. Within 0.05 u/s of the threshold either way: **AT LIMIT** in yellow, "may be inaccurate" (the demo can't show which side the game's speed was on, and the side decides). Full-speed crouch-walking lands here; the game penalises it on about half the guns (docs/validation.md, finding 33). Green, yellow, amber and red mean accuracy state only. If the ground state can't be read (a CS2 update renamed the field): **UNKNOWN** in grey, "ground state unknown", and no shot is judged.
2. **How far off?** "27 under limit", "48 over limit", "just under limit" or "may be inaccurate", and a bar of speed against max speed with the limit marked. Weapon and limit above the number ("AK-47 · limit 73", plus "scoped" while scoped).
3. **The last shot.** Verdict and timing ("MOVING 31 ms too early", "ACCURATE stopped 47 ms before", "no stop within 0.5 s", "AT LIMIT may be inaccurate"), then its speed, the burst's shot count and how long ago. Describes the first shot of the latest burst (shots < 250 ms apart); dims once off the graph. Judged by the weapon and scope it was fired with (AWP and scout unscope on the firing tick; a player can switch weapons on that tick). If the player only got under the limit because a hit slowed them, the timing says **tagged** ("tagged 47 ms before", pink) instead of "stopped".
4. **Why.** Graph of the last 2 s of demo ticks (labelled; up to 10 s when stretched), newest on the right: speed over the dashed limit line, neutral while accurate, amber or red above. Gun shots: green dot (accurate), yellow "=" (at limit), amber cross (moving), red chevron (in air). Below, on the same time axis, lanes for W, A, S, D, walk and duck show when each was held (**KEYS** folds them away); letters light while held now. The gap between the last shot and becoming accurate is shaded through graph and lanes and labelled ("31 ms early"). A hit (CS2 slows a player it damages) is a pink drop with an impact mark above. Freezes on pause, stretches in slow motion. A tick the game drew no frame for still shows its keys, with a faint mark under the graph. After a seek or player switch it shows the seconds before the new tick, markers and shot row included: from what was watched in the last 32 s, or anywhere in the demo from the history file the launcher writes while CS2 starts ([docs/history.md](docs/history.md)).
5. **Which keys.** The keys panel (below). First shots per round and per demo are still counted in the per-tick log (`round_accurate` to `demo_total` in `hud-ticks.csv`).

**Keys panel:** the keys held now as CS2 key prompts, laid out like the hand: W; A S D; WALK DUCK JUMP; the two mouse buttons on the right. Held keys light green. Docked under the main panel until dragged, then keeps its own position (`hud_keys_pos`, saved like the main panel's). On by default. Turn off with `"hud_keyboard": false` in `game/csgo/cfg/csdm_settings.json` (CS2 closed), `hud_keyboard 0` in the console, or the plugin's playback toolbar (gear icon, **Pressed keys** → **Keyboard**), which only shows after the `csdm_ui` console command (CS2's default toolbar is a different one). The lanes read "no key data in this demo" until the demo has sent a full user command for the player; after a seek that's usually at once.

**Controls** show only while the mouse cursor is out (CS2's demo controls), so recordings don't include them:

- **back 2 s** / **forward 2 s** (top left, over the graph): jump and keep playing, from a pause too (`demo_gototick`, then `demo_resume`). The graph keeps the seconds before the jump.
- **KEYS** (left of the graph): show or hide the key lanes (`hud_key_lanes`).
- Grip on the left edge: stretch graph and lanes to 2–10 s at the same scale (`hud_graph_seconds`); the rest stays put.

Both settings are saved in `csdm_settings.json`.

Details:

- Times are in demo ticks (15.6 ms each at 64 ticks).
- A shot is the magazine going down. Knives, grenades and the Zeus have none: speed only, against 250 u/s, "no accuracy limit".
- Nothing moves on its own: every mark is the demo's value for the tick on screen.
- At normal speed every tick is read and every value is checked against the demo to the tick ([docs/validation.md](docs/validation.md)). At 2x/4x only every few ticks are read: a shot still lands on its own tick (from the weapon's last shot time), but gets a verdict only when the ticks around it prove it (speed can't climb faster than the game's acceleration); otherwise "tick skipped, play slower". Its speed shows as approximate ("~108 u/s") and its timing is left out.
- Font: Saira Semi Condensed, embedded in the DLL (SIL Open Font License, see [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)).
- The panel is on by default. Turn off with `"csdm_buttons_overlay": false` in `game/csgo/cfg/csdm_settings.json` or `csdm_buttons_overlay 0` in the console.

## Building (Windows)

Needs Visual Studio 2026 (or Build Tools) with the C++ desktop workload (toolset v145), and Go 1.21+ for the history reader (it fetches the pinned Go 1.27.3 itself).

```bash
git submodule update --init --recursive
msbuild plugin/cs2-server-plugin.sln -p:Configuration=Release -p:Platform=x64
powershell -NoProfile -ExecutionPolicy Bypass -File tools/history/build.ps1
msbuild launcher/launcher.vcxproj -p:Configuration=Release -p:Platform=x64
msbuild tests/tests.vcxproj -p:Configuration=Release -p:Platform=x64
out/tests-Release/hud_tests.exe
```

| Output | Notes |
|---|---|
| `out/plugin-hud-Release/server.dll` | Plugin. |
| `out/history/hud-history.exe` | History reader; same bytes on any machine. Built without the demo parser's only network code (a live-broadcast reader); the build fails if any is left ([`build.ps1`](tools/history/build.ps1)). |
| `out/launcher-Release/hud-launcher.exe` | Launcher, with copies of that `server.dll` and `hud-history.exe` beside it. Accepts only those two builds, so rebuild it after either. |
| `out/plugin-upstream-Release/` | With `-p:HudMinimal=false`: upstream CSDM's behaviour, for comparison. |

Build settings: [`plugin/cs2-server-plugin/hud.props`](plugin/cs2-server-plugin/hud.props).

## Tools

- **Weapon max speeds** come from CS2's weapon data. [`weapons.yml`](.github/workflows/weapons.yml) checks nightly and proposes an update on the `weapons/update` branch when the table changes. By hand, from a GameTracking-CS2 commit at least 3 days old:

  ```bash
  python -I tools/gen_weapon_speeds.py --commit <GameTracking-CS2 sha>
  ```

- **Third-party code:** [`tools/third_party.py`](tools/third_party.py) lists what's in the binaries and writes `THIRD-PARTY-NOTICES.md` (CI checks it's current) and each release's SBOM. `go-check` checks `hud-history.exe` links exactly the Go modules it lists, with licence texts in `tools/history/licences`.
- **Per-tick logs:** start the game with env var `HUD_CSV=1`, or `hud_csv 1` in the console. Writes next to `cs2.exe`: `hud-ticks.csv` (spectated player), `hud-players.csv` (every player), `hud-shots.csv` (every shot the first-shot count took), `hud-undrawn.csv` (ticks with no frame drawn) and, in slow motion, `hud-frames.csv` (each frame). `tools/analyze_hud_csv.py` summarises them for tests T1 and T4.
- **Offline replay:** `out/tests-Release/hud_tests.exe --replay [--spikes] hud-ticks.csv` feeds a logged run's inputs through the speed tracker with the networked velocity hidden and scores it against that velocity. Tunes the position fallback without CS2.
- **Offline panel preview:** `msbuild tools\hud_preview\hud_preview.vcxproj -p:Configuration=Release -p:Platform=x64` builds `out/hud_preview-Release/hud_preview.exe`. It draws the panel with the plugin's own code on an offscreen Direct3D 11 target from a `HUD_CSV=1` run and saves PNGs: `hud_preview --game <CS2>\game --csv hud-ticks.csv --backdrop screenshot.png --crop --at 69672 panel.png`. The game folder is only read for the fallback font (the panel's fonts are embedded). Flags:
  - `--frames FROM TO dir`: every frame between two ticks (`--timescale 0.25` for slow motion).
  - Other states: `--hover`, `--no-input`, `--no-player out.png`, `--keyboard on|off`, `--keys-pos X,Y` (keys panel moved; docked otherwise), `--keys-hover`, `--lanes on|off`, `--graph-seconds 2..10`.
  - `--controls` draws the buttons shown when the cursor is out; `--cursor X,Y` hovers one (screen pixels); `--active replay_back|replay_forward|lanes_toggle|graph_resize` presses it.
  - `--bench N` times the panel's CPU cost, including controls when those flags are given.
- **[`tools/testbench.ps1`](tools/testbench.ps1)** installs a local build into a *separate copy* of CS2, plays a demo with `-insecure`, collects the logs and removes everything. Refuses to touch Steam's own install.
- **[`tools/launcher_safety.ps1`](tools/launcher_safety.ps1)** runs the launcher's safety tests S1–S3 against that copy.
- **Graph history:** [`tools/history`](tools/history/main.go) builds `hud-history.exe` (run by the launcher), which reads a demo into the file the plugin fills the graph from after a seek. `tools/compare_graph.py` checks a graph rebuilt after a seek against the one watching left ([docs/history.md](docs/history.md)).
- **Validation (M4):** [`docs/validation.md`](docs/validation.md) checks the HUD's per-tick log against an independent parser (`tools/reference`, demoinfocs-golang) on the demos in [`validation/corpus.json`](validation/corpus.json).
- **Shot report:** [`docs/shot-report.md`](docs/shot-report.md). `python -I tools/shot_report.py manifest.json` reads a set of demos with the HUD's rules and writes, per gun shot and duel, whether the shooter was over the accuracy line, how early, and who won, with summary tables and charts comparing demo groups (skill levels) and named players. `tools/watch_list.py` turns a player's chosen duels into a playlist the plugin plays with the HUD on.

## Releasing

Only [`release.yml`](.github/workflows/release.yml) builds release files, never a local machine:

```bash
git tag v1.0.0
git push origin v1.0.0
```

Or a draft from current `main`, tagged on publishing: `gh workflow run release.yml -f version=1.0.0-rc.1`.

The workflow builds `server.dll`, `hud-history.exe` and `hud-launcher.exe` twice in two folders and requires identical binaries, runs the tests, packages the zip, symbols, SBOM and `SHA256SUMS.txt`, attests them (public repository only), and saves a **draft** release. Review it, then publish on GitHub. Verifying a download: [docs/code-signing.md](docs/code-signing.md).

## Licence

MIT ([LICENSE](LICENSE)). `plugin/` is CS Demo Manager's plugin under its own MIT licence ([plugin/LICENSE](plugin/LICENSE), © AkiVer). [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) covers everything in the release binaries, including Valve's SDK headers, which are not open source.

## Never

The real tool never asks you to disable antivirus, add exclusions, run as admin, open password-protected archives, or log in to Steam.
