# Measurement spec

What each panel value means, its source, what checks it, and its tolerance. How the checks run, and results: [validation.md](validation.md).

**Status** (first version from `64e49fb`, 4 Nov 2026; kept current): 17 values. 14 checked against an independent source, 1 for consistency only, 2 unchecked. Limit, state word, shot verdict, shot timing and first shots share one assumption with the HUD, the 0.34, which the game's own per-shot log confirms (G2). Closed: G1, G3, G4, G5, G10, G12, G13, G14, G15 (accepting what's left at fast playback); G2 mostly.

## Rules

1. **Truth is what the game computed for that tick.** Stand-in: the demo, read by a second parser ([demoinfocs](../tools/reference/main.go)). Where the demo can't say (spread, sub-tick timing), truth needs the game's own values (G2).
2. **An independent check shares nothing with the HUD**: no code, tables or constants. Judging the reference with a number from the HUD's log proves only that the HUD agrees with itself.
   The independent check is the reference parser ([tools/reference](../tools/reference/main.go)) and [compare_reference.py](../tools/compare_reference.py). The history writer ([tools/history](../tools/history)) and the shot report ([tools/shotreport](../tools/shotreport)) are ports of the HUD's rules. Two things cross the line on purpose: the check reads the weapon table generated from the game's files (the game's numbers, not the HUD's), and [test_rules_in_sync.py](../tools/test_rules_in_sync.py) fails when a constant it writes in its own code differs from the HUD's (finding 42).
3. **Everything shown belongs to one tick**, logged next to every value.
4. **Unknown is shown as unknown,** never as a default that looks like data.
5. **One rule, one implementation.** Two copies drift apart.
6. **Every mismatch gets a cause.** A pass rate below 100% is a list of cases to explain, not a margin.

## Which tick

"The tick shown" below is the spectated player's own tick when the panel follows their clock, else the tick on screen. With TrueView (`cl_demo_predict`, on by the launcher when it makes a history file) CS2 draws the spectated player from their user commands, 1 to 7 ticks past the server's snapshot the rest of the picture shows. Once the history file lines up, the panel, its graph, keys and shot row are on that player's tick, with the file's values on it ([validation.md](validation.md), finding 55). Before that, without a history file, or with TrueView off, they're on the tick on screen. The log's `panel_*` columns hold what the panel shows while it follows; the other columns, the word and texts included, stay on the tick on screen, as the live checks read them. `tools/check_player_clock.py` checks the panel's columns against the reference and the drawn position.

## What the panel shows

