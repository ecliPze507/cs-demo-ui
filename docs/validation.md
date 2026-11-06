# Validation (M4)

The HUD's numbers are checked tick by tick against an independent demo parser. [measurement-spec.md](measurement-spec.md) says what each number means, what checks it, and what isn't checked yet.

**Status, 3 Nov 2026:** all 15 demos that play on today's CS2 (5 HLTV, 5 matchmaking, 5 FACEIT) pass every criterion: 64 segments, 217,102 eligible ticks, after three fixes (see Findings). The three newest ran on CS2 1.41.9.5, the rest on 1.41.9.4.
- **Corpus:** complete; POV and pre-14089 demos dropped (see Corpus).
- **Tests:** T3, T5, T6, T8 done; T10 partly.
- **Shot feedback:** one segment per demo: all 274 reference gun shots found, none extra, every verdict (accurate, moving, in the air) agrees. Found crouch-walking judged "moving" (finding 10).

## How it works

1. **Reference.** [`tools/reference`](../tools/reference/main.go) reads the demo with [demoinfocs-golang](https://github.com/markus-wa/demoinfocs-golang) `v6.0.0-rc.1` (pinned in `go.sum`). One row per server tick and player:
   - position; velocity (networked `m_vecVelocity`, or position deltas before protocol 14089);
   - weapon, weapon mode, scope state, accuracy penalty;
   - keys of the user command the server ran on that tick;
   - in the air (`m_hGroundEntity` empty).

   `-shots` also writes every gun shot, from two sources the HUD doesn't use: `weapon_fire` game events and `m_fLastShotTime` changes (demoinfocs' `WeaponFire`). The HUD counts its magazine (`m_iClip1`) going down. On matchmaking Dust2 the two agree on 2,778 shots, all same tick; each has 3–5 the other lacks, 3 of them at tick 1 when weapons first appear. The comparison uses the game events when a demo has them. Both report clicks on an empty magazine; the `dry` column marks them (magazine empty before and after) and the comparison leaves them out (finding 15).

   `-rounds` writes each round start tick (demoinfocs' `RoundStart`: round win reason back to "in progress"). The HUD counts rounds by `m_nRoundStartCount`.
2. **In-game log.** [`tools/testbench.ps1`](../tools/testbench.ps1) `-Csv` plays the demo in the separate CS2 copy with `HUD_CSV=1`. The plugin writes `hud-ticks.csv`: one row per demo tick shown, for the watched player, exactly what the panel shows.
3. **Comparison.** [`tools/compare_reference.py`](../tools/compare_reference.py) joins the two on player and server tick and applies the pass criteria:

   | Check | Pass |
   | --- | --- |
   | Speed | Within 1 u/s or 1% (networked) / 3% (position deltas) on ≥99% of eligible ticks |
   | Limit | HUD threshold is 0.34 of the weapon's measured max speed, within 0.01 u/s, on 100% of ticks, ignoring 3 ticks either side of a weapon or scope switch |
   | Above or below the accuracy threshold | ≥99.5% agreement, ignoring 1 tick either side of a crossing. Reference judged with its own limit |
   | Weapon | 100%, ignoring 2 ticks either side of a switch |
   | Keys | ≥99% per key for W, A, S, D, crouch, walk, jump; fire ≥95% |
   | Key timing | Keys shown belong to the same tick as the speed shown, within 1 tick |
   | Spikes | No tick above 400 u/s |
   | On the ground | ≥99.5% agreement, ignoring 1 tick either side of a jump or landing |
   | Shots found | ≥99% of reference gun shots have a HUD shot within 2 ticks, paired one to one |
   | Shots real | ≥99% of HUD shots have a reference shot within 2 ticks |
   | Shot verdict | Accurate, moving or in the air agrees on ≥99% of paired shots, ignoring shots 1 tick from a change |
   | Shot timing | The shot row's ticks (how long the player had been accurate when they fired, or how long until they were) within 1 tick of the reference's, worked out from its own speed, limit and ground state from its own shot's tick, on ≥99% of bursts whose verdict agrees. Exact figure reported beside it |
   | Timing text | Shot row says what its ticks should read ("stopped 47 ms before", "31 ms too early"), 100% of bursts |
   | Panel text | Word and line under it ("12 under limit", "just over limit") follow from the speed, limit and ground state shown, 100% of ticks |
   | Glide | In slow motion, every frame's drawn speed lies between the reference's speeds of the tick before and the tick shown, and the word agrees, 100% of frames (`hud-frames.csv`) |
   | Filled keys | Lane keys for ticks the game drew no frame on agree with the reference's, all keys at once, ≥99% of such ticks (`hud-undrawn.csv`) |
   | Round | Each change of the HUD's round counter within 2 ticks of a reference round start, and each round start the log watched across has one, 100% |
   | Tally found, tally real | Every player's shots in the first-shot tally (`hud-shots.csv`) against every player's reference shots in the stretches watched, ≥99% both ways |
   | Tally verdict, tally speed | Verdict agrees on ≥99%, ignoring shots 1 tick from a change; speed within 1 u/s or 1% on ≥99% |
   | First shots | Panel count (this round and the demo, accurate of all, and "partial") equals what the reference's shots, verdicts and round starts give for the stretches watched, 100% of ticks. Where the HUD's tick may differ by one (a shot a tick from the gun recovering, a stretch starting there), either answer passes |

   **Shots are judged by the limit of the tick before**, on both sides: the weapon and scope the shot was fired with (finding 17).

   **Unknown ground state** (`on_ground` -1) must read "unknown" in the word, the line under it and the verdicts. Such shots are counted on their own line, not in the verdict checks; the first-shot check expects them left out.

   **The reference's own limit.** The HUD takes max speeds from the game's weapon data; the comparison doesn't. It uses [`validation/weapon_speeds.json`](../validation/weapon_speeds.json), measured by [`tools/measure_weapon_speeds.py`](../tools/measure_weapon_speeds.py): the most common speed per weapon, mode and scope state (a running player settles at max speed). Weapons with under 200 ticks at max aren't measured; their ticks go on an "unmeasured" line. The 0.34 is still shared with the HUD ([measurement-spec.md](measurement-spec.md), G2).

   **Eligible ticks:** playback not paused or fast-forwarding; player alive 16 ticks; 32 ticks clear of a seek. Shot checks count only shots with a gun out, inside a stretch the log covers (one row per frame). Runs before 3 Nov 2026, 21:00 drew ~35 fps, so roughly every other tick had a row: CS2 sleeps 20 ms a frame while unfocused (`engine_no_focus_sleep`). [`testbench.ps1`](../tools/testbench.ps1) now turns that off and restores the account's setting afterwards; the test copy draws 135–170 fps, focused or not, so every tick has a row.

[`tools/validate.ps1`](../tools/validate.ps1) runs all three for one demo. Each segment seeks to a demo tick, optionally spectates a player, and logs for a set time; the comparison runs over all segments.

### Timing

- **The demo tick runs a fixed number of ticks ahead of the server tick:** 2 on these demos. The comparison finds the offset per log from ticks where the player moves (standing still matches any offset).
- **Rows are lined up by the tick they show, not their demo tick.** The HUD logs the simulation tick on screen (`keys_tick`); the row's tick is that minus the log's usual lead over the demo tick (finding 26). At 1x the two agree on 99.6–99.9% of rows. At 4x the state shown trails or leads the demo's tick counter by 1 to 3 ticks on 25–40% of frames: by demo tick the speed matched on 93% of rows, by tick shown on 100%. The row's shots, the shot row's burst and the first-shot count go with it. The first-shot tally and round counter keep the demo's tick counter, as in the HUD, with their own offset found from the tally's shots; since finding 30 the two offsets agree. The report gives the gap between the clocks ("shown tick"). Matches within one tick count; the strict same-tick figure is reported beside them.
- **Keys are compared at their own offset,** so a timing shift between keys and speed shows once, as "key timing", not as wrong keys.
- **Reference keys sit on the tick the server ran them.** GOTV demos carry each user command in the tick it was executed (`server_tick_executed` runs a constant offset from the parser's tick), so they line up with the reference's velocity; speed rises one tick after a key press, as expected.

## Running it

The CI build makes the reference parser with the pinned Go (`out/reference/reference.exe`):

```bash
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Ci
```

```bash
powershell -NoProfile -File tools/validate.ps1 -Demo ../demos/match.dem -OutDir ../m4/match -Segments 7919:1,34098:4
```

- **Segments:** `tick:player`. Player is the number `spec_player` takes: the controller entity index (the shot report's `slot`), past 10 on HLTV demos. Names don't work (read as 0). A player dead at that tick isn't switched to, so seek to a round start; the reference's `freezetime` column shows where rounds begin. `spec_player` runs 16 ticks after the seek, from an actions file next to a hard link of the demo in `-OutDir\demo` (finding 27).
- **Output:** logs, `report.txt` and `summary.json` in `-OutDir`.
- **TrueView (T3):** pass `-GameArgs '+cl_demo_predict','0'`.

## Corpus

[`validation/corpus.json`](../validation/corpus.json) lists the demos by SHA-256, with map, protocol and build. The demos aren't in the repository.

| Category | Needed | Have |
| --- | --- | --- |
| Premier or matchmaking | 4 | 5 (Dust2, Ancient, three on Mirage; August to October 2026; Premier or Competitive not checked) |
| FACEIT | 3 | 5 (Nuke, Inferno, three on Cache) |
| HLTV, last 60 days | 3 | 5, all IEM Beijing 2026: NaVi vs Falcons (Ancient, Mirage; 2 Nov) and FURIA vs NaVi (Ancient, Nuke, Cache; 3 Nov, two maps to overtime) |
| POV | Dropped | CS2 matches don't produce POV demos any more. |
| Before protocol 14089 | Dropped | 2 listed (G2 vs NaVi), but they need a CS2 build from before 28 Jul 2025. The position fallback was tested by hiding the networked velocity instead (T2). |

A demo newer than the test copy doesn't play. FURIA vs NaVi (protocol 14195) needed the copy updated to 1.41.9.5 (copies the changed game files from Steam's install without changing it).

All run at 64 ticks. Valve's matchmaking demos encrypt some net messages (chat among them); the reference skips those without a key, and none feed the checks.

## Results

Plugin build of 3 Nov 2026 (`server.dll` `0d83ee99…`) on the CS2 test copy, 100 s per segment from a seek, timescale 1.

**NaVi vs Falcons, Ancient:** seek to 130000 (no player switch), then round starts 7919, 34098, 56243, 83503, 120359.

| Check | Result | Same tick only | Ticks |
| --- | --- | --- | --- |
| Speed | 100.00% | 92.16% | 20,140 |
| Threshold | 100.00% | 100.00% | 13,630 |
| Weapon | 100.00% | 100.00% | 19,724 |
| Keys (each of W, A, S, D, crouch, walk, jump, fire) | 100.00% | 99.27–100% | 20,140 |
| Key timing | Same tick | | |
| Spikes | None | | |

**NaVi vs Falcons, Mirage:** seek to 150000, then round starts 14918, 45906, 81479, 131878, 174162.

| Check | Result | Same tick only | Ticks |
| --- | --- | --- | --- |
| Speed | 99.99% | 91.72% | 20,028 |
| Threshold | 100.00% | 100.00% | 12,283 |
| Weapon | 100.00% | 100.00% | 19,349 |
| Keys | 99.96% (A) to 100.00% | 99.18–100% | 20,028 |
| Key timing | Same tick | | |
| Spikes | None | | |

The camera followed seven players across the segments. Scope state agreed on 100% of ticks (T4 passed in M2).

**Matchmaking and FACEIT:** 4 segments per demo at round starts across the match, each on another player. faceit2 and faceit5 failed the weapon check by 0.1–0.3% (finding 8) and are shown re-run with the fix; the other eight ran on the build before it, from the same sources as the HLTV runs. Two segments each of MM_2 and NaVi vs Falcons Ancient, re-run with the fix, still pass every check.

| Demo | Build | Speed | Threshold | Weapon | Keys (lowest) | Ticks |
| --- | --- | --- | --- | --- | --- | --- |
| Matchmaking, Dust2 | 10847 | 100.00% | 100.00% | 100.00% | 100.00% | 14,170 |
| Matchmaking, Ancient | 10955 | 100.00% | 100.00% | 100.00% | 100.00% | 14,065 |
| Matchmaking, Mirage | 10847 | 100.00% | 100.00% | 100.00% | 100.00% | 13,528 |
| Matchmaking, Mirage | 10847 | 99.99% | 99.98% | 100.00% | 100.00% | 12,909 |
| Matchmaking, Mirage | 10847 | 100.00% | 100.00% | 100.00% | 99.99% | 13,765 |
| FACEIT, Nuke | 10955 | 100.00% | 100.00% | 100.00% | 100.00% | 13,737 |
| FACEIT, Inferno | 10955 | 99.95% | 100.00% | 100.00% | 99.97% | 13,300 |
| FACEIT, Cache | 10924 | 99.99% | 100.00% | 100.00% | 99.99% | 14,110 |
| FACEIT, Cache | 10924 | 99.99% | 100.00% | 100.00% | 99.99% | 13,642 |
| FACEIT, Cache | 10955 | 99.99% | 100.00% | 100.00% | 100.00% | 13,700 |

All 40 segments: keys from the same tick as the speed, no tick above 400 u/s.

**FURIA vs NaVi, CS2 1.41.9.5:** first run on the 2 Nov 2026 update, with finding 8's fix. 4 segments per map, including an overtime round on Ancient (seek to 231000) and Nuke (232973).

| Map | Speed | Threshold | Weapon | Keys (lowest) | Ticks |
| --- | --- | --- | --- | --- | --- |
| Ancient | 100.00% | 100.00% | 100.00% | 99.95% (A) | 13,473 |
| Nuke | 100.00% | 99.99% | 100.00% | 100.00% | 13,063 |
| Cache | 100.00% | 100.00% | 100.00% | 100.00% | 13,472 |

Keys from the same tick as the speed, no tick above 400 u/s.
- **Replaced segments:** one seek per map landed in the freeze time after the last round or a timeout, so nobody moved (finding 6); replaced with other rounds.
- **Seek back to the start:** one seek to Nuke 240386 reached it, then playback jumped to tick 0. It passed but covered the map start, so isn't counted.

**Shots and ground state, CS2 1.41.9.5:** one segment per corpus demo (15), round starts mid-match, build with shot feedback and threshold slack (finding 10). Every segment passes every check: speed 99.98% of 59,516 ticks, threshold 100% of 32,092, weapon 100% of 57,035, keys ≥99.91%.

| Demos | Shots found | Shots real | Shot verdict | On the ground (ticks) |
| --- | --- | --- | --- | --- |
| Matchmaking (5) | 95 of 95 | 95 of 95 | 84 of 84 | 100.00% of 21,317 |
| FACEIT (5) | 129 of 129 | 130 of 130 | 126 of 126 | 100.00% of 19,229 |
| HLTV (5) | 50 of 50 | 50 of 50 | 48 of 48 | 100.00% of 18,430 |

- **Timing:** 67.5% of shots pair on the same tick, the rest 1–2 apart: the log had a row about every other tick (35 fps, see Eligible ticks), and a shot on a tick without a row goes into the next.
- **Fewer verdicts than shots:** shots within a tick of a threshold crossing, jump or landing aren't judged.
- **First run** (no threshold slack): 6 of 15 segments failed threshold or verdict, always at exactly the threshold speed: crouch-walking (finding 10). Detection was the same.
- **Cost:** panel 26.6 µs a frame on average, as before the shot row. Slowest frame ≤0.36 ms after the first 30 s, up to 0.7 ms in the first 30 s after loading, as in earlier runs.

**T3, TrueView:** Ancient 56243 with `cl_demo_predict 0` and `2`: both pass every check (speed 100% on 3,073 and 2,912 ticks, keys same tick). The default (1) is the runs above. The HUD matches in every TrueView mode.

**T6, accuracy penalty:** `m_fAccuracyPenalty` read on every tick with a gun (18,638 ticks). Matches the reference within 0.001 on 99% of ticks, median difference 0.0003. Rises while firing (median 0.014–0.016, against 0.0064 otherwise). Usable as a secondary gauge.

**T5, keys after seeks:** all 14 NaVi vs Falcons segments (fixed build), 12 FURIA vs NaVi and 40 matchmaking and FACEIT segments: keys from the first tick after the seek, on ≥99.9% of ticks.

**T8, capture: passes.** Record the panel with OBS; `startmovie` leaves it out.
- **`startmovie`:** frames have the game's interface but not the panel. The launcher keeps the recordings (finding 7).
- **OBS Game Capture, 3 Nov 2026:** shows the panel. OBS 33.0.0, CS2 1.41.9.5, windowed 1280x720, MM_1 from 65487, player 7, 1x. Script [`tools/obs_capture.ps1`](../tools/obs_capture.ps1); data in `m4\obs`.
  - **Panel in every frame:** all 20 capture screenshots (one a second) and 4 of OBS's output. Panel area mean brightness 43–67, against 116–210 in an adjacent game strip. Sharp at native size, nothing torn or missing.
  - **Recording:** 32 s of x264, 1,927 of 1,953 frames written, file finalised normally.
  - **Frame rate:** 35.1 fps capturing and recording (rows per 64 ticks in `hud-ticks.csv`), against 36.2 without OBS on the same ticks: OBS costs ~1 fps. OBS open, no capture: 36.1 against 36.6.
  - **Hook:** OBS logged "d3d11 shared texture capture successful". No crash, no plugin errors. HUD update averaged 61 us, against 46 us before with the CSV on. One frame took 16.5 ms against the usual ~1.5 ms max; cause unknown.
  - **NVENC:** OBS 33 refuses it on NVIDIA driver 560.94 ("outdated_driver"), so the run used x264. Old drivers need updating for hardware encoding; the panel is unaffected.
  - **Not covered:** Window Capture, Display Capture, fullscreen, other OBS versions.

**Slow motion, 3 Nov 2026:** same build at `demo_timescale 0.1` and `0.01` (slowest tried; CS2 accepts it). One launch per demo: `validate.ps1 -AfterSeek 'demo_timescale 0.1'`, and for 0.01 a sequence file (`<demo>.dem.json`) switching speed just before a burst. Logs split by their `timescale` column, each speed compared on its own.

| Demo, speed | Seek | Ticks | Speed, threshold, weapon, keys, ground | Shots found, real, verdict | Spikes |
| --- | --- | --- | --- | --- | --- |
| Matchmaking MM_1, 0.1x | 67721, player 7 | 628 | 100% | none in the stretch | 0 |
| Matchmaking MM_1, 0.01x | from 68380 | 72 | 100% | 5 of 5 | 0 |
| FACEIT faceit2, 0.1x | 74807, player 7 | 908 | 100% | 29 of 29 | 0 |

- **Same tick only is 100% too,** against ~92% at 1x, where some values match a neighbouring tick (finding 3); in slow motion every tick gets frames and a row.
- **The panel steps once per tick** while the scene interpolates: ~6 updates a second at 0.1x, one every 1.6 s at 0.01x. Shot timings are in demo time, so read the same at any speed.
- **Not covered:** 0.25x (by eye only), an HLTV demo, speeds below 0.01x.

**The limit, measured from the demos, 3 Nov 2026:** measured max speed matches the HUD's table for all 52 weapon, mode and scope combinations with enough running in the 15 demos: every pistol but the CZ75 and R8, AK-47, M4A4, M4A1-S, FAMAS, Galil, AWP scoped and unscoped, SSG 08, unscoped SCAR-20, MAC-10, MP7, MP9, P90, XM1014, MAG-7, knives, grenades, C4. Crouch-walking is exactly 0.34 of max (26 combinations with enough of it), walking exactly 0.52 (47). Output in `m4/weapon_speeds.txt`.
- **Not measured:** too little running for the MP5-SD, Negev, Sawed-Off, Nova, SG 553, scoped SCAR-20 and R8; none for the AUG, G3SG1, M249, UMP-45, PP-Bizon and CZ75. Checked against the game's weapon data only.
- **Zeus:** table speed 1.0 (weapon data); runs at 230 u/s in the demos. The HUD shows no limit for it, so nothing uses that number.
- **Re-run with the reference's own limit:** the 15 shot-feedback segments (current build) pass: limit 100% of 34,548 ticks, threshold 100% of 32,070, shot verdict 258 of 258; 57 ticks had a weapon without a measured speed. Older logs fail threshold on 0.6–4% of ticks: all 223 listed misses are within 0.6 u/s of the limit, crouch-walking, recorded before finding 10's fix (they passed then only because the comparison had no slack either). The faceit2 and faceit5 logs from before finding 8's fix fail limit together with weapon, as expected. Output in `m4/g1`.

**Shot timing, panel text and slow-motion glide, 3 Nov 2026** (measurement spec G3, G4, G10, G14): MM_1, round start 65487 at 1x and 67721 at 0.1x, player 7, build with findings 12 to 14 fixed. Output in `m4/batch1/x1b` and `slowb`.

| Check | 1x | 0.1x |
| --- | --- | --- |
| Shot timing | 15 of 15 bursts, all on the exact tick | no shots in the stretch |
| Timing text | 15 of 15 | |
| Panel text | 100% of 5,446 ticks | |
| Glide (and the text drawn with it) | | 100% of 9,978 frames |
| Every other check | pass | pass |

- **Frames:** a row for 91% of ticks at 1x, so some went undrawn; timings still exact. Not covered: frame rates well under 64 fps.
- **Before the fixes:** the first run (`m4/batch1/x1`, two segments) had every burst's timing a tick off (finding 13) and 2 ticks of text that didn't add up (finding 14). The run before crashed the game (finding 12).

**Unknown ground state, first shots per round, undrawn ticks, 4 Nov 2026** (measurement spec G5, G12, G13): MM_1, player 7. Output in `m4/g12`; reference with dry fire and round starts in `m4/g12/MM_1`.

| Run | Build | Result |
| --- | --- | --- |
| `final`: round 9 start, 1x, 60 s | final | Every check passes: tally 90 of 90 shots, all exact tick; tally verdict 85 of 85; first shots 100% of 694 ticks; round 9 complete, not partial, after a seek to its start |
| `x1`: round 10 start, 1x, 120 s, into round 11 | before findings 16 and 17 | Every check passes, round 2 of 2. Other players' tally shots all a tick early (finding 16), inside tolerance |
| `unknown`: as `final`, ground state forced unknown | before finding 17 | UNKNOWN and "ground state unknown" on all 3,592 ticks; all 93 shots "unknown", none counted. Tally found 89 of 90: the shot of finding 17 |
| `x4`: round 11 start, 4x, 75 s | before finding 17 | Filled keys 100% of 4,355 undrawn ticks; round 4 of 4. Fails on shots: below |

- **At 4x shots were judged on the wrong tick:** a frame spans ~2 ticks, and a shot took the frame's tick (up to 3 late) and its speed. Shot timing 74% within a tick, tally speed 71%, tally verdict 98.7%; one wrong verdict carried into the first-shot count for the rest of the demo (83% of ticks). Every non-shot check passes. Should hold below 64 fps at 1x too, not measured (`+fps_max 40` didn't take; the copy drew 64 fps). Measurement spec G15.
- **Undrawn ticks at 1x** are rare at the copy's 110–140 fps: 6 to 16 per minute.
- **Cost:** reading every player's magazine adds 6–11 µs per frame at each network update; whole HUD update 51–64 µs with CSV logs on.

**Fast playback, 4 Nov 2026** (measurement spec G15): MM_1, player 7. Output in `m4/g15`.

- **What the game reads:** at 1x, one network update per frame, state moving one tick at a time (1,900 of 1,914 updates in 30 s). At 4x, 34 updates a second for 128 frames, each 3 to 8 ticks: the HUD never sees most ticks.
- **Shots land on their own tick** at any speed, from the weapon's `m_fLastShotTime` against the shooter's simulation time: 486 of 511 on the reference's tick at 4x (before: 1 in 4). At 1x they keep the frame's tick, which matched on every shot (the last shot time's tick is one earlier there). *Corrected 4 Nov 2026: the tick is the last shot time rounded up, not its whole part, which put 60 of 99 shots at 4x on the tick before (finding 22).*
- **A shot on a tick the game didn't read** gets its verdict from the readings around it, only when they prove it: on the ground speed rises at most 21.5 u/s a tick, and only with a movement key held (the decoder has every tick's keys). Simulated on MM_1's 2,756 shots: never wrong; 10% left unknown with readings 2 ticks apart, 43% at 7. In game at 4x (`x4b`): shot verdict 80 of 80, tally verdict 349 of 349, tally speed 117 of 117; 151 tally shots unknown. Their timing is left out.
- **Accepted (user decision, 4 Nov 2026): the rest at fast playback.** First-shot count 98.75% at 4x, and the comparison lined a 4x log up 2 ticks off (its speed is stale between readings), so "same tick" figures there meant nothing. *Superseded the same day: rows are now lined up by the tick shown (finding 26); same-tick figures hold at 4x and showed four HUD bugs, fixed (findings 22 to 25).*
- **1x after the change** (`x1c`, round 10 start, 120 s, 165 fps): every check passes; shots 55 of 55, 98% exact tick; tally 149 of 149.

**Corpus re-run with TrueView, 4 Nov 2026** (findings 20 and 21): one 100 s segment per demo, 1x, TrueView on (default). Output in `m4/corpus-g15`.

| Demo | Before | After |
| --- | --- | --- |
| FURIA vs NaVi, Cache (55322, player 4) | Shots real 33% (36 for 12), shot verdict 9 of 10, tally 97%, ground 50 ticks off | Every check passes: shots 12 of 12, verdicts 10 of 10, timing 2 of 2, tally 209 of 209, all exact tick; ground 99.98% exact tick |
| Matchmaking, Mirage (MM_3, 38170, player 4) | Every check passes | Every check passes, all exact tick |
| FACEIT, Nuke (faceit1, 32308, player 4) | Every check passes | Every check passes, all exact tick |

With `cl_demo_predict 0` the pro segment passed every check before the fix, which proved the cause. MM_1 at 4x (`final4-MM_1-x4`): every verdict check passes (shot verdicts 71 of 71, tally 316 of 316). *Its first-shot figure (39%) was at first put down to the comparison's 4x alignment; corrected the same day: the HUD's round read "partial" to its end after the seek (finding 23).* The last build (`final5`) ran on the pro and matchmaking segments; on FACEIT and at 4x it behaves as the passing builds before it.

**Pro demos and fast playback, 4 Nov 2026** (findings 22 to 28). 100 s segments, TrueView on. Output in `m4/corpus-g16` to `corpus-g21`; figures from the final comparison.

Commit 4423a12 on 9 segments, 5 pro maps (FURIA vs NaVi: Cache, Nuke into overtime, Ancient; NaVi vs Falcons: Mirage, Ancient), 1x: every check passes on every segment. Shots 114 of 114, verdicts 98 of 98, tally 1,113 of 1,113, first shots 100% of 28,065 ticks. Exact tick: shots 109 of 114; the other 5 a tick late (finding 22).

Final build (`server.dll` `07f3e57e…`):

| Segment | Shots (same tick) | Verdicts | Tally (same tick) | First shots | Other checks |
| --- | --- | --- | --- | --- | --- |
| Cache, molodoy, 1x | 17 of 17 (100%), was 15 of 18 | 15 of 15 | 134 of 134 (99.3%) | 100% of 3,388 | all pass |
| MM_3, 1x | 39 of 39 (100%) | 34 of 34 | 156 of 156 (100%) | 100% of 2,902 | all pass, every one on the exact tick |
| MM_1, 4x | 104 of 104 (100%), was 39% | 84 of 84 | 629 of 630 (96.5%) | 100% of 8,021, was 39% | all pass; speed, keys, ground, weapon 100% on the exact tick |
| Cache, molodoy, 4x | 19 of 19 (100%) | 16 of 16 | 529 of 531 (93.4%) | 100% of 3,676 | all pass, same |

Intermediate builds (all pass): FACEIT faceit1 1x, shots 3 of 3, tally 127 of 127, all exact tick. Cache 55322 1x, shots 12 of 12. Nuke 1x, shots 8 of 8. Mirage AWP 1x (w0nderful), shots 3 of 3, all exact tick.

**Left at fast playback:**
- ~~Two shots in one network update~~: fixed, finding 29.
- **A shot on the update its shooter dies in:** the weapon is gone by the next reading. 1 in 531 at 4x on Cache; below, one per 4x segment on three of them (1 in 553 to 900), each time the shooter died 1 or 2 ticks after. Not at 1x (one tick per update).
- ~~The tally's shot ticks follow the frame~~: fixed, finding 30.

**Shots in one update, the tally's clock, wider coverage, 4 Nov 2026** (findings 29 to 31). 100 s segments, TrueView on, `spec_player` as in finding 27 (camera on the requested player until their death). Output in `m4/corpus-g22` to `corpus-g25`; figures from the final comparison, re-run on the saved logs after the first-shot check moved to the tick shown.

| Segment | Shots (same tick) | Verdicts | Tally (same tick) | First shots |
| --- | --- | --- | --- | --- |
| Cache, molodoy, 1x | 17 of 17 (100%) | 15 of 15 | 134 of 134 (100%), was 99.3% | 100% of 3,382 |
| MM_3, 1x | 39 of 39 (100%) | 34 of 34 | 156 of 156 (100%) | 100% of 2,903 |
| MM_1, 4x | 105 of 105 (100%) | 79 of 79 | 630 of 630 (99.8%), was 96.5% | 100% of 8,019 |
| Cache, molodoy, 4x | 19 of 19 (100%) | 14 of 14 | 530 of 531 (99.8%), was 93.4% | 100% of 3,603 |
| MM_2 (Ancient), shots in the air, 1x | 35 of 35 (100%) | 31 of 31 | 166 of 166 (100%) | 100% of 2,820 |
| MM_2, scout, 1x | 33 of 33 (100%) | 27 of 27 | 115 of 115 (100%) | 100% of 2,388 |
| MM_5 (Mirage), pistol round, 1x | 42 of 42 (100%) | 39 of 39 | 193 of 193 (100%) | 100% of 3,975 |
| FACEIT 2 (Inferno), pistol round, 1x | 31 of 31 (100%) | 27 of 27 | 121 of 121 (100%) | 100% of 4,469 |
| FACEIT 2, AWP round, 1x | 9 of 9 (100%) | 9 of 9 | 107 of 107 (100%) | 100% of 3,720 |
| FACEIT 4 (Cache), a bot, 1x | 31 of 31 (100%) | 29 of 29 | 173 of 173 (100%) | 100% of 3,816 |
| NaVi vs Falcons, Mirage, pistol round, 1x | 15 of 15 (100%) | 15 of 15 | 88 of 88 (100%) | 100% of 1,490 |
| NaVi vs Falcons, Ancient, pistol round, 1x | 17 of 17 (100%) | 14 of 14 | 80 of 80 (100%) | 100% of 2,966 |
| FURIA vs NaVi, Nuke overtime, sprays, 1x | 66 of 66 (100%), was 90.9% | 65 of 65 | 210 of 210 (100%) | 100% of 2,597 |
| FURIA vs NaVi, Ancient, sprays, 1x | 45 of 45 (100%), was 97.8% | 41 of 41 | 253 of 253 (100%) | 100% of 1,678 |
| MM_5, sprays, 4x | 183 of 183 (100%) | 162 of 162 | 899 of 900 (99.3%) | 100% of 8,152 |
| MM_4 (Mirage), sprays, 4x | 227 of 227 (99.1%) | 199 of 199 | 770 of 771 (99.2%) | 100% of 5,399 |
| FACEIT 3 (Cache), sprays, 4x | 136 of 136 (100%) | 89 of 89 | 552 of 553 (99.6%) | 100% of 6,630 |
| FACEIT 4, sprays, 4x | 93 of 93 (100%) | 71 of 71 | 210 of 210 (100%) | 100% of 1,975 |
| FURIA vs NaVi, Nuke overtime, sprays, 4x | 66 of 66 (100%) | 55 of 55 | 210 of 210 (100%) | 100% of 1,967 |

Every check passes on every segment. Speed, keys, ground and weapon on the exact tick throughout, but for 2 of ~6,250 ticks on three pro segments where the panel's speed came from positions (also in earlier runs). In all: 1,209 of 1,209 watched shots found, 1,015 of 1,015 verdicts right, 5,597 of 5,601 tally shots found. "Was" figures: this build before finding 31 (Nuke, Ancient), else the build before this session.

- **Shots split from one update** (finding 29), all on the reference's tick: 4 earlier shots of the watched player on Nuke at 4x (a burst's first among them), 2 background ones on FACEIT 3, and the earlier runs' MAC-10 and M4A4 shots.
- **The 3 tally misses at 4x** are all a shot on the update its shooter died in.
- **Two watched shots on MM_4 at 4x went a tick early** (AK-47, 2 of 227). Both verdicts unknown, so nothing misjudged; cause unknown.
- **The first-shot check reads each row at the tick it shows**, like the other checks. On Nuke at 4x a frame in a 5-tick state stall read a burst short by its demo tick, while the panel was right for the state on screen (1 of 1,969 ticks, the runs' only failure).

**The game's own inaccuracy, 4 Nov 2026** (measurement spec G2, finding 32). This compares the HUD's rule with what the game computed per shot, not with the demo.
- [`tools/g2/run_server.ps1`](../tools/g2/run_server.ps1) runs the test copy as a dedicated server on 127.0.0.1, 16 easy bots, casual, Dust II. GOTV records a demo while `weapon_accuracy_logging` prints every shot's time, inaccuracy, spread, speed and ground state.
- That convar is hidden in release builds, and a dedicated server drops its registration. [`tools/g2/shim`](../tools/g2/shim/g2shim.cpp) is a stand-in `server.dll` (installed like the plugin, removed after) that clears the hiding flags on every convar as it registers.
- [`tools/g2/match`](../tools/g2/match/main.go) (demoinfocs) lists the demo's state at each shot; [`tools/g2/analyze.py`](../tools/g2/analyze.py) joins the two by shot time.
- [`sweep.ps1`](../tools/g2/sweep.ps1) gives every bot one weapon and caps speed with `sv_maxspeed` at set fractions of its max, so bots at the cap fire at exactly that fraction.
- Each run restored `gameinfo.gi` to the baseline hash and left the Steam account's CS2 config unchanged. Output in `m4/g2`.

| Runs | Logged shots | Joined to the demo |
| --- | --- | --- |
| Free play, 8 min | 1,228 | 1,066 |
| Pistol rounds, cap 69 to 80 u/s | 1,234 | 1,146 |
| AK-47 and M4A4, cap 0.330 to 0.348 of max | 398 | 394 |
| AK-47 and M4A4, cap 0.33995 to 0.3401 of max | 130 | 130 |

Not joined: 20 shots with no demo row, 234 sharing their time with another player's shot. Of 2,736 joined:

- **The speed is the shot tick's.** The logged speed is the demo's horizontal `m_vecVelocity` on the shot's tick within 0.0205 u/s, 2,736 of 2,736, including 264 shots where the tick before had another speed (96 fired between ticks): none took the previous tick's speed or one between. The HUD judges by this speed and tick.
- **The threshold is 0.34 of the weapon's max speed** for its mode, not of `sv_maxspeed`. On the ground, not walking: 283 shots from 0.30 to just under 0.34 had no movement term; all 147 more than 0.001 u/s over had one. Exactly at 0.34 (17 shots): 3 had a small one (up to 0.0027), 14 none: float rounding.
- **No margin above it.** 0.0022 u/s over 0.34 cost an M4A4 0.0087 of inaccuracy, over twice its standing value. Running, the term rises with about the 0.3 power of (fraction − 0.34) / 0.61; shift-walking, a straight line (45 and 21 shots, 4 weapons: rough shape only).
- **The HUD's rule agrees on 2,712 of 2,736.** The 23 it calls accurate and the game doesn't are all 0.3400–0.3410 of max, inside the slack of 0.002 of max (finding 10); none of the 1,066 free-play shots fell there, the sweeps put them there. With the slack at 0.05 u/s (finding 32), 18 are left, each ≤0.011 u/s over, within the demo's resolution; every shot at 0.3405 and 0.3410 now reads moving. The remaining one is the test's own limit: a P250 walking at 0.40 of max whose small movement term was hidden by the penalty recovering within the tick; the HUD rightly called it moving.
- **Strafing and turning inaccuracy are off** on a default server (`sv_strafing_inaccuracy_enabled`, `sv_turning_inaccuracy_enabled` false), so speed and the weapon's penalty are all there is.
- **Not covered here:** crouch-walking (bots don't; no `bot_crouch`), scoped shots, air shots beyond "not accurate" (40, all in the air in the demo too). Covered by the next run.

**Crouch-walking, scoped and in the air, 4 Nov 2026** (finding 33). Same server, no bots, the test copy as a client, played by a script holding keys and clicking with set timing (`m4/g2/client1`).
- Every gun but the R8 and USP-S (the server gave a P2000) crouch-walked forward and back, 3 shots each way after 1.4 s, plus a crouched standing shot; the AK-47 also sideways, diagonally and with walk held. AWP scoped: crouched, crouch-walking, shift-walking. AK-47 jumped standing and running, firing 0.05 to 0.85 s after the jump. `mp_swapteams` changed the gun between weapons (a round survivor keeps theirs). 440 shots, all joined.
- The client saved its convars into the Steam account's `cs2_machine_convars.vcfg` 30 s in, including `engine_no_focus_sleep 0` and developer convars the shim unhid. The file was restored byte for byte from a pre-run copy.

Results:
- **Crouch-walking is accurate only when the game's speed doesn't round over the threshold.** Full crouch speed is 0.34 of max, the threshold too. On 278 full-speed, fully ducked shots, a shot had a movement term exactly when its logged float speed was above `0.34f × max`: 208 of 208 one float step above (up to 0.000008 u/s), 0 of 70 exactly at it. The side depends on the gun (AK-47 at 73.100006 against 73.099998; M4A4 exactly 76.5) and sometimes direction. Of 32 guns, 16 always over (AK-47, Galil AR, FAMAS, SG 553, M4A1-S, SCAR-20, G3SG1, MP9, PP-Bizon, XM1014, MAG-7, Sawed-Off, Glock-18, P250, Tec-9, Dual Berettas), 14 always at (M4A4, AUG, SSG 08, MAC-10, MP5-SD, UMP-45, P90, Nova, M249, Negev, P2000, Five-SeveN, CZ75-Auto, Desert Eagle), AWP (scoped and not) and MP7 both. Over, the term is large: +0.0027 for an AK-47, 56% over its crouched value.
- **The demo can't tell which.** Its speed for those shots was up to 0.018 u/s off the game's, both ways, so 81.599998 and 81.600006 look the same. The 0.05 u/s slack called all accurate: wrong on 208 of 278. Now all 278 read borderline (AT LIMIT, "may be inaccurate"), never accurate (finding 33).
- **Scoped, the threshold is 0.34 of the scoped max.** AWP scoped (100 u/s): crouch-walking at 34.000000, no term; at 34.000004, 0.0043 against 0.0015 crouched; shift-walking at 52, +0.10.
- **In the air, never accurate, as the HUD says.** `m_fAccuracyPenalty` holds the jump's inaccuracy (0.147 for an AK-47, against 0.0064 standing), plus a term from vertical and horizontal speed: +0.012 near the top of a standing jump, +0.09 falling fast, +0.24 jumping at full speed. A crouch-jump near its top had no extra term but still the 0.147.
- **Just after landing, standing still isn't accurate either.** Two standing shots after a jump had 0.148 and 0.086, 23 and 13 times the standing value: the jump's penalty still recovering. The HUD (speed and ground only) calls them accurate. The demo has the penalty (`m_fAccuracyPenalty`, equal to the logged inaccuracy on both).

**Still to do:** T10, which no corpus demo covers (finding 9).

## Findings

1. **Keys ran 4 ticks ahead of the speed. Fixed.**
   - **Cause:** the game decodes user commands a few ticks before showing the snapshot they produced, and the HUD showed the latest decoded keys: on a counter-strafe the new key showed ~60 ms before the speed reacted.
   - **Fix:** [`hud_keys.cpp`](../plugin/cs2-server-plugin/hud_keys.cpp) keeps each command by its `server_tick_executed`. The HUD shows the keys of the tick on screen, read from the latest simulation time among players TrueView doesn't re-simulate.
2. **After some seeks, keys stayed unknown for minutes. Fixed.**
   - **Cause:** the HUD cleared the key decoder on every demo tick jump. A seek jumps several times, the last after the full commands of the landing snapshot were decoded; the clear discarded them and only deltas followed. 2 of 11 segments.
   - **Fix:** command numbers run without gaps (99.999% step by 1). A delta that doesn't follow its predecessor marks keys unknown until a full command arrives. Seeks need no special handling.
3. **The demo tick runs 2 ticks ahead of the server tick on these demos.** On 5–8% of frames the values shown belong to the tick before or after; every case matched the neighbouring tick, so values are right and only the label is off.
4. **TrueView re-simulates only the spectated player, up to 3 ticks ahead on HLTV demos.** It shows in their simulation time, so the HUD takes the displayed tick from the other players. Networked speed unaffected; the weapon was (finding 8).
5. **`spec_player` takes a number (controller entity index), not a name.** A player dead at the seek isn't switched to. Run with the seek, it did nothing (finding 27).
6. **A paused match gives no movement to line up,** so the log counts as "no data". Two first-run segments landed in a pause and at the map's end. Same for a seek into a timeout, or the freeze time after the last round, which lasts until recording stops (over 12,000 ticks on Nuke).
7. **`startmovie` wrote frames into the plugin folder, which the launcher deletes. Fixed.**
   - **Cause:** under the launcher the folder is `game/csgo/cs_demo_ui/movie/`, first in CS2's search path, removed when CS2 closes.
   - **Fix:** the launcher moves recordings to `Videos\cs-demo-ui`, or `recordings` in `hud-launcher.ini`, before removing the folder.
   - **If the move fails,** the folder stays, without `server.dll` and the `gameinfo.gi` line, and the next start retries.
8. **On two FACEIT demos the panel showed the next weapon for one frame, up to 8 ticks early. Fixed.**
   - **Cause:** TrueView re-simulates the spectated player from their commands at frame start, where a weapon switch can show before the demo has it; the frame's network update then restores the demo's weapon before drawing. The HUD read the weapon at frame start, in between: a one-frame flick, sometimes a switch the demo never has.
   - **Scale:** HLTV demos 2–3 ticks early, inside tolerance. faceit2 and faceit5 5–8 ticks, 0.1–0.3% of ticks failing the weapon check. With `cl_demo_predict 0`, faceit2 passed.
   - **Fix:** [`hud_state.cpp`](../plugin/cs2-server-plugin/hud_state.cpp) notes the spectated player's active weapon right after each network update (`FRAME_NET_UPDATE_POSTDATAUPDATE_END`) and shows that. A test build logging the weapon at every frame stage on a faceit2 segment, TrueView on: read there, it matched the reference on every tick.
9. **Every corpus demo has an entity update (`CSVCMsg_PacketEntities`) on every tick** (HLTV, matchmaking, FACEIT, all 64-tick), so none tests T10. That needs a 128-tick demo or a lower `tv_snapshotrate`.
10. **Crouch-walking moves at exactly the accuracy threshold, and the panel called it moving. Fixed.**
    - **Cause:** crouch-walking speed is 34% of max, the threshold's fraction (logs: AK-47, M4A4, M4A1-S, Desert Eagle, scoped AWP; 76.5 u/s with a 225 u/s rifle). The networked speed rounds to 76.495–76.508 there, so it flipped above and below each tick, the bar flicked green/amber, and a crouch-walking burst on matchmaking Mirage was judged "moving".
    - **Fix:** speeds up to 0.2% of max above the threshold (0.45 u/s at 225) count as accurate, in the zones, shot verdict and comparison alike (`kHudThresholdSlackFraction` in [`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)), on the assumption that movement inaccuracy only starts growing at the threshold. *Corrected 4 Nov 2026: it jumps, not grows (finding 32). The slack is now 0.05 u/s (`kHudThresholdSlack`), the demo's precision.*
11. **The reference parser sometimes reads two ticks in one frame** and has no row for the first. Shot checks don't require a reference row on the HUD's tick, since the partner shot is a tick away.
12. **A bigger panel frame crashed the game. Fixed.**
    - **Cause:** a flag on each of the graph's 128 samples grew `HudPanelFrame` from 3.9 to 4.9 KB. With link-time code generation, MSVC 14.51 put the static `publishedFrame` in read-only `.rdata` (holding its defaults), though the game thread copies every frame into it: access violation in `memcpy` on the first copy, both runs. The 3.9 KB frame had been in `.data`.
    - **Fix:** the two frames handed between threads are on the heap ([`hud_panel.cpp`](../plugin/cs2-server-plugin/hud_panel.cpp)). A scan of the DLL's disassembly finds no other copy into a read-only section.
13. **The shot row's timing was a tick off on every burst. Fixed.**
    - **Cause:** above 64 fps the game draws some ticks twice. A shot showing on a tick's second frame belongs to the next tick (that network update also brought the next tick's speed, and the reference has it there). The CSV log already moved such shots to the next row ("shots found" was exact); the shot tracker took the tick on screen, so "stopped N ms before" read a tick short and "too early" a tick long (18 of 18 bursts).
    - **Fix:** [`hud_state.cpp`](../plugin/cs2-server-plugin/hud_state.cpp) holds such shots for the next tick, as the log does. 15 of 15 on the exact tick.
14. **The line under the word didn't always add up with the numbers shown. Fixed.** It subtracted exact speeds and truncated, so 156.1 against 73.1 could read "82 over limit" next to 156 and "limit 73". It now subtracts the numbers as shown.
15. **The reference counted clicks on an empty magazine as shots. Fixed in the reference.** An AWP "fired" at 74710, 93 ticks after its fifth shot, then 14 ticks apart (an AWP needs ~93): empty-magazine clicks. The server sends `weapon_fire` and `m_fLastShotTime` moves, so both reference sources had them; the HUD's magazine doesn't move, so it rightly had none. 22 in MM_1, 21 of them one player's (finding 40). The reference marks them `dry`; the comparison leaves them out.
16. **Other players' shots were a tick early. Fixed.** Read at the network update, they took its demo tick, one before the tick the update brings (96 of 96 in the first run); the shot row's were on the reference's tick (finding 13's cause). They now take the next frame's tick and wait on a frame repeating its tick, like the shot row's: 90 of 90 exact.
17. **A shot on a weapon-switch tick was lost, and sniper shots were judged unscoped. Fixed.** An AK-47 shot with a switch to a grenade on the same tick: the put-away weapon's magazine went down, but the HUD follows only the active weapon's, and the tick's limit was the grenade's (none). AWPs and scouts drop the scope on the tick they fire, so that tick's limit is unscoped, twice the scoped: a scoped AWP shot at 50 u/s read accurate. Now the put-away weapon is read once more on a switch, and every shot is judged by the limit of the tick before (the one it was fired with), for the shot row, the tally and both sides of the comparison.
18. **Shots on a frame that repeated its tick twice were lost. Fixed.** Finding 13's fix held shots for the next tick but dropped them if the next frame repeated the tick again. Rare at 110–140 fps; at 165 fps (2–3 frames a tick) 11 of 55 shots went missing (every other shot of a spray). Now held until the tick moves on.
19. **A run's `+fps_max 40` capped the main install. Fixed in the test bench.** CS2 saves `fps_max` in the Steam account's `cs2_machine_convars.vcfg`, shared with the main install, so the test copy then ran at 64 fps and the main game would have been capped. Restored to 400 (value in the 3 Nov copy). The test bench now saves and restores `fps_max` along with `engine_no_focus_sleep`.
20. **With TrueView, the spectated player's shots were counted up to 3 times on a pro demo. Fixed.** FURIA vs NaVi, Cache: 36 shots on the shot row for 12 fired, first-shot count 97%, one verdict in 10 wrong; FACEIT and matchmaking clean. The demo is clean (the reference read magazine and `m_fLastShotTime` every tick of the spray: one drop per shot). In game, the state of the spectated player and dead players' pawns, weapon included, goes back and forth by up to 3 ticks between network updates and frames: shot, pre-shot state, shot again; the magazine went down, up (read as a reload ending in a shot), down. `cl_demo_predict 0` passed every check, proving TrueView the cause. Now:
    - **Each shot counts once:** the detector keeps each weapon's newest counted last shot time; older readings are skipped, and a drop without a newer time isn't a new shot.
    - **On its own tick:** the newest reading of the weapon without the shot, plus one (not before the last shot time's tick, for fast playback); *since replaced by the last shot time rounded up (finding 22)*. It waits for the frame whose tick on screen (living players' time, as for keys) reaches it, judged by that frame's speed.
    - **The state history** skips readings a few ticks back instead of restarting, and skipped ticks are judged on the tick on screen: readings had jumped ahead 1,310 times in 100 s, leaving every burst's timing out.
21. **With TrueView on that demo, jumps and landings showed 2 ticks early. Fixed.** Same cause: the panel took the newest network update's ground state, up to 3 ticks ahead of the tick on screen. 50 ticks wrong in 100 s; none with TrueView off or on FACEIT and matchmaking. The ground check missed it by skipping 2 ticks either side of every jump and landing; it now allows a tick, like the other checks, with a 99.9% target (clean runs 100%). The fix uses the networked velocity, which doesn't run ahead: never vertical on the ground (2.2 million ticks), vertical in the air on every tick but a jump's or fall's first. So while the state goes back and forth, vertical speed means air and none means ground. A jump's first tick shows on the ground, 1 tick late (2 in 100 s). Otherwise the ground state as read is kept: it's exact, including the landing tick, where velocity still shows the fall.
22. **Every shot fired within a tick got the tick before. Fixed.** The tick came from the whole part of `m_fLastShotTime`, but a shot partway through a tick shows from that tick's state on. At 1x the per-tick readings corrected it (newest reading without the shot, plus one). At 4x readings are 2–8 ticks apart: 60 of 99 shots on MM_1 judged on the tick before. With TrueView at 1x the readings misled the other way: the pawn's time can run a tick ahead of its weapon, putting 3 of molodoy's 18 shots on Cache a tick late. Now: last shot time rounded up, with a float-step margin (≥0.01 ticks). Times on a tick come out within 0.003 ticks; real fractions were ≥0.013 in, over 1,621 shots. Offline: 343 of 343 watched shots on the reference's tick (15 logs, MM, FACEIT, 5 pro maps, 1x and 4x, TrueView on and off); the HUD then got 278. A time on a tick (3% of shots) is ambiguous: 95 of 101 were that tick's, 6 the next's, all 6 on matchmaking (two players fired at 671.375 s on MM_3, one on each tick). For those only, a reading of that tick without the shot moves it to the next, except while TrueView runs the watched player ahead; readings no longer move other shots. Unit tests: the old rule fails 7 of the new checks. *Corrected 4 Nov 2026: the margin was wrong (finding 31); only a time exactly on a tick is ambiguous, a float step above is the next tick.*
23. **After a seek at fast playback, the round read "partial" to its end. Fixed.** The game showed 70351–70353, stepped back to 70349, fast-forwarded, played on from 70354, all in freeze time. The tally took 70349, the earliest freeze tick seen, as round start, but it was a stretch of its own the later watching never reached. Now any freeze tick the watching since reaches is the start. MM_1 at 4x: first shots 39% (every row "partial") → 100%.
24. **A shot on the network update where the camera switched to the shooter was lost. Fixed.** The shot row's detector takes a new pawn's first reading as baseline, and the background reader had just dropped that player. MM_1 at 4x: camera from a dead player to one firing a USP; first-shot count a burst short for the rest of the round (99.09%). Now every pawn, spectated too, is followed in the background; its shots are kept only on that first update. A player the camera leaves continues from an unbroken baseline.
25. **At 4x, an update spanning more than 8 ticks lost its shots. Fixed.** The magazine reader treated a forward step over 8 ticks as a seek. At 4x the tick on screen steps 9–26 ticks 10–21 times in 100 s, while the tally counts frames up to 32 ticks apart as watched. Cache at 4x: two M4 shots of a burst in one update missing. The reader now follows up to 32 ticks, like the HUD's seek rule (`kHudMaxTickJump`), allowing one more shot per 4 ticks than the previous 5 per update; the fastest guns fire every 4.5 ticks.
26. **The comparison lined a fast-playback log up by its demo tick. Fixed.** At 4x the state shown trails or leads the demo's counter by 1–3 ticks frame by frame. Every networked speed matched the reference at its own `keys_tick`, only 93% at its demo tick, so "same tick" figures measured the drift and hid finding 22. Rows are now lined up by the tick they show (see "How it works"). Tally and round counter keep the demo's counter with their own offset: -1 at 4x, against the speed's -2. Old 4x log, same tick: speed 93.3% → 100%, keys 99.7% → 100%, ground 99.94% → 100%, tally 14% → 84%; shots stayed at 39% (finding 22). The spike check now counts only speeds the reference doesn't have within a tick: a landing from a fall was 410 u/s on both sides.
27. **`spec_player` ran before the seek landed, so the camera stayed on the default player. Fixed in the test tooling.** Test commands are queued together at the demo's start. In all 9 pro segments of the first runs the camera started on the default player (controller 4); the requested player got 0–27% of rows, only after a death moved the camera. Results hold for whoever was watched (the comparison uses the log's player). `validate.ps1` now runs `spec_player` 16 ticks after the seek from an actions file the plugin plays (`sequences.cpp`), next to a hard link of the demo so the original never gets one. Since then the camera followed the requested player on 6,238 of 6,250 rows; the rest came before the switch.
28. **Other players' shots could be filed a tick late. Fixed.** At the update a player's state can be a tick behind the others' (1 shot in 134 on Cache at 1x), and the tally filed the shot under the next frame's tick. Its verdict was right (read on the shot's own tick). A shot now goes under the frame's tick minus how far its own tick is behind the newest non-spectated player's, as for the shot row. *Superseded the same day by finding 30: the frame's own lead still moved at 4x.*
29. **Several shots in one network update went on the newest one's tick. Fixed.** At fast playback one update can bring several shots of a spray, and the weapon keeps only the newest `m_fLastShotTime`: 2 shots in ~1,100 at 4x, 4–6 ticks late (a MAC-10 on MM_1, an M4A4 on Cache).
    - **Fire interval:** read at runtime as the next attack time (`m_nNextPrimaryAttackTick` and its ratio) minus the last shot time. In the demos that gives each gun's interval exactly, on the 0.5 ms grid all sit on (AK-47 0.100 s, M4A4 0.090, MAC-10 0.075, Glock 0.150, AWP 1.455; 2,885 shots on MM_1). No shot comes sooner than an interval after the previous.
    - **Bounds:** an earlier shot is at most one interval per later shot before the newest, and at least one interval per shot after the last one counted before the update. In a spray the bounds meet: exact. Fire held from the earliest possible tick through the newest shot is a spray too (an automatic fires as soon as it can; a semi-automatic can't fire twice with the key held). For the oldest shot, a single fire-key press, or the tick the gun became ready with fire held, settles it. Otherwise the shot keeps its possible ticks, with the verdict all of them give, else unknown.
    - **Left out:** burst fire (FAMAS, Glock) and the R8: their next attack doesn't follow their shots.
    - **Checked:** in game both earlier shots landed on the reference's tick (MAC-10 at 1386.175 s, judged on its own tick; M4A4 at 1707.4327 s), as did every split shot in the later runs. Unit tests cover both real cases and the edge cases.
30. **The first-shot tally filed shots by each frame's own lead. Fixed.** A shot went under its frame's demo tick less that frame's lag behind the tick shown. At 4x that lag varies by 1–3 ticks on 25–40% of frames, so 4–7% of tally shots were a tick or more off (same tick 93–96%). Now each shot goes on its own tick less a steady lead: the most common difference between tick shown and demo tick, one sample per demo tick (its first frame), since the last seek or speed change. Rejected tries: the mode of the last 64 frames slid during a 4x state stall (a spray filed 1–3 ticks late, Cache tally same tick 48%); counting every frame included tick-repeating frames, which already show the next tick's state with a lead one higher, about half the frames at 165 fps (Cache 1x, 62%). Offline on the four logs: one offset for every shot but the 7 on a tick. In game: tally same tick 100% at 1x (Cache 134 of 134, MM_3 156 of 156), 99.8% at 4x (MM_1 629 of 630, Cache 530 of 530 found), every miss explained. The 4x lead is one less than 1x (Cache 44436 against 44437), so it restarts on a speed change.
31. **A shot one float step after a tick went on the tick before. Fixed.** Finding 22's margin treated a time within a float step of a tick as on it. Late in a long match a step is 1/32 of a tick: Nuke into overtime (shot times ~4,500 s) put 6 of 66 watched shots a tick early at 1x, Ancient 1 of 45 at 3,072 s. Exact `m_fLastShotTime` of every gun shot in 9 demos (28,784; MM, FACEIT, pro) against the tick it first shows on: a step above a tick is the next tick 110 of 110, a step below is that tick 114 of 114, within a tick it's the time rounded up on 22,027 of 22,032 (the other 5, on MM_5, reached the demo 1–5 ticks late). Only a time exactly on a tick is ambiguous: that tick 787 times, the next 77. The rule is now the time rounded up, exact since the tick interval is a power of two; the reading without the shot settles only a time exactly on a tick. Earlier figures came from times logged to 4 decimals, too coarse for a float step.
32. **The game confirms the 0.34, and the HUD's slack above it was too wide. Fixed.** From the game's log of 2,736 shots (Results, "The game's own inaccuracy"). Moving costs accuracy above exactly 0.34 of max speed, judged by the shot tick's horizontal speed, as the HUD does, and at once: 0.0022 u/s over, an M4A4 shot was over twice as inaccurate as standing. The old slack, 0.002 of max (0.43 u/s for an AK-47, added so crouch-walking at exactly 0.34 reads accurate), called shots up to 0.342 accurate: 23 sweep shots the game made 2–6 times less accurate. The slack only needs to cover how far the HUD's speed can be from the game's: the demo's `m_vecVelocity` was within 0.0205 u/s (2,736 shots), and the networked `m_vecServerVelocity` the HUD reads within 0.03 u/s of `m_vecVelocity` at 40–120 u/s on steady ticks of two pro segments (205 ticks): about 0.05 u/s, a ninth of the old slack. (The bot demos have no `m_vecServerVelocity`, so the HUD wasn't played on them.) The slack is now 0.05 u/s over the threshold, in the HUD (`kHudThresholdSlack` in [`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)) and the comparison. Against the game's log 18 shots are still called accurate, each ≤0.011 u/s over (was 23, up to 0.23 u/s over). On the saved logs of the last 19 corpus segments the new rule changes 36 of 148,848 ticks (0.02%, "at the limit" ticks inside the old band) and none of 1,016 shot verdicts or 4,777 tally verdicts. In game with the new build, MM_5's pistol round (most such ticks) passes every check: panel text 6,085 of 6,085, threshold 100% of 3,859, shot verdicts 39 of 39 (`m4/slack`).
33. **Crouch-walking at full crouch speed is inaccurate on half the guns, and the demo can't show which shots. Fixed: borderline.** From the game's log of 278 crouch-walking shots (Results, "Crouch-walking, scoped and in the air"). Full crouch speed is the threshold, 0.34 of max, give or take float rounding, and the game penalises one float step over (0.000008 u/s) as fully as finding 32 says. 16 of 32 guns always land a step over, 14 never, 2 depend on direction. The demo's speed is 0.018 u/s coarse, so the HUD can't see the step; its 0.05 u/s slack called every such shot accurate, wrong on 208 of 278. *Corrected 5 Nov 2026: the per-gun split is this run's; in matches it doesn't hold (the M4A4 was penalised on 123 of 147 such shots, finding 40).*
    - **Now:** a speed within the slack of the threshold either way is borderline (`HudSpeedAccuracyFor` in [`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)): the word reads AT LIMIT in yellow with "may be inaccurate", a shot gets verdict AT LIMIT with no timing, the graph marks it with a yellow "=", and the first-shot count leaves it out like an unknown. `compare_reference.py` has the same three states.
    - **Against every G2 run's log** (3,176 shots): no shot the game penalised is called accurate (226 before: these 208 plus 18 in the sweeps); 310 read borderline, of which the game penalised 226 and not 84. A per-gun answer from this run's table would do better on 30 of 32 guns, but rests on one run and float rounding a game update can move.
    - **In game** (`m4/borderline`), the three saved segments with the most ticks in the band pass every check: Mirage 112247 p7, FACEIT 3 21563 p1, MM_1 45084 p7, 1x; panel text 21,637 of 21,637 ticks, shot verdicts 141 of 141, first shots 11,356 of 11,356 ticks. AT LIMIT on 238 ticks; 24 shots borderline, all later shots of three crouch-walking AK-47 sprays (73.084–73.114 against 73.1). Their bursts' first shots were accurate or moving, so the shot row's AT LIMIT was seen only in unit tests and the preview.
34. **Standing still just after landing isn't accurate. Open.** The jump's inaccuracy stays in `m_fAccuracyPenalty` after landing and recovers over about a second: an AK-47 standing still on the ground shot at 23 and 13 times its standing inaccuracy. The HUD judges speed and ground only and calls these accurate. The demo has the penalty, equal to the game's logged inaccuracy on both shots, so the whole-shot verdict (measurement spec G6) can use it.
35. **The graph's key lanes ran a tick early on 7% of ticks. Fixed.** The graph kept each tick's last frame; at 135 fps and up a later frame can already hold the next tick's keys and weapon, never its speed. FURIA vs NaVi (Ancient): graph keys matched the demo on 1,638 of 1,760 ticks, the per-tick log (each tick's first frame, used by these checks) 1,821 of 1,821. The graph now keeps the first frame. Found comparing the seek-rebuilt graph ([history.md](history.md)) with the watched one; after the fix they agree on every key.
36. **The graph after a seek is the one watching leaves. New, 5 Nov 2026.** A seek or player switch used to start the graph empty; it's now rebuilt from what was watched in the last 32 s and from a history file the launcher writes while CS2 starts ([history.md](history.md)). From what was watched: matched the screen bit for bit on 2,422 of 2,422 ticks. From the file: matched a straight-through run on 4,433 of 4,480 ticks, 2,548 of 2,560 at 4x, 638 of 640 through the launcher. Every other tick is a weapon switch (watching takes the new weapon a tick early, finding 8) or a frame the watching run dropped. Shot markers and shot row matched on every rebuild; every rebuilt speed agrees with the reference.
37. **A hit's slowdown read as the player's own stop. New, 5 Nov 2026: hit marks and "tagged".** A tester filmed a shot called "stopped 219 ms before" right after an enemy hit cut his speed.
    - **Mechanism:** CS2 slows a hit player through the pawn's `m_flVelocityModifier`: the hit sets it to 0.2–0.9, speed is capped at that fraction of the weapon's max, and it recovers 0.00625 a tick.
    - **Corpus** (17 demos, every player; `tools/measure_hits.py`, `validation/hits.json`, from `tools/reference -hurts`): every one of 6,441 drops of the modifier came 0 to 2 ticks after a `player_hurt` for that player (2 ticks 5,832 times, 1 tick 600, same tick 9), none without one. Where the new cap was under the prior speed, speed was cut on the drop's own tick in 2,640 of 2,642 hits; on the ground speed stayed ≤ modifier × max on 232,730 of 232,732 ticks with the modifier below 1 (15 demos; the two G2 demos have no networked velocity). The 2 exceptions are hits within a tick: speed fell 149 and 156 u/s on the drop's tick and the last 2–22 u/s on the next. Non-fatal bullet hits: 5,646 dropped it, 35 didn't (player died within 3 ticks), 43 didn't (modifier already lower), 1 unexplained. Fire (946), falls (57) and the bomb (29) never drop it; HE, knife, smoke and flash impacts do.
    - **HUD:** the damage (`m_iHealth`, `m_flTimeOfLastInjury`, the event) is 2 ticks before the cut, so the HUD marks the modifier's drop ([`hud_hits.h`](../plugin/cs2-server-plugin/hud_hits.h)): a pink drop with an impact mark on the graph, and an accurate shot whose accurate stretch began on a hit's tick says "tagged N ms before" (6.6% of accurate first shots in the corpus: matchmaking 6.6%, FACEIT 6.3%, pro 6.9%; bursts by the gun's recovery, finding 39). The history file carries the flag (version 2), so a seek keeps the marks.
    - **First in-game run: 80 false hits on a pro demo.** Read at frame start, the modifier was a tick off on 1% of ticks (TrueView), so the HUD reads it at the network update. Even there, on FURIA vs NaVi TrueView hands over a state 2–3 ticks ahead every few ticks, then the real one, and tick to tick each step back read as a drop: "hits real" 13 of 93. Every reading lies on the recovery line of its own state tick, so a hit is now a reading below the line through the newest reading and below the reading of the state before it (some hits hold the modifier still for a few ticks, MM_1 100986, which isn't a new cut). Unit tests replay that run's readings.
    - **In game with the fix** (`m4/hits`, 5 segments of FURIA vs NaVi Ancient and MM_2, one at 0.25x, DLL `DFD30D89`): hits real, hits found and hit cause 22 of 22, each on its tick; hit stop ("tagged" exactly when the reference's accurate stretch starts on a drop) 10 of 10; timing text 15 of 15; every earlier check passes but glide (finding 38). After a seek forward past three more hits, the graph rebuilt from the history file had hits on the reference's 4 ticks only, and the shot row still said "tagged".
38. **In slow motion the word reads IN AIR a fraction of a tick early. Open.** At 0.25x a tick gets ~13 frames, and later ones can already hold the next tick's ground state (the network update arrived; HudSpeedHistory keeps each tick's first frame for the same reason). The per-tick log is right (ground 944 of 944, same tick), but the glide check judges every frame: 59 of 10,812 frames on 8 ticks, each a jump, landing or death, read the next tick's ground state while the speed still glided. First seen at MM_2 0.25x, 5 Nov 2026 (the first slow-motion run with a jump); unrelated to the hit marks, which take such a frame's hit to the next tick.
39. **A burst's "first shot" often came before the gun had recovered. New, 5 Nov 2026: bursts by the gun's recovery (G6).** The HUD, the tally and the shot report started a new burst after 250 ms without a shot. An AK-47 tap takes 0.37 s to recover, a Desert Eagle's 0.81 s, so a follow-up tap read as a fresh first shot: of the bursts the 250 ms rule started after a shot of the same gun, 21% came before the gun had recovered (1,187 of 5,564; 38,197 shots, 15 demos).
    - **Mechanism, from the demos' own firing penalty** (`m_fAccuracyPenalty`, `m_flRecoilIndex` and the pawn's `m_fFlags` at full precision, every player and tick of the 15 corpus demos, against the weapon data the HUD's table is generated from): after a shot the penalty falls towards the stance's inaccuracy by a factor of 10 every recovery time, the median of 631,728 decaying ticks exactly 1.0000 of `m_flRecoveryTimeStand`/`Crouch`. The time is the tick's own `FL_DUCKING` stance's (of the ticks the stance changed on, 4,358 decayed at that rate and 3 at the tick before's; on the ground 631,134 of 631,836 decaying ticks to 0.5%), moved to the final time (`m_flRecoveryTime*Final`) between the transition bullets by the recoil index of the tick before, rounded down (99.9% of ticks to 0.5% on the Glock, Five-SeveN, AK-47 and M4A1-S; unrounded, 49 to 89%). The recoil index goes up by 1 a shot and, a tick after the gun could fire again, falls to a hundredth a second (2 ln 10 a second exactly on all 26 guns seen). In the air the penalty holds at the jump's and takes the landing's on landing (finding 34): not firing recovery, so the clock counts air ticks as ground ones.
    - **Rule** ([`hud_recovery.h`](../plugin/cs2-server-plugin/hud_recovery.h)): a shot starts a burst once the ticks since the one before, each a share of that tick's recovery time, add up to one, i.e. the shot before's penalty is down to a tenth. The recoil index is worked out from the shots; against the demo's own index, 99.94% of the 38,197 shots got the same call (standing times only, 99.66%; the plain standing time, 98.80%; 250 ms, 96.53%). An AK-47 tap recovers in 24 ticks, 20 crouched, 30 after ten shots; a Desert Eagle in 52; a Negev after a long spray in 7. A gun not in the table keeps the 250 ms rule.
    - **Effect** (shot report, 15 demos): 9,623 bursts where the 250 ms rule made 10,664. 1,167 merged into the burst before them, 876 of them accurate (AK-47 314, Desert Eagle 255, USP-S 241): taps fired before the gun recovered. 126 split, 101 of them Glock (0.2 s). First-shot accuracy 64.5% (250 ms: 66.0%): matchmaking 63.3% (64.6%), FACEIT 67.3% (69.0%), pro 63.3% (64.8%). "Tagged" stays 6.6% (finding 37).
    - **HUD:** the stance is read at the network update like the ground state, for every player; the history file carries it (version 4). Each shot of the first-shot tally carries whether it starts a burst, from a clock per player; one after a seek or a switch of player has no shot before it on that clock and falls back to the kept shot before, more than the gun's longest recovery back. A shot on the tick the player switches away (to a knife or grenade) is the gun's, as for its limit: without that, 15 bursts split mid-spray. Against the shot report, the history file's shot index (C++) has the same 9,615 bursts on the same ticks with the same verdicts (8 report-only are one player's empty-magazine AWP clicks, which the HUD doesn't count). The kept bursts for the graph's hover went from 40 to 128 (a Negev can start one every 6 ticks); no store into the DLL's read-only data (the scan of finding 12).
    - **In game** (`m4/recovery`, test copy 1.41.9.5, DLL `6B571ACC`, one round each from its freeze time): FURIA vs NaVi Cache round 1 (KSCERATO, Dual Berettas, often crouched: 21 shots in 5 bursts, the 250 ms rule 17), FACEIT 2 round 15 (an AK-47 spray of 32 shots in 2 bursts, the 250 ms rule 21) and FURIA vs NaVi Nuke round 1 (FalleN's Glock: 30 shots in 19 bursts, the 250 ms rule 15). The first-shot and timing checks judge the reference by the same rule from its own stance and guns (`compare_reference.py`). Every check passes on all three: first shots 100% of 4,531, 3,844 and 4,819 ticks; shot timing and timing text 7, 2 and 16 of 7, 2 and 16; tally found, real, verdict and speed 100% (536 shots of every player). `m_fFlags` read ("HUD fields: all read").
40. **Every demo carries the game's own record of each shot. New, 5 Nov 2026.** The server sends a `CMsgTEFireBullets` temp entity per trigger pull: the shot's inaccuracy, spread, recoil index, seed and angles. Matchmaking demos (Valve's servers) also carry its `Extra` (the aim punch at the shot, the sub-tick attack time, and the inaccuracy split into its movement and air terms) and every hit's true bullet direction (`bullet_damage`, `CMsgPlayerBulletHit`). FACEIT, HLTV and our local GOTV demos have the record without `Extra`. Its `player_inair` and `player_scoped` are 0 on every record (48,850 in the corpus, 3,631 local), so they mean nothing.
    - **They are the game's own values.** The local-server runs of G2 printed the game's per-shot log while GOTV recorded: joined by seed, 3,512 of 3,512 records equal the console at its 6-decimal print. (Airborne lines print no ground word after the seed; the other 119 records are shim3's, whose console logged no shot.)
    - **The inaccuracy is the penalty plus the movement and air terms.** On all 14,945 matchmaking records, inaccuracy = the gun's networked `m_fAccuracyPenalty` on the tick before + `inaccuracy_move` + `inaccuracy_air`: exact on 14,559; on 369 the shot tick's own recovery ran first (one more tick of finding 39's decay, within 7 float steps; the record's server tick one above the demo's usual offset predicts it on 99.8%); 6 landed or took off on the shot tick (landing penalty `m_flInaccuracyLand` × fall speed); 11 follow ticks the demo lacks. The networked penalty is the full float32: with both terms zero, inaccuracy equals it bit for bit on 10,501 of 10,501. So without `Extra`, inaccuracy minus that penalty gives the movement term's presence exactly: 14,726 of 14,726 matchmaking ground shots against `Extra` (largest error with no term 1.9e-9, smallest real term 4.5e-5).
    - **The existing rules, checked against it** (all 17 corpus demos; scripts in the investigation's scratchpad):
      - Verdicts: on the 15 video demos no shot called accurate has a movement term and none called moving lacks one. 7 moving shots without one are on the two old g2-vs-NaVi demos, whose pawn velocity reads 0 (the report used position deltas).
      - Which tick's speed: the shot tick's, on 14,365 of 14,365 matchmaking shots clear of the line (the tick before's would get 471 wrong); its walking flag picks the running or walking formula (3,240 of 3,240); the air term follows the shot tick's ground flag (14,709 of 14,709). Finding 32 holds for real players with sub-tick input.
      - AT LIMIT: the game penalised 1,187 of the 1,385 shots it resolves (86%). Finding 33's per-gun table doesn't hold in matches: the M4A4, "never over", was penalised on 123 of 147.
      - Shot tick: the tick a shot reaches the demo is the report's on 48,637 of 48,637. The rounded-up `m_fLastShotTime` rule (findings 22, 31) gives it on 47,211 of 47,220 times inside a tick (9 follow ticks the demo lacks); of 1,616 times exactly on a tick, 1,428 are that tick and 188 the next, so the tie-break stays. The record's own `tick` is the shot time rounded down.
      - Bursts: finding 39's rule agrees with the game's own penalty decay on 40,936 of 40,949 shot pairs (the other 13 within a tick of the cut-off); the decay law holds on 713,369 of 713,528 ticks (154 decayed 2 to 4 whole steps in one tick, 5 are ladder ticks: penalty set to 2 × `m_flInaccuracyLadder`).
      - Max speed for the shot's mode: 14,920 of 14,922 (2 AWP shots scoped in on the shot tick itself).
      - Shot list: the report missed 105 shots fired on the tick the shooter died (the gun drops in the same update, so `weapon_fire` has no shooter; 26 of them hit) and 14 Glock burst bullets 2 and 3 (`m_fLastShotTime` moves only on a burst's first), and counted 34 empty-magazine clicks. Finding 15: 21 of MM_1's 22 clicks are one player's, one another's.
    - **What speed can't see.** Of 6,849 first shots called accurate, 3,220 (47.0%) were fired at the gun's best accuracy. The rest still carried firing penalty under the burst rule's tenth (2,118), a landing penalty (641, finding 34), a crouch less than a second before (449) or a scope-in (406). With the burst rule's own measure (the excess over the stance's floor against a tenth of what the previous shot added), 415 of 7,061 tested first shots weren't recovered, 384 of them from a jump or landing (291), a re-draw (41) or a scope change (52).
41. **Aim punch, from the game's own value at each shot. New, 5 Nov 2026.** `Extra.aim_punch` is the punch at the moment of the shot, so the decay, the kick and the bullet's offset can be read off directly instead of fitted (the first estimate used 86 pairs of hits).
    - **The decay**, reproduced on 14,925 of 14,945 matchmaking shots (all 14,591 without a hit punch within 2e-5°): every half-tick (1/128 s) the punch shrinks by exp(−8/128) and then by 18/128° of its length (to 0 if less), linear between half-ticks; the own-recoil part also has a velocity that decays by exp(−4.5/128). A part under 1/32° reads 0. Base time = `m_*BaseTick` / 2 (+ `m_predictableBaseTickInterpAmount`); a shot writes a new own-recoil base exactly half a tick after its attack time (14,945 of 14,945), which gives the attack time on every demo. Constants exactly 8, 18 and 4.5: 0.01 off makes the error 200 to 1,400 times larger. The 20 exceptions: 5 shots on a landing tick (the landing writes a pitch-down punch of up to 1.85°), 11 head hits with roll (pitch right, yaw off by up to 0.018°), 4 just over the tolerance.
    - **Where the bullet goes:** the record's angles are the eye angles plus its aim punch (X = 1.000000 ± 4e-6 on 1,828 of 1,832 shots with still eyes), and `aim_punch` is twice the networked punch fields: the punch moves the bullet by 2× the networked value, as in CS:GO. Every one of 2,514 hits lies within atan(inaccuracy + spread) of the record's angles (worst 0.989 of the cone); around the eye angles 1,042 fall outside (999 had a punch bigger than the cone). The cone is in tangent units.
    - **The hit kick** (pitch up): unarmored body 0.099° per damage point (343 of 343; 0.1 fails on 45 of the corpus's 131 clean cases), armored body 0.015° per damage before armor (3,382 of 3,398; the rest friendly fire, which kicks at full damage), unhelmeted head min(36°, 0.6° per damage) plus ±27° roll; helmeted head, arms and legs none. Gone after 20–37 ms armored (AWP 68 ms), 101–147 ms unarmored (Scout 194 ms), 376 ms for an unhelmeted head hit (the roll slows it).
    - **Shots it spoils:** of 2,161 matchmaking first shots called accurate, 39 (1.8%) were fired with a punch throwing the bullet further than the gun's cone, 32 of them from a hit, only 14 of those "tagged" (a player already standing still when hit isn't).
42. **Shots are judged by the game's own record, and a burst's first shot must have recovered. New, 5 Nov 2026.** From findings 40 and 41, in the HUD ([`hud_game_shot.h`](../plugin/cs2-server-plugin/hud_game_shot.h), [`hud_fire_bullets.h`](../plugin/cs2-server-plugin/hud_fire_bullets.h)), the history file (version 5, a shot table), the shot report ([`firebullets.go`](../tools/shotreport/firebullets.go)) and, with its own code, the comparison ([`compare_reference.py`](../tools/compare_reference.py)); the constants are checked equal in all three (`test_rules_in_sync.py`).
    - **Verdict:** the record's movement term (`inaccuracy_move`, or inaccuracy minus the gun's penalty of the tick before, one recovery tick on when the shot tick's own recovery ran first, timed by the tick before's networked recoil index). A shot with a record has no AT LIMIT; without one, or on a landing tick without `Extra`, the speed rule decides as before. Matchmaking: 14,945 of 14,945 shots as `Extra` says. All 17 demos, the derived term against the investigation's independent derivation: 48,736 of 48,737 (faceit1 43324: its penalty fell more than one recovery tick within the shot tick, 0.01 u/s over the line, called accurate).
    - **RECOVERING:** a burst's first shot without a movement term whose penalty, over the gun's standing floor in the record's mode, is more than a tenth of what the shot before left (its penalty plus `m_flInaccuracyFire`, over its floor; one `m_flInaccuracyFire` without a shot before of the same gun in this life), with a landing, a re-draw of the gun or a change of its mode after that shot and within 4 s. Measured from the standing floor so a crouch never counts; no clock on the event, because a re-draw's penalty outlasts one recovery time. 272 first shots on the 15 video demos (landing 166, scoped 105, drew 1; a re-draw is usually followed by a scope-in, the later event).
    - **Punch mark:** "punched N.N°" when twice the networked hit punch, decayed to the shot's attack time, is more than atan(inaccuracy + spread). 86 of 5,862 accurate first shots (matchmaking 23, FACEIT 22, pro 41).
    - **Shot list:** the game's records (48,756 in the match): the 105 death-tick shots and 14 Glock burst bullets in, the 34 clicks out; the report's hits without a shot go from 27 to 0. Live, the HUD adds a record no magazine drop claims 8 ticks after its tick.
    - **First-shot accuracy** (15 video demos): 60.9% (5,863 of 9,629), was 64.5% (game's term alone: 63.7%): matchmaking 59.6% (63.3%), FACEIT 63.7% (67.3%), pro 59.6% (63.3%).
    - **The three agree:** the HUD's own shot index, read from version 5 files of all 15 video demos, has the report's 9,630 burst first shots with the same verdict on all 9,630, the same cause and time on all 272 RECOVERING and the same punch mark on all 9,629 with punch fields (g2-vs-NaVi: 1,068 of 1,068; their 135 other bursts aren't indexed, those demos have no networked velocity). The comparison, from the reference's own reading of the demos, gives the report's verdict on 48,743 of 48,756 shots and allows the other 13 (landing ticks without `Extra`, where the speed rule's tick-either-side applies); 314 of 314 RECOVERING with the same cause and time; the punch offset and mark on all 43,418 shots with punch fields. The history file's table equals the records on 8,351 of 8,351 shots (MM_1, faceit1, FURIA vs NaVi Cache).
    - **Live facts:** a live-judged shot (shot row, tally, a record no magazine drop claimed) takes its facts from the history file's shot table once the file lines up (the same entry the index judges), else from the ticks the HUD read, with the punch's attack time from `Extra` when the record has it. The ticks read alone aren't enough with TrueView: in the first in-game run, without a history file, the spectated player's own-recoil base read 1 and 1.5 ticks off the demo's on 2 of 44 shot-row shots, and their punch sizes with it (0.45° for 0°; 55.5° for 45.3°, both rightly marked). At 4x, without the file, 61% of the tally's shots lacked the ticks the record needs and fell back to speed (all verdicts right).
    - **In game** (`m4/game-accuracy`, test copy 1.41.9.5, one round each from its freeze time, with the history file as the launcher gives it; DLL `8EDD5218`): MM_2 round 10 (spectating a player with a RECOVERING landing shot and a punched one), FURIA vs NaVi Cache round 1 (FalleN, TrueView, a RECOVERING landing and a punched head-hit shot) and MM_1 round 16 at 4x pass every check: shot source, fresh penalty, shot cause, punch, tally source and tally cause 100% (4x tally source 114 of 114), first shots 100% (3,048, 3,678 and 2,133 ticks), shots found and real, verdicts and timing as before. Facts from the history file: every shot after it lined up (80 and 121; 95). FACEIT 2 round 3 (konge123, a RECOVERING landing shot and two punched), without a history file: every check passes. "HUD fields: all read" with the new fields. The one failure is "hits real" at 4x (finding 43).
43. **At 4x a hit mark can show without a hit. Open, 5 Nov 2026.** MM_1 round 16 at 4x: 1 of 5 hit marks had no drop of the reference's velocity modifier within a tick (demo tick 100946 in two runs, 103851 in a third). The build before this work (`6B571ACC`, main 07bc8d4) shows the same one at 100946, so it isn't new; the hit reading hasn't changed. Finding 37's runs were at 1x and 0.25x only. At 4x the modifier is read 2 to 8 ticks apart, and the drop rule (a reading below the recovery line of the one before) can mistake a reading from another state tick for a cut. Accepted with the rest of fast playback for now (G15).

44. **How long a punch costs the shot. New, 6 Nov 2026.** A tester asked for "how much time until the aimpunch no longer punches". For a punched shot (finding 42's mark) the HUD, the report and the comparison now work out, from the hit punch state Rule P took, in ms after the hit: when the bullet's offset (twice the punch) came within the shot's cone ("clean") and when the punch read 0 ("gone"). The offset only shrinks (the punch keeps its direction as it decays), so each is found by halving 1,500 ticks 40 times. The panel says "punched 1.4° · clean in 60 ms" (clean less the shot; first "60 ms too early", changed after the in-game look below, where a moving shot read "141 ms too early" over "7 ms too early") and draws a strip from the hit to gone, solid until clean, with a tick at the shot; the report adds `punch_shot_ms`, `punch_too_early_ms` and `punch_gone_ms`. Checked on the 17 demos: the report's tables are unchanged in every other column (17 of 17, with duels and players); its three times equal the comparison's own model, fed by the reference parser's raw punch states, on all 325 punched shots, and the comparison finds no punched shot the report lacks; the HUD's index from the version 5 history files gives the report's times on all 98 punched burst first shots (within 0.02 ms). An unhelmeted head hit is gone after 375.8 ms (finding 41: 376). Over the 325, fired 0.3 to 358 ms too early, median 15 ms, 90th percentile 205 ms. In game (`m4/punch-ms`, test copy, history files as the launcher gives them): MM_2 rounds 13 and 22 and MM_1 round 13, each with a punched first shot (clean in 78, 7 and 276 ms), pass "punch" and the new "punch time" (3 of 3), and screenshots show the line and the strip as drawn by the preview. MM_1 round 13 fails "first shots" from tick 82875 (8 for 7, after the camera moved on from a dead player); the released v1.5.0 (`8705B1C0`) fails the same ticks the same way, so it is older than this change and still open.
45. **"Same life" and the punch's end, one meaning in all three. New, 6 Nov 2026.** Rule F counts the shot before only in the same life. The HUD ends one at a death, a new pawn or more than 32 ticks unseen. The report missed a death with the player back within 32 ticks on the same pawn (CS2 keeps the pawn over a respawn). The comparison missed a gap, and trusted the scoreboard's death count, which can reset early in a match (faceit3: a death with the count 0 on both sides; a count falling from 1 to 0 with no death). Both now follow the HUD: the report starts a life at its first sample after a dead tick; the comparison ends one at a rise of the count, a row the player is dead on, or more than 32 ticks without a row, from the one at or before the earlier shot to the later shot (only rows it loaded). A punch step past the model's end (3,000 half ticks) or not a number reads 0 in all three; the comparison had no cut. On the 17 demos: 2,445 deaths, none with the player back within 32 ticks; 2 alive gaps over 32 ticks, no record across either. Over 48,680 pairs of a player's consecutive records, the report's and the comparison's meanings agree on all; the comparison's old one differed on 3, each of two guns, which Rule F doesn't pair. The report's tables are unchanged (17 of 17), and no record has a field that isn't a number. Each edge has a test in all three suites; the report's reading of dead ticks only the run above checks.
46. **An air shot's penalty is the record's. New, 6 Nov 2026.** A shot's P (what the next burst's first shot is measured against, Rule F) is the penalty the game used. With `Extra` the report and the comparison took the inaccuracy less its movement and air terms; the HUD did so on the ground only, and in the air took the tick before's penalty, which on a take-off tick isn't the one the game used (finding 40: inaccuracy = penalty + both terms). The HUD now takes Extra's in the air too. On the 5 matchmaking demos: 213 air shots with `Extra`, 7 of them with the two penalties more than 1e-6 apart; 19 next shots were judged by Rule F against an air shot, and none changes either way (MM_4 67663, an AK-47 take-off: P 0.1472, was 0.0179; the next first shot comes 608 ticks later, fully recovered). The HUD's index from the history files is the same before and after on all 17 demos. It gives the report's verdict on 10,698 of 10,698 burst first shots (g2-vs-NaVi's 135 others aren't indexed: no networked velocity) and its cause and time on 310 of 310 RECOVERING. The comparison also gave up on a shot whose tick's own recovery ran first when its gun has no recovery time (the Zeus alone); it now keeps the penalty, as the other two do. No Zeus shot is in the corpus.
47. **The CSV log has the shots the panel took. New, 6 Nov 2026.** The panel holds a repeat frame's shots for the next tick, up to 8 ticks on, and drops them after a seek, a switch of player or an invalid frame. The log had a hold of its own, without those limits, and judged a shot it held but the panel dropped again by the speed rule alone. Now each row has the shots the panel took on its tick and the shot row's verdict for them; a frame the panel calls a repeat writes no row, so a switch of player on one tick gives the new player a row. Over 174 in-game logs (1,050,077 rows, 4,369 with shots), 13 rows had shots and no `shot_ticks`: 12 from builds of 4 Nov, whose `shot_ticks` listed only shots on ticks the game didn't read, and 1 a shot held over a backward seek at 0.25x that the panel had dropped (`m4/ux-1-5/run10`). None in the 13 logs since finding 42 (74,764 rows, 295 with shots). The panel is unchanged, and the comparison reads `shot_ticks` where a log has it.
