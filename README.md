# cs-demo-ui

In-game HUD for CS2 demo playback. For the spectated player it shows:

- speed against the weapon's accuracy limit
- whether each shot was fired at accurate speed, and how well it was timed
- the keys they held

**Download:** [releases](https://github.com/kauffinger/cs-demo-ui/releases) · **Guide with screenshots:** [docs/how-to-use.md](docs/how-to-use.md)

## Use

1. Keep `hud-launcher.exe`, `server.dll` and `hud-history.exe` in one folder.
2. Start Steam.
3. Drag a `.dem` file onto `hud-launcher.exe`. Leave its window open: it removes the plugin when CS2 closes.

The launcher turns on CS2's TrueView (`cl_demo_predict 2`) when `hud-history.exe` is there: the player you follow is drawn as they saw themselves, a few ticks ahead of the server (1 to 3 on LAN, up to 7 in matchmaking), and once the demo's history lines up the panel shows that tick too. For the server's view: `hud-launcher match.dem -- +cl_demo_predict 0`.

The camera starts on you (the Steam account signed in) when you're in the demo, and comes back to you after a death or a seek; `--player <SteamID64>` or `player = …` in `hud-launcher.ini` follows someone else, `off` nobody; switching to another player while they're alive, or jumping to their shot, follows them instead. The launcher's window says what the HUD is doing while CS2 runs (including what a CS2 update left it unable to read), and when CS2 closes it sums up the player's first shots in the whole demo with one thing to practise, pooled with their last demos in `%LOCALAPPDATA%\cs-demo-ui\progress.csv`.

**Recording:** `startmovie` leaves the panel out; use OBS with a Game Capture source. `startmovie` files are moved to `Videos\cs-demo-ui` before the plugin is removed (`recordings = <folder>` in `hud-launcher.ini` picks another).

## The panel

![The panel with its five parts numbered](docs/images/how-to-use/panel-parts.png)

Right edge of the screen, styled like CS2's HUD. Drag to move.

| # | Part | Shows |
|---|---|---|
| 1 | State | **ACCURATE**, **MOVING** or **IN AIR**, and speed in u/s. Green under the limit, amber over, red near full speed or in the air. Pink **TAGGED** while a hit slows the player, with how much of their top speed they can reach ("slowed to 31%"). |
| 2 | Distance | "27 under limit" / "48 over limit", a speed bar, weapon and limit ("AK-47 · limit 73"). Limit = 34% of the weapon's current max speed. |
| 3 | Last shot | Folded away until **INFO** opens it. The latest burst's first shot, its timing in large type in the verdict's colour: "stopped 47 ms before", "31 ms too early", "no stop within 0.5 s". Pink **tagged** when a hit slowed the player, not their own stop. The verdict word shows until the timing is known, and in the air. |
| 4 | Graph | The last 2 s (up to 10 s) of speed against the limit, with shots, hits and lanes for W, A, S, D, walk and duck. Shots are a dot when accurate and a cross when not, white, green when they did damage to an enemy. Each hit taken has a pink impact mark and, above the graph, how long its aim punch moved the player's bullets ("+26 ms"). |
| 5 | Keys panel | Keys and mouse buttons held now. Docked under the panel until dragged. |

**Controls** show only while the mouse cursor does, so recordings leave them out: **back/forward 2, 5 or 10 s** (jump and keep playing, at 1x if faster), **◁ 4/17 ▷** (jump to the previous or next moving or airborne first shot of the player on screen, in the whole demo: plays the 1.5 s before at 1x and pauses 0.5 s after), **KEYS** (fold the lanes), **INFO** (show the shot row), the grip on the left edge (stretch the graph to 10 s), and the mouse wheel over the graph (zoom in, down to 0.25 s across). The replay buttons and ◁ ▷ sit in a strip on top of the panel that can be dragged anywhere. Point at a shot on the graph to see its burst in the shot row; click it to replay it. The menu (**≡**) switches ◁ ▷ to every kill in the demo, writes a spreadsheet of them, and turns most parts of the panel off, so a clip shows only what it's about ([review every kill](docs/how-to-use.md#review-every-kill)). Settings (`hud-launcher --settings`) and console commands: [guide](docs/how-to-use.md#adjust-the-panel).

### Details

- **AT LIMIT** (yellow): within 0.05 u/s of the limit. The demo can't show which side the game's speed was on. Full-speed crouch-walking lands here; the game penalises it on about half the guns ([finding 33](docs/validation.md)).
- **UNKNOWN** (grey): the ground state, or a scoped gun's scope, can't be read (a CS2 update renamed the field). No shot is judged.
- **After a CS2 update** the panel says what it can't read instead of showing a wrong value: "hits off" or "off: shots, scope, hits" at the end of the top line, "limit ?" for a scoped gun, "can't read shots: CS2 update" in the shot row, "can't read players: CS2 update" when nothing can be read ([hud_fields.h](plugin/cs2-server-plugin/hud_fields.h)). Test runs fake it with `HUD_DEV_HIDE_FIELD` (`tools/testbench.ps1 -HideField`).
- A shot is the magazine going down. A burst is shots fired before the gun recovered from the one before, by CS2's own recovery time for that gun (an AK-47 tap 0.37 s, 0.31 s crouched, longer after a spray; a Desert Eagle 0.81 s), so a burst's first shot is a fresh one. The shot row dims once the shot leaves the graph. Each shot is judged with the weapon and scope it was fired with (AWP and scout unscope on the firing tick; a weapon switch can land on it too).
- Knives, grenades and the Zeus: speed only, against 250 u/s.
- Every value is the demo's value for the tick on screen (15.6 ms at 64 ticks), or with TrueView for the followed player's own tick, from the history file. Pause freezes the panel; slow motion stretches it.
- At 1x every tick is read and checked against the demo ([docs/validation.md](docs/validation.md)). At 2x/4x ticks are skipped: a shot keeps its own tick but gets a verdict only if the ticks around it prove it, else "tick skipped, play slower"; its speed shows as "~108 u/s" and its timing is left out.
- After a seek or player switch the graph still shows the seconds before: from the last 32 s watched, or from the history file the launcher writes while CS2 starts ([docs/history.md](docs/history.md)).
- A tick with no drawn frame still shows its keys, with a faint mark under the graph. The lanes read "no key data in this demo" until the demo sends a full user command for the player (after a seek, usually at once).
- Off switches: `csdm_buttons_overlay 0` (both panels); for the keys panel, **Keys panel** in the panel's menu (≡) or `hud_keyboard 0`; or the same keys in `game/csgo/cfg/csdm_settings.json`.

## Build (Windows)

Needs Visual Studio 2026 or Build Tools with the C++ desktop workload (toolset v145), Go 1.21+ (it fetches the Go toolchain pinned in [`tools/pins.txt`](tools/pins.txt) itself) and Python 3.

```bash
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1
```

It fetches missing submodules, builds the plugin, the history reader, the launcher and the unit tests in that order, and runs the tests. `-Ci` adds every check CI runs, `-Clean` rebuilds from nothing, `-Version <x.y.z>` sets the launcher's version, and `-Upstream` builds only the plugin as upstream CSDM builds it. CI runs the same script.

| Output | Notes |
|---|---|
| `out/plugin-hud-Release/server.dll` | The plugin. |
| `out/history/hud-history.exe` | History reader. Same bytes on any machine. Built without the demo parser's network code; the build fails if any is left ([`tools/history/build.ps1`](tools/history/build.ps1)). |
| `out/launcher-Release/hud-launcher.exe` | Launcher, with copies of both files above. Accepts only those builds: rebuild it after either changes. |
| `out/plugin-upstream-Release/` | With `-Upstream`: upstream CSDM's behaviour, for comparison. |

Build settings: [`hud.props`](plugin/cs2-server-plugin/hud.props). Our C++ (plugin `hud_*` files, launcher, tests, `hud_preview`) builds at `/W4` with warnings as errors; upstream's files keep their own settings. The unit tests run under AddressSanitizer.

**Formatting** (CI checks it): our files only, with the clang-format pinned in `tools/requirements-format.txt`. Format before committing; `--install` fetches the pinned version into `out/clang-format` the first time:

```bash
python -I tools/format.py --install
```

Go code: `gofmt -w`.

| Folder | Contents |
|---|---|
| `plugin/` | Fork of CS Demo Manager's CS2 server plugin (MIT, © AkiVer), with its history. Syncing: [UPSTREAM.md](UPSTREAM.md). |
| `launcher/` | `hud-launcher.exe`: installs the plugin for one `-insecure` session, then removes it. [launcher/README.md](launcher/README.md). |
| `shared/` | What the plugin and the launcher both use: the names and log lines they agree on (`hud_contract.h`), `gameinfo.gi` editing, the kill sheet's file, Windows file and text helpers. |

## Tools

| Tool | Does |
|---|---|
| [`testbench.ps1`](tools/testbench.ps1) | Installs a local build into a *separate copy* of CS2, plays a demo with `-insecure`, collects the logs, removes everything. Refuses Steam's own install. |
| [`launcher_safety.ps1`](tools/launcher_safety.ps1) | Launcher safety tests S1–S3 on that copy. |
| Per-tick logs | `HUD_CSV=1` env var or `hud_csv 1`. Writes next to `cs2.exe`: `hud-ticks.csv` (spectated player, incl. first-shot counts `round_accurate`…`demo_total`), `hud-players.csv`, `hud-shots.csv`, `hud-undrawn.csv`, and in slow motion `hud-frames.csv`. |
| `hud_tests.exe --replay [--spikes] hud-ticks.csv` | Replays a logged run with the networked velocity hidden and scores the position fallback against it. Tunes it without CS2. |
| `hud_preview` | Draws the panel with the plugin's code offscreen and saves PNGs. Build `tools\hud_preview\hud_preview.vcxproj`; flags at the top of [`hud_preview.cpp`](tools/hud_preview/hud_preview.cpp). |
| [`tools/history`](tools/history/main.go) | Builds `hud-history.exe`. `tools/compare_graph.py` checks a graph rebuilt after a seek ([docs/history.md](docs/history.md)). |
| Validation | HUD log vs an independent parser (`tools/reference`, demoinfocs-golang) on [`validation/corpus.json`](validation/corpus.json): [docs/validation.md](docs/validation.md). |
| Shot report | `python -I tools/shot_report.py manifest.json`: per shot and duel, over the line or not, how early, who won; tables and charts per demo group and player. `tools/watch_list.py` turns chosen duels into a playlist. [docs/shot-report.md](docs/shot-report.md). |
| Weapon speeds | From CS2's weapon data. [`weapons.yml`](.github/workflows/weapons.yml) checks nightly and proposes changes on `weapons/update`. By hand (commit ≥ 3 days old): `python -I tools/gen_weapon_speeds.py --commit <GameTracking-CS2 sha>`. |
| [`third_party.py`](tools/third_party.py) | Writes `THIRD-PARTY-NOTICES.md` (CI checks it's current) and each release's SBOM. `go-check` checks `hud-history.exe` links exactly the listed Go modules (licences in `tools/history/licences`). |

Example preview:

```bash
hud_preview --game <CS2>\game --csv hud-ticks.csv --backdrop screenshot.png --crop --at 69672 panel.png
```

## Release

Only [`release.yml`](.github/workflows/release.yml) builds release files, never a local machine.

```bash
git tag v1.0.0
git push origin v1.0.0
```

Or a draft from `main`, tagged on publishing: `gh workflow run release.yml -f version=1.0.0-rc.1`.

The workflow builds everything twice and requires identical binaries, runs the tests, packages zip, symbols, SBOM and `SHA256SUMS.txt`, attests them (public repo only), and saves a **draft**. Review, then publish on GitHub. Verifying a download: [docs/code-signing.md](docs/code-signing.md).

## Licence

MIT ([LICENSE](LICENSE)). `plugin/` keeps CS Demo Manager's MIT licence ([plugin/LICENSE](plugin/LICENSE), © AkiVer). Font: Saira Semi Condensed, embedded, SIL Open Font License. [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) covers everything in the release binaries, including Valve's SDK headers, which are not open source.

## Safety

The real tool never asks you to disable antivirus, add exclusions, run as admin, open password-protected archives, or log in to Steam.
