# In-game runs on the CS2 test copy

Dev-only scripts for running a build in a separate copy of CS2 (default: `cs2-test` next to this checkout). They
launch the game, so run them only with the user's OK for that run. They never touch Steam's own install.

| Script | For |
| --- | --- |
| `run.ps1` | A batch of `tools/validate.ps1` checks from a JSON list (HUD log vs the offline reference). |
| `session.ps1` | A session driven by scripted input, for screenshots and UX checks: `start`, `steps`, `finish`, `restore`. |
| `drive.py` | Mouse input and window captures from a steps file (called by `session.ps1 -Mode steps`). |
| `steamcfg.ps1` | Back up, restore or check the Steam account's CS2 cfg folders. |
| `capture.ps1` | A PNG of the test copy's window only. |

They share `tools/common.psm1` with `testbench.ps1`, `validate.ps1`, `obs_capture.ps1` and `launcher_safety.ps1`: the
test copy's paths, the HUD's log files and log lines, Steam's cfg backup, closing CS2.

Both entry points back up the Steam cfg folder first and restore it at the end. The test copy writes the account's
`cs2_machine_convars.vcfg`, which the main install shares. They start Steam `-silent` if it isn't running and shut it
down again afterwards, and check `gameinfo.gi` against `<workspace>\baseline`. Each script's header lists its options.

```powershell
# Plan only, nothing starts:
powershell -NoProfile -ExecutionPolicy Bypass -File tools\ingame\run.ps1 -Runs runs.json -OutDir ..\m4\check -DryRun

# Screenshots at 1600x900 with the panel at its 1080p size:
$s = 'tools\ingame\session.ps1'
powershell -NoProfile -ExecutionPolicy Bypass -File $s -Mode start -RunDir ..\m4\shots -Demo hltv_furia_navi\furia-vs-natus-vincere-m1-ancient.dem -Sequence seq.json -Exec 'demo_gototick 127309' -Settings scale.json
powershell -NoProfile -ExecutionPolicy Bypass -File $s -Mode steps -RunDir ..\m4\shots -Steps moment1.steps
powershell -NoProfile -ExecutionPolicy Bypass -File $s -Mode finish -RunDir ..\m4\shots
powershell -NoProfile -ExecutionPolicy Bypass -File $s -Mode restore -RunDir ..\m4\shots
```

`seq.json` is the demo's actions file, e.g. `[{"actions": [{"tick": 129771, "cmd": "demo_pause"}]}]`.
`scale.json` is a settings patch, e.g. `{"csdm_overlay_scale": 1.2}`.

Things that cost runs before:
- Steps files: `waitlog graph starts at tick` first, `fromnow` before a `waitlog`, and match "Executing", not
  "Executed". The demo keeps playing between two `steps` calls, so put a whole sequence in one file.
- CS2's toolbar in window coordinates: at 1280x720 play/pause is (30,702), the speed stops are x 72..156 in steps of 14
  at y 698, and -15 s is (450,702). At 1600x900 play is (37,878).
- Actions in `<demo>.dem.json` fire again after a backward seek. Script `demo_pause` only where the run never seeks
  back, and wait for its log line "HUD: paused at tick N".
- Seeks into an end-of-map freeze or timeout give "no data": pick round starts whose freeze ends within 2000 ticks.
- CS2's dev console is off for this account. Set things through settings patches, not console commands.
- `-Mode start` returns only when the game closes, so run it in the background, and start `-Mode steps` once the game
  is up: until `session.json` is written and the game runs, steps stop with "no session" or "not running".
- `drive.py` sends input only while the test copy's window is in front, so it also works while the user is away
  (Remote Control can't show the computer-use approval).
