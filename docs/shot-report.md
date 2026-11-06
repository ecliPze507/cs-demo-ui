# Shot report

Reads many demos and counts how often players shoot over the accuracy line, how early, and whether it costs them the
duel. Each shot is judged by the game's own record of it (the server's FireBullets, which every CS2 demo carries), by the
same rules as the HUD panel: a shot the report calls "moving" shows red on the panel.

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

- **Filters** (that player's duels): `--first accurate|recovering|at_limit|borderline|over|any` (their first shot;
  over includes in the air), `--result won|lost|any`, `--opened yes|no|any` (whether they fired first),
  `--weapons rifle|...`, `--demo NAME`.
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

- **Shots** are the game's own records: one `CMsgTEFireBullets` per trigger pull (shotguns: one per pull), on the
  demo tick its packet brings, the shooter from the record's pawn handle, the weapon from its item definition. That
  takes in shots fired on the tick the shooter died (the gun is dropped in the same update, so `weapon_fire` has no
  shooter) and every bullet of a Glock burst, and leaves out clicks on an empty magazine (no record). Warmup and
  rounds before the first are left out, as before. A demo without any record (none in the corpus) falls back on
  `weapon_fire` / `m_fLastShotTime`, less clicks on an empty magazine (empty before and after), and says so
  (`shot_source` in `meta.json`).