| # | Shown | Checked against | Status |
| --- | --- | --- | --- |
| 1 | Weapon name | Reference active weapon | Independent |
| 2 | "scoped" | Reference scope flag (T4) | Independent |
| 3 | Limit ("limit 77", the bar's mark) | 0.34 of the max speed measured from demos | Independent max speed; 0.34 shared (G2) |
| 4 | Speed (the large number) | Reference `m_vecVelocity` | Independent code, same demo field |
| 5 | State word, its colour, the bar colour | Reference speed against its own limit, reference ground flag | Independent; 0.34 shared (G2) |
| 6 | Distance ("12 under limit", "at the limit") | Follows from the speed, limit and ground state shown ("panel text") | Consistency only: inputs checked by 3 to 5 |
| 7 | Bar fill | Nothing (drawing) | **Not checked** (G11) |
| 8 | Speed graph | As 4, per tick | Independent, drawing not checked |
| 9 | Key lanes (W, A, S, D, WALK, DUCK) and the keyboard row | Reference user commands | Independent |
| 10 | Shot markers | Reference `weapon_fire` events | Independent |
| 11 | Shot verdict (ACCURATE, MOVING, RECOVERING, IN AIR, AT LIMIT without a record, UNKNOWN) | The reference's own reading of the game's per-shot record and the gun's penalty; without a record, its speed against its own limit of the tick before | Independent; the game's own terms (finding 40) |
| 12 | Shot timing ("stopped 47 ms before", "tagged 47 ms before", "31 ms too early", "landed 120 ms before"), "punched 1.4° · clean in 60 ms" and its strip | Reference's own speed, limit and ground flag; "tagged" from its velocity modifier; the cause from its own events; "punched" from its own punch fields | Independent; 0.34 shared (G2) |
| 13 | Shot details (speed at the shot, "1st of 4", "1.2 s ago") | Nothing | **Not checked** |
| 14 | First shots ("3/4 round · 21/30 demo", "partial", the 12 squares) | Reference shots, verdicts, stance and round starts, over the stretches watched | Independent; 0.34 and the recovery times shared (G2, G6) |
| 15 | Slow-motion glide (speed between two ticks) | Reference speeds of the two ticks, per frame | Independent |
| 16 | Hit marks (impact burst and pink drop on the graph), TAGGED "slowed to N%" | Reference `m_flVelocityModifier` and the server's `player_hurt` events | Independent; the HUD doesn't read the events |
| 17 | A shot that did damage (its mark green) | The shot report's hits; the reference's `player_hurt` events with teams ("connected") | Independent code, same game events |
| 18 | A hit's aim punch time ("+26 ms" over its mark) | The reference's own punch fields, by the same decay model | Independent reading; the model shared (finding 41) |

## Each value

### 1. Weapon name

- **Means:** the spectated player's active weapon on the tick shown.
- **Source:** the active weapon handle, read right after the network update (`FRAME_NET_UPDATE_POSTDATAUPDATE_END`, finding 8); class name to display name in [`hud_panel_model.cpp`](../plugin/cs2-server-plugin/hud_panel_model.cpp). Knife skins show "Knife".
- **Tolerance:** 100%, ignoring 2 ticks either side of a switch.

### 2. Scoped

- **Means:** scoped in on the tick shown.
- **Source:** the pawn's `m_bIsScoped`.
- **Tolerance:** 100%.

### 3. Limit

- **Means:** the highest speed at which moving adds no inaccuracy, for this weapon in its current mode.
- **Source:** `0.34 × m_flMaxSpeed`. Max speed from [`hud_weapon_speeds.generated.h`](../plugin/cs2-server-plugin/hud_weapon_speeds.generated.h), generated from the game's `weapons.vdata` (GameTracking-CS2), by item definition index; mode from `m_weaponMode` or `m_bIsScoped` ([`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)). 0.34 is CS:GO's value; Valve never published CS2's. The game's per-shot log confirms it for CS2, against the weapon's max speed for its mode (G2, finding 32).
- **Shown:** rounded to the nearest unit.
- **Tolerance:** exact to the game's own value.
- **Checked:** "limit", 100% of ticks within 0.01 u/s. Its max speeds come from [`validation/weapon_speeds.json`](../validation/weapon_speeds.json): the speed players settle at running with each weapon, measured from the corpus by [`tools/measure_weapon_speeds.py`](../tools/measure_weapon_speeds.py). They match the table for all 52 weapon, mode and scope combinations with enough running. 12 weapons and the scoped SCAR-20 have too little or no running, and are checked against the game's data only ([validation.md](validation.md)).

### 4. Speed

- **Means:** horizontal speed on the tick shown, in u/s.
- **Source:** horizontal length of the networked `m_vecServerVelocity`; on demos without it, position change over at least 6 ticks ([`hud_velocity.h`](../plugin/cs2-server-plugin/hud_velocity.h)).
- **Shown:** rounded to the nearest unit. In slow motion, blended between the tick before and this one (15).
- **Tolerance:** 1 u/s or 1% (networked), 3% (position change), on at least 99% of ticks. No tick above 400 u/s.
- **Checked:** against the reference's `m_vecVelocity`: independent code, same demo field, so it proves the HUD reads the field correctly. That the field is what the game uses for spread is G2 (finding 32): the game's speed at each shot is the demo's `m_vecVelocity` of the shot's tick, within 0.0205 u/s.

### 5. State word and colours

- **Means:** ACCURATE: on the ground, under the limit. AT LIMIT ("may be inaccurate"): within 0.05 u/s of it either way. MOVING: on the ground, above it. IN AIR: not on the ground. SPEED: weapons without a limit (knife, grenades, C4, Zeus). Green, yellow, amber, red.
- **Source:** ground flag = `m_hGroundEntity` set. Speed rule: `HudSpeedAccuracyFor` in [`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h). The ±0.05 u/s band is the demo's precision (validation.md, findings 10 and 32); the game's side of the limit inside it is a float step the demo can't show (finding 33). Borderline shots get the verdict AT LIMIT, no timing, left out of the first-shot count.
- **Tolerance:** at least 99.5% agreement, ignoring 1 tick either side of a crossing, jump or landing.
- **Checked:** reference speed and ground flag against the reference's own limit (3).
- **Unknown:** when the ground flag can't be read (e.g. a field a CS2 update renamed): word UNKNOWN in grey, line "ground state unknown"; shots get the verdict UNKNOWN, no timing, left out of the first-shot count (G5, closed). Checked in game with the flag forced unknown (`validate.ps1 -ForceGroundUnknown`).
- **Open:** a player on a ladder should have no ground entity, so would read IN AIR; not yet seen in a log (G7).

### 6. Distance to the limit

- **Means:** how far the speed is from the limit, in whole units.
- **Source:** `HudFormatLimitDistance` in [`hud_panel_model.cpp`](../plugin/cs2-server-plugin/hud_panel_model.cpp), from the word:
  - Accurate: "N under limit"; "just under limit" within 1 unit.
  - At the limit: "may be inaccurate".
  - Moving: "N over limit"; "just over limit" within 1 unit.

  Whole units cut towards the limit, so "N" means at least N. Accurate never reads "over", moving never "under" (G14, fixed).
- **Checked:** "panel text": the logged word and line follow from the logged speed, limit and ground state, through a separate Python version of both rules.

### 7 and 8. Bar and graph

- **Means:** speed as a share of the weapon's max speed, limit marked; the graph shows the last 128 ticks, with shots on the curve.
- **Source:** as 3 and 4. Weapons without a limit scale to 250 u/s.
- **Checked:** the numbers (4); the drawing isn't (G11).
- **Zoom:** the mouse wheel over the graph shows fewer of the window's ticks across the same width (1.25 times a notch, down to 0.25 s), the newest at the right edge; the axis lines then mark 0.5 s down to 25 ms. It changes no value.

### 9. Keys

- **Means:** the keys of the user command the server ran on the tick shown.
- **Source:** each command kept by its `server_tick_executed` ([`hud_keys.cpp`](../plugin/cs2-server-plugin/hud_keys.cpp), finding 1).
- **Tolerance:** at least 99% per key for W, A, S, D, crouch, walk and jump; fire at least 95%. Same tick as the speed, within 1 tick.
- **Undrawn ticks:** a tick the game drew no frame on gets its keys from the decoder (which keeps each player's last 64 ticks) and a faint mark under the graph; its speed was never read, so the curve passes over it (G13, closed). Checked as "filled keys": 100% of 4,355 such ticks at 4x. If the decoder has nothing for that tick, the lanes hold the previous keys for up to 4 ticks.

### 10. Shots

- **Means:** each gun shot the spectated player fired, on its tick.
- **Source:** the active weapon's `m_iClip1` going down, read after the network update ([`hud_shots.h`](../plugin/cs2-server-plugin/hud_shots.h)).
- **Tolerance:** at least 99% found and 99% real, within 2 ticks, paired one to one.
- **Checked:** against `weapon_fire` game events, which the HUD doesn't use. Coverage: 15 segments, 274 shots (weapons not seen: G8). Since 5 Nov 2026 the reference, the history file and the shot report take shots from the game's own records (validation.md, finding 40): that adds the shots fired on the tick the shooter died and Glock burst bullets 2 and 3, and drops empty-magazine clicks. The HUD adds a record no magazine drop matched once its tick has passed.

### 11. Shot verdict

- **Means:** ACCURATE: the game added no movement inaccuracy to the shot, and, for a burst's first shot, the gun had recovered from any fresh penalty. MOVING: the game added movement inaccuracy. RECOVERING (5 Nov 2026): a burst's first shot without movement inaccuracy, fired while a landing, a re-draw or a scope change still held the gun over the line (below). IN AIR: not on the ground. It still leaves out what a burst's first shot can't have: spray recoil (bursts, 13) and crouching (a shot is never unrecovered for having crouched).
- **Source (with the game's record, every corpus shot):** the shot's `CMsgTEFireBullets` record (validation.md, finding 40), joined to the shot by pawn and tick ([`hud_fire_bullets.h`](../plugin/cs2-server-plugin/hud_fire_bullets.h), rules in [`hud_game_shot.h`](../plugin/cs2-server-plugin/hud_game_shot.h)). Movement term: the record's `inaccuracy_move` on matchmaking demos; elsewhere its inaccuracy minus the gun's `m_fAccuracyPenalty` of the tick before (or that penalty one recovery tick on, when the shot tick's recovery ran first). Over 1e-6: MOVING. No AT LIMIT: the game answers what the demo's speed can't (finding 33).
- **RECOVERING:** at a burst's first shot, the penalty the game used, over the gun's standing floor for its mode (`m_flInaccuracyStand`), is more than a tenth of what the shot before left (its penalty plus `m_flInaccuracyFire`, over its floor; without a shot before of the same gun in this life, one `m_flInaccuracyFire`), and a landing, a re-draw of the gun or a change of its mode lies after that shot and within 4 s. The shot row says "landed/drew/scoped N ms before", N from the latest such event. The penalty a shot used: with `Extra`, its inaccuracy less the movement and air terms, on the ground or in the air; else the tick before's, one recovery tick on when the shot tick's recovery ran first (finding 46). A life ends at a death, a new pawn, or more than 32 ticks unseen (finding 45). A draw or a mode change needs a weapon held on both ticks (nothing held is unknown), and events lie in the shot's life (finding 48). With the gun's mode unreadable (the HUD, when a CS2 update hides the scope fields), or across ticks not read (fast playback), a mode change can't be seen; only a gun with a second mode (zoom, burst, a detachable silencer, the R8) has one to hide, and only for a shot in the mode with the lower floor (a scope-in). Then the row names no cause, and with no event seen the shot is UNKNOWN, unless the gun leaves its scope as it fires (AWP, SSG 08) and fired scoped: RECOVERING (finding 51).
- **Without the record** (a demo without them; a landing tick without `Extra`): the rule of 5, AT LIMIT included.
- **Facts:** from the history file's shot table once it lines up (exact, from the demo); before that, the ticks the HUD read. With TrueView those can put the spectated player's attack time a tick off, which only moves the punch size (validation.md, finding 42).
- **Fast playback:** when the game skipped the shot's tick, the verdict comes from the readings around it only when they prove it; else UNKNOWN, "tick skipped, play slower" (G15). Facts the HUD didn't read leave the record unused, and the rule of 5 decides.
- **Rule of 5:** speed and ground state at the shot's tick. The limit is that of the mode the game's record says the shot was fired in, a scope-in on the shot's tick too (finding 49). Without a record it's the tick before's, the weapon and scope the shot was fired with: snipers drop the scope on the tick they fire, and a player can switch weapons on it (validation.md, finding 17). A shot judged from the readings around it in fast playback (G15) takes those readings' limits. When the scope can't be read, the speed rule says UNKNOWN for a gun with a scoped speed, for every player, and the record's verdict stands (finding 49).
- **Tolerance:** at least 99% of paired shots, ignoring shots 1 tick from a change.
- **Checked:** against the reference's own limit (3). The ignored shots are the close counter-strafes the HUD is for (G9).

### 12. Shot timing

- **Means:** accurate shot: how long the player had been accurate when they fired. Moving shot: how long until they became accurate. Whole ticks × tick length (15.6 ms at 64 ticks).
- **Source:** `HudShotTracker` ([`hud_shots.cpp`](../plugin/cs2-server-plugin/hud_shots.cpp)).
- **Tolerance:** exact, in ticks.
- **Checked:** "shot timing" and "timing text". The log carries the shot row's `burst_tick`, `timing_ticks`, `timing_text`. The comparison works out the ticks from the reference alone (from its own shot tick), and the text from the ticks with a separate Python formatter. 15 of 15 bursts on the exact tick (validation.md), after finding 13.
- **One formatter:** the shot row uses `HudFormatShotTiming` (G10, fixed). The graph's band carried the same text as a label until the UX pass (5 Nov 2026); it has none now, so the shot row is the only place the timing is written. The row leads with it, large and in the verdict's colour, and leaves out the verdict word when the timing says it ("stopped …", "… too early", "no stop within 0.5 s"; IN AIR keeps its word).
- **"tagged":** an accurate shot whose accurate stretch began on a tick the player was hit (16) says "tagged 47 ms before": the hit cut the speed under the limit, the player didn't stop. Pink. Checked by "hit stop": the log's `burst_by_hit` against whether the reference's own stretch starts on a drop of its modifier; the text by "timing text".
- **"punched":** the details line adds "punched 1.4°" in the same pink when a hit's aim punch moved the bullet further than the gun's cone at that shot: twice the networked hit punch, decayed to the shot's attack time by the game's own rule, against atan(inaccuracy + spread) of the record (validation.md, finding 41). It doesn't change the verdict. Checked by "punch". It adds "clean in 60 ms": how much later, with the same inaccuracy, the punch would have been within the cone, and a strip along the shot row's bottom edge from the hit to when the punch reads 0, solid until it was within the cone, with a tick at the shot. The punch only shrinks, so both times are found by halving (the HUD, the report and the comparison each with their own code). Checked by "punch time" (validation.md, finding 44).

### 13. Shot details

- **Means:** speed at the burst's first shot, shots in the burst, and how long ago.
- **Source:** a burst is shots fired before the gun recovered from the one before ([`hud_recovery.h`](../plugin/cs2-server-plugin/hud_recovery.h)), so its first shot is a fresh one: CS2's own recovery, from the game's weapon data. After a shot the firing inaccuracy falls by a factor of 10 every recovery time: standing or crouched (the tick's `FL_DUCKING`), and the slower final time late in a spray (by the recoil index, worked out from the shots). An AK-47 tap recovers in 24 ticks standing (0.37 s), 20 crouched, 30 after ten shots; a Desert Eagle in 52 (0.81 s). A gun not in the table: 250 ms, the rule before. Checked against the demos' own firing penalty (`m_fAccuracyPenalty`, validation.md finding 39), which a CS2 update could change: the weapon table is regenerated nightly, the rule isn't.
- **Stance:** the pawn's `m_fFlags`, read at the network update like the ground state (TrueView re-simulates it). Missing after a CS2 update, every tick counts as standing (logged with the other fields, no panel note): 99.7% of the corpus's burst calls stay the same.

### 14. First shots

- **Means:** the spectated player's accurate first shots out of all their bursts: this round ("3/4 round"), the demo so far ("21/30 demo"), and the verdicts of their last 12 bursts.
- **Source:** [`hud_tally.h`](../plugin/cs2-server-plugin/hud_tally.h). Every player's shots are kept for the whole demo (the spectated one's from the shot row, everyone else's read at each network update), so switching players or seeking back keeps them, and a shot watched twice counts once. Rounds from the game rules' `m_nRoundStartCount`. Each shot carries whether it starts a burst, from a recovery clock per player fed at every network update; the first shot after a seek, a switch of player or fast-forwarding has no shot before it on that clock and goes by the shot kept before it, a new burst when that's further back than the gun can take to recover. A burst counts only when that long before its first shot was watched (0.51 s for an AK-47). Counts go up to the tick shown.
- **"partial":** part of the round up to the tick shown wasn't watched (a seek past it, fast-forward), so bursts may be missing. Watching from the round's start, or from inside its freeze time, is complete.
- **Counts:** ACCURATE first shots out of all first shots but UNKNOWN and AT LIMIT; RECOVERING counts against, like MOVING.
- **Checked:** "first shots" (validation.md); every player's shots by "tally found", "tally real", "tally verdict" and "tally speed", the record and cause by "tally source" and "tally cause"; the round counter by "round".
- **Fast playback:** shots on ticks the game didn't read count only with a proven verdict (G15); the count was 98.75% right at 4x, accepted.

### 15. Slow-motion glide

- **Means:** below 0.5x, the number, word and bar glide from the previous tick's speed to this one's, like the game's own view (`598f195`).
- **Checked:** "glide": `hud-frames.csv` has a row per slow-motion frame with the drawn speed, word and line. Every frame's speed lies between the reference's speeds of the tick before and the tick shown, and the word and line follow from it: 9,978 of 9,978 frames at 0.1x. A blend of two speeds under the limit is under it too, so the word only changes between ticks on different sides of the limit.

### 16. Hit marks

- **Means:** the spectated player was hit on this tick and the hit cut their speed ("tagging"). The graph draws the drop into that tick in pink with a small impact burst. While the modifier is under 1, the readout's left says TAGGED and "slowed to N%": the modifier on the tick shown, in whole percent (the share of the weapon's max speed the player can reach).
- **Source:** the pawn's `m_flVelocityModifier`, read when a network update ends ([`hud_hits.h`](../plugin/cs2-server-plugin/hud_hits.h)). A hit sets it between 0.2 and 0.9, the speed is capped at that fraction of the weapon's max speed, and it recovers 0.00625 a tick. A tick is a hit when it's lower than on the tick before. In the game, where a state can arrive a few ticks ahead and then the real one again, each reading is compared with the state it came from (`HudHitDetector`). TAGGED's value is the newest accepted reading at or before the tick shown, carried on at the rate, never past a later reading (`HudHitDetector::ModifierAt`, finding 53): the readings' states run up to 6 ticks ahead of the tick shown. While the panel follows the player's clock (Which tick, above), it's the history file's modifier on that tick (version 8), as the readings lag it.
- **Why this field:** over the corpus (validation.md, finding 37), every drop follows a `player_hurt` for that player by 0 to 2 ticks, and the speed is cut on the drop's own tick. The damage (`m_iHealth`, `m_flTimeOfLastInjury`, the event) comes 2 ticks before the cut, and fire, falls and the bomb hurt without slowing. The drop is the slowdown.
- **Checked:** "hits real", "hits found" (every HUD hit is a reference drop and vice versa, within a tick) and "hit cause" (every HUD hit has a `player_hurt` 0 to 3 ticks before, from `tools/reference -hurts`). After a seek, the graph's hits come from the history file's hit flag (version 2); the file's hits are the reference's drops, tick for tick, on both demos tested. In game (finding 37): 22 of 22 hits on their tick, each with its `player_hurt`, at 1x and 0.25x; after a seek, the rebuilt graph's hits on the reference's 4 ticks. "slowed": TAGGED's modifier (`shown_modifier`) is the reference's on the tick within 0.0002, within a tick; replayed from 47 in-game logs, 5,445 of 5,446 ticks (finding 53).

### 17. Shots that did damage

- **Means:** the shot's bullet took health from an enemy, whatever its verdict. Its mark on the graph is green instead of white.
- **Source:** the history file's shot table (version 7, flag bit 3): [tools/history](../tools/history) pairs each `player_hurt` by a gun with the attacker's latest shot on its tick or up to 2 ticks before, else the tick after, the shot report's rule; one that took health from a player of the other team marks the shot. The HUD doesn't read the events in the game: without the file, or before it lines up, its mark stays white.
- **Checked:** offline, the file's flag against the shot report's hit on 43,419 of 43,419 in-match shots of 15 demos (validation.md, finding 54). In game: "connected", the log's `shot_hits_enemy` against the reference's `player_hurt` events with teams (`tools/reference -hurts`), within a tick, target 99%: 26 of 26 shots on FURIA vs NaVi Nuke and 5 of 5 on MM_2 at 1x.

### 18. Hit punch time

- **Means:** how long a hit's aim punch moved the player's bullets: from the punch's start until the punch model (finding 41) reads 0, in whole ms, written over the hit's impact mark ("+26 ms"). "+0 ms": the hit threw no punch (arms, legs, a helmeted head). Nothing: not known (a history file before version 9 after a seek, or ticks not read live). A hit adds no inaccuracy and no spread to the gun (finding 56): the punch is all that moves the bullets.
- **Source:** the start is a tick on which the pawn's `m_pAimPunchServices.m_unpredictableBaseTick` changed (to a value other than 0), with `m_unpredictableBaseAngle` then; the base tick's value runs on the pawn's own clock, so only its change tells. It's looked for 2 ticks before the hit mark, then 1 (`kHudHitPunchBefore`): live from the ticks kept at each network update (`HudHitPunchMsAt`), after a seek from the history file's kick table (version 9, `HudFileHitPunchMs`). The time is `HudHitPunchTicksUntil(angle, 0)`, the model's.
- **Checked:** the kick table against a frame-by-frame extractor, 1,020 of 1,020 kicks bit for bit on 4 demos, and every body or bare-head gun hit has a kick 2 ticks before its mark on 743 of 751 hits (1 tick on 4), no arm, leg or helmeted head hit has one ([history.md](history.md)). Live against the file: `compare_graph.py` compares `hit_punch_ms` between the watched and the rebuilt graph. In game: finding 56.

## Gaps

Ordered by how much they could hide. "Offline": doesn't need CS2.

| Gap | What | How to close | Needs |
| --- | --- | --- | --- |
| G1 | ~~The limit isn't checked; the threshold and verdict checks use the HUD's own limit~~ | **Closed 3 Nov 2026.** Corpus max speeds match the table on all 52 measured combinations; the comparison judges the reference with them and checks the HUD's limit. Left: 12 weapons and the scoped SCAR-20 with too little running in the corpus | Done |
| G2 | ~~0.34, 0.95 and "horizontal speed" are CS:GO values, never checked in CS2. Sub-tick too: is spread judged at the tick or at the shot's moment within it?~~ | **Mostly closed 4 Nov 2026** ([validation.md](validation.md), finding 32): the game's own inaccuracy for 2,736 shots on a local dedicated server. Moving costs accuracy above exactly 0.34 of max speed, judged by the horizontal speed of the shot's tick. The HUD's old slack, 0.002 of max speed, called shots up to 0.342 accurate that the game doesn't; now 0.05 u/s, the demo's precision. Crouch-walking, scoped and air shots (finding 33): at full crouch speed the game's speed is on the threshold or one float step over, and over is penalised; the demo can't show which, so the HUD says AT LIMIT within 0.05 u/s either way. Open: the jump's penalty after landing (finding 34, G6) | Done |
| G3 | ~~Shot timing isn't logged or checked~~ | **Closed 3 Nov 2026.** Logged and checked; found and fixed every burst being a tick off (finding 13). Left: frame rates well under 64 fps | Done |
| G4 | ~~The slow-motion glide isn't logged, and its check predates it~~ | **Closed 3 Nov 2026.** Per-frame log and the "glide" check, 100% at 0.1x | Done |
| G5 | ~~An unknown ground flag counts as on the ground~~ | **Closed 4 Nov 2026.** Word, line and verdicts say UNKNOWN; checked in game with the flag forced unknown | Done |
| G6 | ~~The verdict judges speed only~~ | **Closed 5 Nov 2026:** a burst's first shot is a fresh one, by the gun's own recovery (13, finding 39); the verdict is the game's own movement term from its per-shot record, and a burst's first shot still held over the line by a landing, re-draw or scope change reads RECOVERING (11; findings 40, 42). The user chose this over a strict "best accuracy" verdict | Done |
| G7 | Ladders read as IN AIR | Find ladder ticks in the corpus (move type in the reference); decide what to show | Offline |
| G8 | Shots and verdicts are covered for few weapons and situations | Coverage table from the reference: ticks and shots per weapon, mode and situation, flagging thin ones | Offline |
| G9 | Ticks and shots next to a crossing are left out of the checks | Score them separately, at the same-tick standard | Offline |
| G10 | ~~The accuracy rule and the timing text each have two implementations~~ | **Closed 3 Nov 2026.** The word, its colour and the graph's colour use `HudSpeedAccuracyFor` like the shot verdicts (`HudLiveStateFor`); the graph's label uses the shot row's formatter | Done |
| G11 | What's drawn isn't checked | Reference images of [`tools/hud_preview`](../tools/hud_preview) for fixed frames, compared in CI | Offline |
| G12 | ~~First shots resets on every seek and player change~~ | **Closed 4 Nov 2026.** Per round and per player, with the demo so far and "partial"; checked against the reference's shots, verdicts and round starts. Found findings 15 to 17 | Done |
| G13 | ~~Key lanes fill ticks without a frame with the previous tick's keys~~ | **Closed 4 Nov 2026.** Their keys come from the decoder, marked under the graph, logged and checked ("filled keys") | Done |
| G14 | ~~"at the limit" can show next to MOVING~~ | **Closed 3 Nov 2026.** The line follows the word: "just over limit" when moving under a unit over | Done |
| G15 | ~~Above 1x a shot takes the frame's tick and speed, up to 3 ticks late~~ | **Closed 4 Nov 2026.** Shots land on their own tick (`m_fLastShotTime`); a tick the game didn't read gets a verdict only when the readings around it prove it, else UNKNOWN, and no timing. 4x: verdicts 80 of 80 and 349 of 349. The rest at fast playback is accepted (validation.md) | Done |

Runs before 3 Nov 2026, 21:00 logged only about half the ticks: CS2 slept while unfocused (validation.md, Eligible ticks). The test bench now turns that sleep off.
