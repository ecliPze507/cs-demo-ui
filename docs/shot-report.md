# Shot report

Reads many demos and counts how often players shoot over the accuracy line, how early, and whether it costs them the
duel. Same rules as the HUD panel: a shot the report calls "moving" shows red on the panel.

- [`tools/shotreport`](../tools/shotreport) (Go; demoinfocs-golang `v6.0.0-rc.1` pinned in `go.sum`, as
  `tools/reference`): reads one demo, writes its tables.
- [`tools/shot_report.py`](../tools/shot_report.py) (Python, standard library only): runs it over every demo a manifest
  lists, then writes the combined tables, the summaries and `report.html`, a page of charts built from
  [`tools/shot_report_template.html`](../tools/shot_report_template.html).

## Running it

Manifest (relative paths resolve against its folder):

```json
{
  "title": "Can you run & gun in CS2?",
  "out": "video1",
  "groups": [
    {"label": "FACEIT 2700", "demos": ["../demos/faceit/*.dem"]},
    {"label": "Premier 15k", "demos": ["../demos/premier15k/*.dem"]},
    {"label": "Pro", "demos": ["../demos/hltv/*.dem"]}
  ],
  "players": [
    {"label": "Me", "steamids": ["76561197997372351"]},
    {"label": "donk", "steamids": ["<his steamid64>"]}
  ]
}
```

```bash
python -I tools/shot_report.py ../reports/video1.json
```

Builds the Go tool when needed (`out/shotreport/shotreport.exe`). Reads each demo once (about 7 s each, three at a time;
`--jobs N` to change, `--rebuild` to read everything again) and keeps per-demo tables in `out/tables/`, so adding a demo
reads only that one. Open `report.html` in a browser.

- **Groups**: what the charts compare (skill levels). Every player in a group's demos counts for it.
- **Players**: rows for named people across all demos they're in, highlighted in the player table. Steam IDs are in
  each demo's `players.csv`; a player in every demo of a set is usually its owner.

The Go tool alone: `shotreport -out DIR [-jobs N] a.dem b.dem`.

## Watching the duels in game

[`tools/watch_list.py`](../tools/watch_list.py) turns a player's duels into a playlist the HUD plugin plays:

```bash
python -I tools/watch_list.py ../reports/video1.json --player Me --first over --result lost
```