- **The verdict** (Rule V, [`firebullets.go`](../tools/shotreport/firebullets.go), the HUD's too):
  - `in_air`: not on the ground on the shot's tick.
  - On the ground, the game's **movement term** decides: matchmaking demos carry it (the record's Extra,
    `inaccuracy_move`); elsewhere it's the record's inaccuracy less the weapon's `m_fAccuracyPenalty` of the tick before
    (the game's inaccuracy is that penalty plus the movement and air terms). When that's negative, the shot tick's own
    recovery ran first: one tick of recovery comes off the penalty (the shot tick's stance, the weapon's recoil index
    of the tick before). `moving` above 1e-6, else `accurate`. No `at_limit` for a shot with a record.
  - A landing tick without Extra (the landing penalty went in before the shot and can't be told from a term) keeps
    the speed rule below.
  - The **speed rule** (no record): the line is 34% of the weapon's max speed (scoped speed when scoped); `accurate`
    more than 0.05 u/s under it, `at_limit` within 0.05 u/s either way (the demo's speed can be that far from the
    game's, docs/validation.md findings 32 and 33; no timing, and an at-limit tick doesn't count as under the line
    for other shots' timing), `moving` more than 0.05 u/s over.
- **Recovering** (Rule F): a burst's first shot the game calls accurate whose penalty is still more than a tenth (plus
  1e-7) of a shot's above the gun's **standing** floor for its mode (`inaccuracy.stand`, whatever the stance: a crouch
  lowers the floor, and the penalty takes a recovery time to follow, so crouching never makes a shot unrecovered),
  with a fresh event in the 256 ticks before it and after the shot before of the same gun in the same life (no death,
  new pawn or break of over 32 ticks between, as the HUD's clock restarts there): `landing` (on the ground,
  not the tick before), `drew` (the gun drawn) or `scoped` (its mode changed: scope in or out; the shot's own tick
  counts in the mode it fired in, so a sniper unscoping as it fires is none). A tick whose tick before the demo lacks
  (a respawn, a dropped frame) has no event. There's no clock on an event: the penalty test decides. "A shot's" is
  what the shot before of the same gun left: the penalty it was fired with plus a shot's (`m_flInaccuracyFire`), less
  the standing floor, all of the mode it fired in. (Not the networked penalty after it: an AWP or SSG 08 unscopes as
  it fires, and its penalty ends exactly on the unscoped floor, which swallows its own.) After another gun's shot, one
  in another life, or none, it's the gun's `m_flInaccuracyFire`. The latest event is the cause (on one tick:
  drew, scoped, landing). It counts against accuracy like `moving`.
- **Punched** (Rule P): the hit punch (aim punch from being hit, `m_pAimPunchServices.m_unpredictableBase*`) moved
  the bullet further than the gun's spread cone, atan(inaccuracy + spread). The punch decays every half tick by
  exp(-8/s), then 18 deg/s along its length, reading 0 under 1/32 deg; the bullet moves by twice it (pitch and yaw).
  When the shooter was hit in the shot's own tick, the smaller of the two punches is taken. It doesn't change the
  verdict.
- **Speed**: the server's horizontal `m_vecVelocity` at the end of the shot's tick (the speed rule, the timing, the
  bands). A shooter who died on the shot's tick: the tick before's state (the dead pawn's flags are cleared).
- **Borderline** (speed rule only): the shooter was on the other side of the line on the tick before. CS2 fires
  between ticks (sub-tick), so the shot's own side can't be told by speed; the game's record settles it, so the charts
  count a shot it judged by its verdict.
- **Mode**: the limit is the tick before's (snipers drop the scope on the tick they fire, finding 17); the inaccuracy
  rows are the record's mode's (0 for the Dual Berettas, whose record mode is the hand).
- **Timing**: accurate shot: `ms_stopped_before`, how long the player had been under the line. Moving shot:
  `ms_too_early`, how long until under it; `kept_moving` when not within 0.5 s; empty when they died first. Each tick is
  judged against the shot's own weapon.
- **Speed bands** for shots over the line: `to_walk` (up to 52% of max speed, shift-walking speed), `fast` (to 95%),
  `full` (95% and over, where movement inaccuracy peaks), `in_air`. Others: `under_line`, `at_limit`.
- **Bursts**: shots fired before the gun recovered from the one before (the HUD's rule: CS2's recovery time, standing
  or crouched, longer late in a spray; 0.37 s for an AK-47 tap). Charts count each burst's first shot: later shots
  miss from recoil whatever the speed. First-shot accuracy: `accurate` / (first shots - `at_limit` - unknown).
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
`accuracy_penalty` (the weapon's `m_fAccuracyPenalty` after the shot), `target_steamid`, `target_name`,
`target_spotted`, `target_angle_deg`, `target_distance_units`, `target_distance_m` (an inch per unit), `hit`,
`hit_steamid`, `damage`, `hitgroup`, `kill`, `headshot`, `duel`, then the game's record and the rules that read it:
`verdict_source` (`fb`: the record; `speed`: the speed rule), `game_inaccuracy` and `game_spread` (the record's, exact
float), `game_extra` (1 with matchmaking's Extra), `game_move_term` (Extra's, or worked out; can be a few 1e-9
negative), `penalty_before` (`m_fAccuracyPenalty` of the tick before), `penalty_used` (what the shot was fired with),
`recovered` (accurate burst first shots: 1 when the penalty was down to a tenth of a shot's, 0 not), `cause` and
`ms_since_cause` (recovering shots), `hit_punch_deg`, `cone_deg`, `punched` (empty without punch fields: demos before
July 2025), `died` (the shooter died on the shot's tick), and for punched shots, in ms after the hit: `punch_shot_ms`
(the shot), `punch_too_early_ms` (how much sooner it was fired than the punch came within the cone: the panel's
"clean in 60 ms") and `punch_gone_ms` (when the punch read 0; the panel's strip spans the hit to then).

`duels.csv`: `round`, `duel`, `start_tick`, `end_tick`, `duration_ms`, `same_tick` (both fired first on one tick),
then for `a_` and `b_`: `steamid`, `name`, `slot`, `first_shot_tick`, `first_weapon`, `first_category`, `first_verdict`,
`first_borderline`, `first_band`, `first_speed_ratio`, `first_ms_too_early`, `first_kept_moving`, `first_hit`,
`on_target_ms`, `response_ms` (`b_` only), `shots`, `hits`, `damage`, `first_verdict_source`, `first_punched`; then
`winner` (`a`, `b` or empty), `ended`
(`kill`, `other_death`, `round_end`, `timeout`), `kill_weapon`, `kill_headshot`, `distance_m`.

Combined, in the manifest's `out`: `first_shots.csv` (first shots of bursts inside duels) and `duels.csv`, with a
`group` column; `summary_rows.csv` and `summary_players.csv`, the numbers behind every chart for each weapon filter.

`meta.json` checks: `hurt_minus_shot_ticks` (should be all 0), `hurts_without_shot`, `shots_without_sample`,
`sniper_scope_flips`, `walk_speed_peak_percent` (most common speed while shift-walking, as a share of max speed),
`hits_on_spotted_enemy`; `shot_source`; and `shot_checks`: the records (`fire_bullets`, outside the match, without a
shooter or gun, fired on the tick the shooter died, `fire_bullets_mode_changed`: scoped in on the shot's own tick)
against the `weapon_fire` source (`weapon_fire_dry`: empty-magazine clicks, left out; `both_sources`,
`weapon_fire_only`, `fire_bullets_only`: death-tick shots and Glock burst bullets), the verdicts by source, the
recovering causes and the punched shots.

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
  the 0.5 s wait, the record rules' constants or any row of the two weapon tables differ.

Against the game's records, 17 corpus demos (5 Nov 2026; scripts in the report implementer's scratch folder):

- **Shot list**: 48,850 records; 94 in warmup; 48,756 shots, of which 48,637 are the old source's on the same tick,
  105 fired on the tick the shooter died and 14 Glock burst bullets; the old source's other 34 are empty-magazine
  clicks. `hurts_without_shot` went from 27 to 0.
- **Verdicts**: matchmaking ground shots judged without Extra (a test build) agree with Extra on 14,725 of 14,726 (the
  other changed stance on the shot's tick and recovered with the tick before's); against an independent derivation of
  the term (the verdicts check's own code), 48,736 of 48,737 shots agree (the other's penalty fell more than one tick
  of recovery in the tick, so its term can't be worked out); the 19 landing ticks are judged by Extra or speed.
- **Recovering**: 272 first shots on the 15 video demos (landing 166, scoped 105, drew 1); first-shot accuracy 60.9%
  (speed rule 64.5%, the game's term alone 63.7%).
- **Punched**: the hit-punch offset matches the punch model of the matchmaking check on 2,155 of 2,161 shots; the
  other 6 were hit inside the shot's own tick before it, which only Extra's aim punch shows.

## Known gaps

- **No line of sight**: demos carry no map geometry. Hence duels need damage, and on-target time counts holding an
  angle on someone walking up behind cover.
- **The radar's spotted flag is unreliable**: a third of the hits in the first test demo landed on enemies it never
  marked as spotted by the shooter. In the tables (`target_spotted`), not used.
- **Sub-tick**: speeds are per 15.6 ms tick. The game's record settles the side for every shot it judges; only shots
  without one (19 landing ticks in the corpus) still have a borderline or at-limit bucket.
- **Punch inside the shot's tick**: when the shooter was hit in the same tick, the mark takes the smaller of the two
  punches, so a hit before the shot is missed (6 of 31 matchmaking accurate first shots over the cone).
- **A crouched shot just above the standing floor**: the recovering test measures from the standing floor, so a
  crouched shot after a landing whose penalty is less than the line above that floor counts as accurate (4 of the 15
  video demos' first shots), though it's above the crouched floor.
- **Old demos** (protocol before 14089, before 28 July 2025) have no networked velocity; demoinfocs derives it from
  positions. Untested here.
