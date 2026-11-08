# cs-demo-ui

In-game HUD for CS2 demo playback. For the spectated player it shows:

- speed against the weapon's accuracy limit
- whether each shot was fired at accurate speed, and how well it was timed
- the keys they held

![The panel with its five parts numbered](docs/images/how-to-use/panel-parts.png)

**Download:** [releases](https://github.com/kauffinger/cs-demo-ui/releases) · **Guide with screenshots:** [docs/how-to-use.md](docs/how-to-use.md)

## Use

1. Keep `hud-launcher.exe`, `server.dll` and `hud-history.exe` in one folder.
2. Start Steam.
3. Drag a `.dem` file onto `hud-launcher.exe`. Leave its window open: it removes the plugin when CS2 closes.

CS2 runs with `-insecure`, so VAC is off for that session. The [guide](docs/how-to-use.md) covers reading the panel, its controls and [settings](docs/how-to-use.md#adjust-the-panel), [reviewing every kill](docs/how-to-use.md#review-every-kill), recording and troubleshooting. What each value means and how it's checked: [docs/measurement-spec.md](docs/measurement-spec.md), [docs/validation.md](docs/validation.md).

## Build (Windows)

Needs Visual Studio 2026 or Build Tools with the C++ desktop workload (toolset v145), Go 1.21+ (it fetches the Go toolchain pinned in [`tools/pins.txt`](tools/pins.txt)) and Python 3.

```bash
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1
```

It fetches missing submodules, builds the plugin, the history reader, the launcher and the unit tests in that order, and runs the tests. CI runs the same script. `-Ci` adds every check CI runs, `-Clean` rebuilds from nothing, `-Version <x.y.z>` sets the launcher's version, and `-Upstream` builds only the plugin as upstream CSDM builds it.

| Output | Notes |
|---|---|
| `out/plugin-hud-Release/server.dll` | The plugin. |
| `out/history/hud-history.exe` | History reader. Same bytes on any machine. Built without the demo parser's network code; the build fails if any is left ([`tools/history/build.ps1`](tools/history/build.ps1)). |
| `out/launcher-Release/hud-launcher.exe` | Launcher, with copies of both files above. Accepts only those builds: rebuild it after either changes. |
| `out/plugin-upstream-Release/` | With `-Upstream`: upstream CSDM's behaviour, for comparison. |

Build settings: [`hud.props`](plugin/cs2-server-plugin/hud.props). Our C++ (plugin `hud_*` files, launcher, tests, `hud_preview`) builds at `/W4` with warnings as errors; upstream's files keep their own settings. The unit tests run under AddressSanitizer.

**Formatting** (CI checks it): our files only, with the clang-format pinned in `tools/requirements-format.txt`. `--install` fetches it into `out/clang-format` the first time:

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
| [`testbench.ps1`](tools/testbench.ps1) | Installs a local build into a *separate copy* of CS2, plays a demo with `-insecure`, collects the logs, removes everything. Refuses Steam's own install. `-HideField` fakes a field a CS2 update renamed (`HUD_DEV_HIDE_FIELD`, [`hud_fields.h`](plugin/cs2-server-plugin/hud_fields.h)). |
| [`launcher_safety.ps1`](tools/launcher_safety.ps1) | Launcher safety tests S1–S3 on that copy. |
| Per-tick logs | `HUD_CSV=1` env var or `hud_csv 1`. Writes next to `cs2.exe`: `hud-ticks.csv` (spectated player, incl. first-shot counts `round_accurate`…`demo_total`), `hud-players.csv`, `hud-shots.csv`, `hud-undrawn.csv`, and in slow motion `hud-frames.csv`. |
| `hud_tests.exe --replay [--spikes] hud-ticks.csv` | Replays a logged run with the networked velocity hidden and scores the position fallback against it, without CS2. |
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