- **Filters** (that player's duels): `--first over|accurate|at_limit|borderline|in_air|any` (their first shot),
  `--result won|lost|any`, `--opened yes|no|any` (whether they fired first), `--weapons rifle|...`, `--demo NAME`.
- **Playback**: `--before`/`--after` seconds around each duel (3 and 2), `--slowmo` speed around the first shot (0.25;
  1 for none), `--pause` after it, `--pov opponent` to watch from the other side.

Writes `<out>/watch/<name>/`:

- each demo with a chosen duel, as a hard link to the original (no extra disk space; a copy where a link can't be made)
- `<demo>.dem.json`, the playback file, next to it
- `list.csv`: the duels in playing order, with opponent, weapon, how early and the result (an edit list)
- `README.txt`

Drag a demo from that folder onto `hud-launcher.exe`. The plugin reads `<demo>.dem.json` when the demo loads (CS Demo
Manager's sequence format, [`sequences.cpp`](../plugin/cs2-server-plugin/sequences.cpp)): `demo_gototick` to each duel,
`spec_mode 1` and `spec_player <slot>`, `demo_timescale` around the shot, `demo_pause` at the end. Original demos never
get a `.json`, so normal playback is unaffected.

The slot is the player's controller entity index at the shot (`slot` in the tables), which CS2's `spec_player` takes.
The ticks are the server's, a few behind the demo's own count; the lead-in covers that. Neither is tried in game yet.

## What it counts

- **The line**: 34% of the weapon's max speed (scoped speed when scoped), up to which movement adds no inaccuracy.
  - `accurate`: on the ground, more than 0.05 u/s under the line.
  - `at_limit`: within 0.05 u/s of it either way, as in the HUD. The demo's speed can be that far from the game's, and
    one float step over already costs accuracy, so the side can't be told (docs/validation.md, findings 32 and 33).
    Crouch-walking at full speed lands here. No timing, and an at-limit tick doesn't count as under the line for other
    shots' timing.
  - `moving`: on the ground, more than 0.05 u/s over.
  - `in_air`: airborne.
- **Speed**: the server's horizontal `m_vecVelocity` at the end of the shot's tick. A shot is the weapon's
  `m_fLastShotTime` changing (the reference parser's shot source, which the HUD was validated against).
- **Borderline**: the shooter was on the other side of the line on the tick before. CS2 fires between ticks (sub-tick),
  so the shot's own side can't be told. The charts keep these apart.
- **Snipers** drop the scope on the tick they fire (11 of 12 scoped shots in the first test demo), so a sniper shot is
  judged by the previous tick's scope state, as the HUD does since finding 17 (docs/validation.md).
- **Timing**: accurate shot: `ms_stopped_before`, how long the player had been under the line. Moving shot:
  `ms_too_early`, how long until under it; `kept_moving` when not within 0.5 s; empty when they died first. Each tick is
  judged against the shot's own weapon.
- **Speed bands** for shots over the line: `to_walk` (up to 52% of max speed, shift-walking speed), `fast` (to 95%),
  `full` (95% and over, where movement inaccuracy peaks), `in_air`. Others: `under_line`, `at_limit`.
- **Bursts**: shots fired before the gun recovered from the one before (the HUD's rule: CS2's recovery time, standing or crouched, longer late in a spray; 0.37 s for an AK-47 tap). Charts count each burst's first shot: later shots miss from
  recoil whatever the speed.
- **Hits**: the gun's `player_hurt` events, given to the attacker's shot on the same tick (every hurt in the test corpus
  lined up on the same tick).
- **Targets**: the enemy a shot hurt, else the living enemy nearest the crosshair: within 5°, or the angle 40 units take
  up at close range.
- **Duels**: shots between the same two enemies at most 2 s apart, ended by a kill between them, a death of either, the
  round's end or a 2 s pause. Kept only if one hurt or killed the other (drops smoke spam and shots at walls with
  someone behind). Player `a` fired first.
- **On target** (`on_target_ms`): how long the enemy had been within 2° of the crosshair (or the angle 16 units take
  up), unbroken, before the player's first shot of the duel, up to 3 s. 0 is a flick.
- **Response** (`b_response_ms`): how long after `a`'s first shot `b` fired back.

## Tables

Per demo, in `tables/<group>/`:

| file | rows |
|---|---|
| `<demo>.shots.csv` | every gun shot |
| `<demo>.duels.csv` | every duel |
| `<demo>.players.csv` | every player: kills, deaths, shots, shots that hit |
| `<demo>.meta.json` | map, rounds, tick rate and the checks below |

`shots.csv`: `round`, `tick`, `round_time_s` (since the freeze time ended), `after_round_end`, the shooter
(`steamid`, `name`, `slot`, `team`), `weapon`, `category`, `scoped`, `max_speed`, `threshold`, `speed`, `speed_ratio`
(speed / max speed), `band`, `on_ground`, `ducking`, `walking`, `verdict`, `borderline`, `ms_stopped_before`,
`ms_too_early`, `kept_moving`, `burst`, `burst_shot` (1 for a burst's first), `ms_since_previous_shot`,
`accuracy_penalty` (the weapon's `m_fAccuracyPenalty`), `target_steamid`, `target_name`, `target_spotted`,
`target_angle_deg`, `target_distance_units`, `target_distance_m` (an inch per unit), `hit`, `hit_steamid`, `damage`,
`hitgroup`, `kill`, `headshot`, `duel`.

`duels.csv`: `round`, `duel`, `start_tick`, `end_tick`, `duration_ms`, `same_tick` (both fired first on one tick),
then for `a_` and `b_`: `steamid`, `name`, `slot`, `first_shot_tick`, `first_weapon`, `first_category`, `first_verdict`,
`first_borderline`, `first_band`, `first_speed_ratio`, `first_ms_too_early`, `first_kept_moving`, `first_hit`,
`on_target_ms`, `response_ms` (`b_` only), `shots`, `hits`, `damage`; then `winner` (`a`, `b` or empty), `ended`
(`kill`, `other_death`, `round_end`, `timeout`), `kill_weapon`, `kill_headshot`, `distance_m`.

Combined, in the manifest's `out`: `first_shots.csv` (first shots of bursts inside duels) and `duels.csv`, with a
`group` column; `summary_rows.csv` and `summary_players.csv`, the numbers behind every chart for each weapon filter.

`meta.json` checks: `hurt_minus_shot_ticks` (should be all 0), `hurts_without_shot`, `shots_without_sample`,
`sniper_scope_flips`, `walk_speed_peak_percent` (most common speed while shift-walking, as a share of max speed),
`hits_on_spotted_enemy`.

## How it was checked

On the 15 demos of the M4 corpus (5 matchmaking, 5 FACEIT, 5 HLTV):

- **Against the HUD**: the HUD's shot log from the M4 shot test (`m4/shots2`, 279 shots) gave the same verdict for 266
  of 271 matched shots, borderline included, under the rules of the time (a 0.2%-of-max slack, no `at_limit`). The
  other 5 the HUD logged a tick late (the test copy ran at about 37 fps); the report takes the shot's tick from the
  demo. Not rerun with the current rules (0.05 u/s, `at_limit`).
- **Hits**: all 323 hurt events of the first FACEIT demo fell on a shot's tick; one had no shot.
- **Kills**: 100 of that demo's 113 kills end a duel; the rest are grenades, the knife and the world.
- **Shift-walking** peaks at exactly 52% of max speed in every demo, as in CS:GO.
- **Tests**: `go test` in `tools/shotreport` (Go analysis), [`tools/test_shot_report.py`](../tools/test_shot_report.py)
  (counting), [`tools/test_watch_list.py`](../tools/test_watch_list.py) (watch lists).
- **Same rules as the HUD**: written twice, C++ for the HUD and Go for the report.
  [`tools/test_rules_in_sync.py`](../tools/test_rules_in_sync.py) fails in CI when the line, the slack, the burst gap,
  the 0.5 s wait or any row of the two weapon tables differ.

## Known gaps

- **No line of sight**: demos carry no map geometry. Hence duels need damage, and on-target time counts holding an
  angle on someone walking up behind cover.
- **The radar's spotted flag is unreliable**: a third of the hits in the first test demo landed on enemies it never
  marked as spotted by the shooter. In the tables (`target_spotted`), not used.
- **Sub-tick**: speeds are per 15.6 ms tick; the borderline bucket holds shots that can't be called for that reason,
  the at-limit bucket those too close to the line to call.
- **Old demos** (protocol before 14089, before 28 July 2025) have no networked velocity; demoinfocs derives it from
  positions. Untested here.
