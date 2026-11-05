# Shot report

The shot report reads many demos at once and answers, with numbers instead of hand counting: how often do players
shoot while over the accuracy line, how early, and does it cost them the duel? It uses the same rules as the HUD panel,
so a shot the report calls "moving" is one the panel shows red.

Two pieces:

- [`tools/shotreport`](../tools/shotreport) (Go, demoinfocs-golang `v6.0.0-rc.1` pinned in `go.sum`, the same as
  `tools/reference`) reads one demo and writes its tables.
- [`tools/shot_report.py`](../tools/shot_report.py) (Python, standard library only) runs it over every demo a manifest
  lists, then writes the combined tables, the summaries and `report.html`, a page of charts built from
  [`tools/shot_report_template.html`](../tools/shot_report_template.html).

## Running it

Write a manifest (relative paths resolve against the manifest's folder):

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

It builds the Go tool when needed (`out/shotreport/shotreport.exe`), reads each demo once (about 7 s each, three at a
time; `--jobs N` to change, `--rebuild` to read everything again) and keeps the per-demo tables in `out/tables/`, so
adding a demo only reads that one. Open `report.html` in a browser.

**Groups** are what the charts compare (skill levels): every player in a group's demos counts for it. **Players** add
rows for named people across all demos they're in, and are highlighted in the player table. A Steam ID is in each
demo's `players.csv`; a player in every demo of a set is usually its owner.

The Go tool also runs on its own: `shotreport -out DIR [-jobs N] a.dem b.dem`.

## Watching the duels in game

[`tools/watch_list.py`](../tools/watch_list.py) turns a player's duels into a playlist the HUD plugin plays, so a
watch-through for the video doesn't mean scrubbing through whole demos:

```bash
python -I tools/watch_list.py ../reports/video1.json --player Me --first over --result lost
```

Filters on that player's duels: `--first over|accurate|at_limit|borderline|in_air|any` (their first shot), `--result
won|lost|any`, `--opened yes|no|any` (whether they fired first), `--weapons rifle|...`, `--demo NAME`. Playback:
`--before`/`--after` seconds around each duel (3 and 2), `--slowmo` speed around the first shot (0.25; 1 for none),
`--pause` after it, `--pov opponent` to watch from the other side.

It writes `<out>/watch/<name>/`: each demo with a chosen duel as a hard link to the original (no extra disk space;
a copy where a link can't be made), the `<demo>.dem.json` playback file next to it, `list.csv` (the duels in playing
order, with opponent, weapon, how early and the result: an edit list) and `README.txt`. Drag a demo from that folder
onto `hud-launcher.exe`. The plugin reads `<demo>.dem.json` when the demo loads (CS Demo Manager's sequence format,
[`sequences.cpp`](../plugin/cs2-server-plugin/sequences.cpp)): `demo_gototick` to each duel, `spec_mode 1` and
`spec_player <slot>`, `demo_timescale` around the shot, `demo_pause` at the end. The original demos never get a
`.json` next to them, so watching them normally isn't affected.

The slot is the player's controller entity index at the shot (`slot` in the tables), which is what `spec_player`
takes in CS2; the ticks are the server's, a few ticks behind the demo's own count, which the lead-in covers. Neither
has been tried in game yet.

## What it counts

- **The line** is 34% of the weapon's max speed (its scoped speed when scoped), the speed up to which movement adds no
  inaccuracy. As in the HUD, a speed within 0.05 u/s of it either way is `at_limit`: the demo's speed can be that far
  from the game's, and one float step over the line already costs accuracy, so the demo can't show which side the shot
  was on (docs/validation.md, findings 32 and 33). Crouch-walking at full speed is right there. On the ground more
  than 0.05 u/s under the line: `accurate`; more than 0.05 u/s over it: `moving`; airborne: `in_air`. An `at_limit`
  shot has no timing, and a tick at the limit doesn't count as under the line for the timing of other shots.
- **Speed** is the server's (`m_vecVelocity`, horizontal) at the end of the shot's tick. A shot is the weapon's
  `m_fLastShotTime` changing, the reference parser's shot source that the HUD was validated against.
- **Borderline**: the shooter was on the other side of the line on the tick before. CS2 fires between ticks
  (sub-tick), so the side of the line the shot itself was on can't be told. The charts keep these apart.
- **Snipers** drop out of the scope on the tick they fire (11 of 12 scoped shots in the first test demo), so a sniper
  shot is judged by the scope state of the tick before, as the HUD does since finding 17 (docs/validation.md).
- **Timing**: an accurate shot's `ms_stopped_before` is how long the player had been under the line; a moving shot's
  `ms_too_early` is how long until they got under it, `kept_moving` when not within 0.5 s, empty when they died first.
  Both judge each tick against the shot's own weapon.
- **Speed bands** for shots over the line: `to_walk` (up to 52% of max speed, shift-walking speed), `fast` (to 95%),
  `full` (95% and over, where movement inaccuracy peaks), `in_air`. `under_line` and `at_limit` for the others.
- **Bursts**: shots less than 250 ms apart (the HUD's rule). Charts count the first shot of each burst: later shots
  miss from recoil whatever the speed.
- **Hits**: the gun's `player_hurt` events, given to the attacker's shot on the same tick (every hurt in the test
  corpus lined up on the same tick).
- **Targets**: the enemy a shot hurt, else the living enemy nearest the crosshair: within 5°, or the angle 40 units
  take up at close range.
- **Duels**: shots between the same two enemies no more than 2 s apart, ended by a kill between them, a death of one of
  them, the round's end or a 2 s pause. Only duels where one hurt or killed the other are kept, which drops spam at a
  smoke and shots at walls with someone behind. Player `a` fired first.
- **On target** (`on_target_ms`): how long the enemy had been within 2° of the crosshair (or the angle 16 units take
  up) without a break before the player's first shot of the duel, up to 3 s. 0 is a flick.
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

`meta.json` keeps the checks: `hurt_minus_shot_ticks` (should be all 0), `hurts_without_shot`,
`shots_without_sample`, `sniper_scope_flips`, `walk_speed_peak_percent` (the most common speed while shift-walking,
as a share of max speed), `hits_on_spotted_enemy`.

## How it was checked

On the 15 demos of the M4 corpus (5 matchmaking, 5 FACEIT, 5 HLTV):

- **Against the HUD**: the HUD's own shot log from the M4 shot test (`m4/shots2`, 279 shots) gave the same verdict
  for 266 of 271 matched shots, borderline ones included, under the rules of the time (a 0.2%-of-max slack, no
  `at_limit`). The other 5 are shots the HUD logged a tick late, as the test copy ran at about 37 fps; the report takes
  the shot's tick from the demo. The report now uses the HUD's current rules (0.05 u/s, `at_limit`); this comparison
  hasn't been run again with them.
- **Hits**: all 323 hurt events of the first FACEIT demo fell on a shot's tick; one had no shot.
- **Kills**: 100 of that demo's 113 kills end a duel; the rest are grenades, the knife and the world.
- **Shift-walking** peaks at exactly 52% of max speed in every demo, as in CS:GO.
- The Go analysis has unit tests (`go test` in `tools/shotreport`), the counting has
  [`tools/test_shot_report.py`](../tools/test_shot_report.py), the watch lists
  [`tools/test_watch_list.py`](../tools/test_watch_list.py).
- **Same rules as the HUD**: the rules are written twice, in C++ for the HUD and in Go for the report.
  [`tools/test_rules_in_sync.py`](../tools/test_rules_in_sync.py) fails in CI when the line, the slack, the burst gap,
  the 0.5 s wait or any row of the two weapon tables differ.

## Known gaps

- **No line of sight.** Demos carry no map geometry. That's why duels need damage, and why on-target time counts
  holding an angle on someone walking up behind cover.
- **The radar's spotted flag is unreliable**: a third of the hits in the first test demo landed on enemies it never
  marked as spotted by the shooter. It's in the tables (`target_spotted`) but not used.
- **Sub-tick**: speeds are per 15.6 ms tick; the borderline bucket holds the shots that can't be called for that
  reason, the at-limit bucket those too close to the line to call.
- **Old demos** (protocol before 14089, before 28 July 2025) have no networked velocity; demoinfocs derives it from
  positions. Untested here.
