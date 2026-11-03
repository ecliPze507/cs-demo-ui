# cs-demo-ui

An in-game HUD for CS2 demo playback. It shows the spectated player's speed against their weapon's accuracy threshold, whether each shot was fired at accurate speed, the active weapon, and their keys.

Work in progress; nothing here is released yet.

- `plugin/`: fork of CS Demo Manager's CS2 server plugin (MIT, © AkiVer), imported with its history. See [UPSTREAM.md](UPSTREAM.md).
- `launcher/`: `hud-launcher.exe`, which installs the plugin for one `-insecure` session only and removes it afterwards. See [launcher/README.md](launcher/README.md).
- `shared/`: the `gameinfo.gi` line editing used by both.

## Watching a demo

Keep `hud-launcher.exe` and `server.dll` together, start Steam, and drag a `.dem` file onto `hud-launcher.exe`. Leave its window open: when CS2 closes, it removes the plugin again. Recordings made with `startmovie` are moved to `Videos\cs-demo-ui` first (`recordings = <folder>` in `hud-launcher.ini` picks another).

## The panel

It appears at the right edge of the screen during demo playback, and can be dragged.

- **Speed:** the spectated player's horizontal speed in u/s. It turns green at or below the weapon's accuracy threshold (34% of its current max speed), amber to orange above it, and red near full speed. Crouch-walking moves at exactly the threshold, and counts as accurate.
- **Bar:** speed as a fraction of the max speed, with a tick at the threshold.
- **Graph:** the last 128 demo ticks, with the threshold as a dashed line. It freezes on pause and stretches in slow motion.
- **Shots:** each gun shot is marked on the graph: a green dot when it was fired on the ground at or below the threshold, a cross when not (amber to red by speed, red in the air). The row under the graph describes the first shot of the latest burst (shots less than 250 ms apart):
  - **ACCURATE**, **MOVING** or **IN AIR**, with the speed and how many shots the burst had;
  - the timing: how long the player had been accurate when they fired ("stopped 47 ms before"), or for a missed stop, how much later they would have been accurate ("31 ms too early", or "kept moving" after half a second).

  Times are counted in demo ticks (15.6 ms each at 64 ticks). A shot is the weapon's magazine going down, so knives, grenades and the Zeus have none.
- **Keys:** walk, W/A/S/D, jump, duck, fire and right-click as the demo recorded them, for the tick on screen. They read "no input data" until the demo has sent a full user command for the player; after a seek that's usually straight away.
- **Non-guns:** knives, grenades, C4 and the Zeus show speed only, against 250 u/s, with no threshold.

The panel is on by default. To turn it off, set `"csdm_buttons_overlay": false` in `game/csgo/cfg/csdm_settings.json`, or run `csdm_buttons_overlay 0` in the console.

## Building (Windows)

Needs Visual Studio 2026 (or its Build Tools) with the C++ desktop workload, which provides toolset v145.

```bash
git submodule update --init --recursive
msbuild plugin/cs2-server-plugin.sln -p:Configuration=Release -p:Platform=x64
msbuild launcher/launcher.vcxproj -p:Configuration=Release -p:Platform=x64
msbuild tests/tests.vcxproj -p:Configuration=Release -p:Platform=x64
out/tests-Release/hud_tests.exe
```

- The plugin builds to `out/plugin-hud-Release/server.dll`.
- The launcher builds to `out/launcher-Release/hud-launcher.exe`, with a copy of that `server.dll` beside it. It accepts only the `server.dll` it was built with, so rebuild it after the plugin.
- `-p:HudMinimal=false` builds upstream CSDM's behaviour instead, into `out/plugin-upstream-Release/`, for comparison.
- Build settings live in [`plugin/cs2-server-plugin/hud.props`](plugin/cs2-server-plugin/hud.props).

## Tools

- **Weapon max speeds** come from CS2's own weapon data. [`weapons.yml`](.github/workflows/weapons.yml) checks every night and proposes an update on the `weapons/update` branch when the table changes. By hand, from a GameTracking-CS2 commit at least 3 days old:

  ```bash
  python -I tools/gen_weapon_speeds.py --commit <GameTracking-CS2 sha>
  ```

- **Third-party code:** [`tools/third_party.py`](tools/third_party.py) lists what's inside the binaries. It writes `THIRD-PARTY-NOTICES.md`, which CI checks is current, and each release's SBOM.

- **Per-tick logs:** start the game with the environment variable `HUD_CSV=1`, or set `hud_csv 1` in the console. The plugin then writes `hud-ticks.csv` (the spectated player) and `hud-players.csv` (every player) next to `cs2.exe`. `tools/analyze_hud_csv.py` summarises them for tests T1 and T4.
- **Replaying a run offline:** `out/tests-Release/hud_tests.exe --replay [--spikes] hud-ticks.csv` feeds a logged run's inputs through the speed tracker with the networked velocity hidden, and scores it against that velocity. This tunes the position fallback without starting CS2.
- **[`tools/testbench.ps1`](tools/testbench.ps1)** installs a local build into a *separate copy* of CS2, plays a demo with `-insecure`, collects the logs and removes everything afterwards. It refuses to touch Steam's own install.
- **[`tools/launcher_safety.ps1`](tools/launcher_safety.ps1)** runs the launcher's safety tests S1–S3 against that copy.
- **Validation (M4):** [`docs/validation.md`](docs/validation.md) checks the HUD's per-tick log against an independent parser (`tools/reference`, demoinfocs-golang) on the demos listed in [`validation/corpus.json`](validation/corpus.json).

## Releasing

Only [`release.yml`](.github/workflows/release.yml) builds release files, never a local machine:

```bash
git tag v1.0.0
git push origin v1.0.0
```

Or, for a draft from the current `main` whose tag is made on publishing: `gh workflow run release.yml -f version=1.0.0-rc.1`.

The workflow builds twice in two folders and requires identical binaries. It then runs the tests and packages the zip, symbols, SBOM and `SHA256SUMS.txt`, attests them (public repository only), and saves a **draft** release. Review the draft, then publish it on GitHub. [docs/code-signing.md](docs/code-signing.md) explains how a download can be checked.

## Licence

cs-demo-ui is MIT licensed ([LICENSE](LICENSE)). `plugin/` is CS Demo Manager's plugin, under its own MIT licence ([plugin/LICENSE](plugin/LICENSE), © AkiVer). [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) covers everything in the release binaries, including Valve's SDK headers, which are not open source.

## Never

The real tool never asks you to disable antivirus, add exclusions, run as admin, open password-protected archives, or log in to Steam.
