# Validation (M4)

The HUD's numbers are checked against an independent demo parser, tick by tick. This page covers how that works, how to run it, and the results so far. [measurement-spec.md](measurement-spec.md) says what each number on the panel means, what checks it, and what isn't checked yet.

**Status, 3 Nov 2026:** **All 15 demos that play on today's CS2 pass every criterion:** 5 HLTV, 5 matchmaking and 5 FACEIT. That's 64 segments and 217,102 eligible ticks, after three fixes this work found (see Findings). The three newest ran on CS2 1.41.9.5, the others on 1.41.9.4.
- **Corpus:** complete. The HLTV, matchmaking and FACEIT quotas are met; POV and pre-14089 demos were dropped (see Corpus).
- **Tests:** T3, T5, T6 and T8 are done. T10 is partly done.
- **Shot feedback:** checked on one segment of each demo: all 274 of the reference's gun shots found, no extra shots, and every verdict (accurate, moving or in the air) agrees. That run found and fixed crouch-walking being judged "moving" (finding 10).

## How it works

1. **Reference.** [`tools/reference`](../tools/reference/main.go) reads the demo with [demoinfocs-golang](https://github.com/markus-wa/demoinfocs-golang) `v6.0.0-rc.1` (pinned in `go.sum`). It writes one row per server tick and player:
   - position, and velocity: the networked `m_vecVelocity`, or position deltas on demos older than protocol 14089;
   - weapon, weapon mode, scope state and accuracy penalty;
   - the keys of the user command the server ran on that tick;
   - whether the player is in the air (`m_hGroundEntity` empty).

   With `-shots` it also writes every gun shot, from two sources the HUD doesn't use: the server's `weapon_fire` game events, and the weapon's `m_fLastShotTime` changes (demoinfocs' `WeaponFire`). The HUD counts its magazine (`m_iClip1`) going down instead. On matchmaking Dust2 the two sources agree on 2,778 shots, all on the same tick; each has 3–5 the other lacks, 3 of them at tick 1 when the weapons first appear. The comparison uses the game events when a demo has them. Both sources also report clicks on an empty magazine; the `dry` column marks them (the magazine was empty before and after), and the comparison leaves them out (finding 15).

   With `-rounds` it writes the tick of every round start, from demoinfocs' `RoundStart` event (the round win reason going back to "in progress"). The HUD counts rounds by `m_nRoundStartCount` instead.
2. **In-game log.** [`tools/testbench.ps1`](../tools/testbench.ps1) `-Csv` plays the demo in the separate CS2 copy with `HUD_CSV=1`. The plugin writes `hud-ticks.csv`: one row per demo tick shown, for the watched player, with exactly what the panel shows.
3. **Comparison.** [`tools/compare_reference.py`](../tools/compare_reference.py) joins the two on player and server tick and applies the plan's pass criteria:

   | Check | Pass |
   | --- | --- |
   | Speed | Within 1 u/s or 1% (networked) / 3% (position deltas) on at least 99% of eligible ticks |
   | Limit | The HUD's accuracy threshold is 0.34 of the weapon's measured max speed, within 0.01 u/s, on 100% of ticks, ignoring 3 ticks either side of a weapon or scope switch |
   | Above or below the accuracy threshold | At least 99.5% agreement, ignoring 1 tick either side of a crossing. The reference is judged with its own limit |
   | Weapon | 100%, ignoring 2 ticks either side of a switch |
   | Keys | At least 99% per key for W, A, S, D, crouch, walk and jump; fire at least 95% |
   | Key timing | The keys shown belong to the same tick as the speed shown, within 1 tick |
   | Spikes | No tick above 400 u/s |
   | On the ground | At least 99.5% agreement, ignoring 1 tick either side of a jump or landing |
   | Shots found | At least 99% of the reference's gun shots have a HUD shot within 2 ticks, paired one to one |
   | Shots real | At least 99% of the HUD's shots have a reference shot within 2 ticks |
   | Shot verdict | Accurate, moving or in the air agrees on at least 99% of paired shots, ignoring shots 1 tick from a change |
   | Shot timing | The shot row's ticks (how long the player had been accurate when they fired, or how long until they were) are within 1 tick of the reference's, worked out from its own speed, limit and ground state from its own shot's tick, on at least 99% of bursts whose verdict agrees. The exact figure is reported beside it |
   | Timing text | The shot row says what its ticks should read ("stopped 47 ms before", "31 ms too early"), on 100% of bursts |
   | Panel text | The word and the line under it ("12 under limit", "just over limit") follow from the speed, limit and ground state shown, on 100% of ticks |
   | Glide | In slow motion, every frame's drawn speed lies between the reference's speeds of the tick before and the tick shown, and the word agrees with it, on 100% of frames (`hud-frames.csv`) |
   | Filled keys | The keys the lanes show for ticks the game drew no frame on agree with the reference's, all keys at once, on at least 99% of such ticks (`hud-undrawn.csv`) |
   | Round | Each change of the HUD's round counter is within 2 ticks of a reference round start, and each round start the log watched across has one, on 100% |
   | Tally found, tally real | Every player's shots in the first-shot tally (`hud-shots.csv`) against every player's reference shots in the stretches the log watched, at least 99% both ways |
   | Tally verdict, tally speed | The tally's verdict agrees on at least 99% of its shots, ignoring shots 1 tick from a change; its speed is within 1 u/s or 1% on at least 99% |
   | First shots | The count on the panel (this round and the demo, accurate of all, and "partial") is what the reference's shots, verdicts and round starts give for the stretches watched, on 100% of ticks. Where the HUD's tick may differ by one (a gap of exactly 250 ms, a stretch starting there), either answer passes |

   **Shots are judged by the limit of the tick before**, on both sides: the weapon and scope the shot was fired with (finding 17).

   **An unknown ground state** (`on_ground` -1) must read "unknown" in the word, the line under it and the verdicts. Such shots are counted on their own line, not in the verdict checks, and the first-shot check expects them left out of the count.

   **The reference's own limit.** The HUD takes each weapon's max speed from the game's weapon data. The comparison doesn't use that table. It uses [`validation/weapon_speeds.json`](../validation/weapon_speeds.json), measured from the corpus by [`tools/measure_weapon_speeds.py`](../tools/measure_weapon_speeds.py): a player running on the ground settles at the max speed, so that's the most common speed for each weapon, mode and scope state. A weapon without at least 200 ticks at its max isn't measured, and its ticks are counted on an "unmeasured" line instead of being checked. The 0.34 itself is still shared with the HUD ([measurement-spec.md](measurement-spec.md), G2).

   Eligible ticks: the playback isn't paused or fast-forwarding; the player has been alive for 16 ticks; and the tick is 32 ticks clear of a seek. The shot checks count only shots with a gun out, inside a stretch the log covers: the log has a row per frame. Runs before 3 Nov 2026, 21:00 drew about 35 frames a second, so roughly every other tick had a row: CS2 sleeps 20 ms a frame while its window isn't focused (`engine_no_focus_sleep`), and another window often was. [`testbench.ps1`](../tools/testbench.ps1) now turns that off for its runs and puts the account's setting back afterwards, and the test copy draws 135 to 170 frames a second, focused or not, so every tick has a row.

[`tools/validate.ps1`](../tools/validate.ps1) runs all three for one demo. Each segment seeks to a demo tick, optionally spectates a player, logs for a set time, and the comparison runs over all segments.

### Timing

- **The game's demo tick runs a fixed number of ticks ahead of the server tick:** 2 on these demos. The comparison finds the offset per log, from ticks where the player moves. A player standing still matches every offset.
- **Each row is lined up by the tick it shows, not by its demo tick.** The HUD logs the simulation tick on screen (`keys_tick`); the comparison takes it minus the log's usual lead over the demo tick as the row's tick (finding 26). At 1x the two agree on 99.6–99.9% of rows; at 4x the state shown trails or leads the demo's tick counter by 1 to 3 ticks on 25–40% of frames, and lined up by the demo tick the speed matched its own tick on 93% of rows, by the tick shown on 100%. The row's shots, the shot row's burst and the first-shot count it shows go with it. The first-shot tally and the round counter keep the demo's own tick counter, as in the HUD, with their own offset, found from the tally's shots; since finding 30 the tally files each shot on its own tick through the same steady lead, so the two offsets agree. The report says how far the two clocks were apart ("shown tick"). Matches within one tick still count, and the strict same-tick figure is reported beside them.
- **The keys are compared at their own offset.** That way, a timing shift between keys and speed shows up once, as "key timing", instead of as wrong keys.
- **The reference's keys are placed on the tick the server ran them.** GOTV demos carry each user command in the tick it was executed (`server_tick_executed` runs a constant offset from the parser's tick), so the reference's keys line up with its velocity. In the reference, speed rises one tick after a key press, as expected.

## Running it

```bash
cd tools/reference
go build -o ../../out/reference/reference.exe .
```

```bash
powershell -NoProfile -File tools/validate.ps1 -Demo ../demos/match.dem -OutDir ../m4/match -Segments 7919:1,34098:4
```

- **Segments:** a segment is `tick:player`, where the player is the number `spec_player` takes: the player's controller entity index (the shot report's `slot`), which goes past 10 on HLTV demos. Names don't work: the game reads them as 0. A player who is dead at that tick isn't switched to, so seek to a round start; the reference's `freezetime` column shows where rounds begin. `spec_player` runs 16 ticks after the seek from an actions file next to a hard link of the demo in `-OutDir\demo` (finding 27).
- **Output:** the logs, `report.txt` and `summary.json` go to `-OutDir`.
- **TrueView (T3):** pass `-GameArgs '+cl_demo_predict','0'`.

## Corpus

[`validation/corpus.json`](../validation/corpus.json) lists the demos by SHA-256, with each one's map, protocol and build. The demos themselves aren't in the repository.

| Category | Needed | Have |
| --- | --- | --- |
| Premier or matchmaking | 4 | 5 (Dust2, Ancient, three on Mirage; August to October 2026; Premier or Competitive not checked) |
| FACEIT | 3 | 5 (Nuke, Inferno, three on Cache) |
| HLTV, last 60 days | 3 | 5, all IEM Beijing 2026: NaVi vs Falcons (Ancient, Mirage; 2 Nov) and FURIA vs NaVi (Ancient, Nuke, Cache; 3 Nov, two maps to overtime) |
| POV | Dropped | CS2 matches don't produce POV demos any more. |
| Before protocol 14089 | Dropped | 2 listed (G2 vs NaVi), but playing them needs a CS2 build from before 28 Jul 2025. The position fallback they would exercise was tested by hiding the networked velocity instead (T2). |

A demo from a newer CS2 version than the test copy doesn't play. FURIA vs NaVi (protocol 14195) needed the copy updated to 1.41.9.5, which copies the changed game files from Steam's install without changing it.

All of them run at 64 ticks. Valve's matchmaking demos encrypt some net messages, chat among them; the reference parser skips those without a key, and none feed the checks.

## Results

Plugin build of 3 Nov 2026 (`server.dll` `0d83ee99…`) on the CS2 test copy. Each segment ran 100 s from a seek, at timescale 1.

**NaVi vs Falcons, Ancient:** seeks to 130000 (no player switch), then round starts 7919, 34098, 56243, 83503 and 120359.

| Check | Result | Same tick only | Ticks |
| --- | --- | --- | --- |
| Speed | 100.00% | 92.16% | 20,140 |
| Threshold | 100.00% | 100.00% | 13,630 |
| Weapon | 100.00% | 100.00% | 19,724 |
| Keys (each of W, A, S, D, crouch, walk, jump, fire) | 100.00% | 99.27–100% | 20,140 |
| Key timing | Same tick | | |
| Spikes | None | | |

**NaVi vs Falcons, Mirage:** seeks to 150000, then round starts 14918, 45906, 81479, 131878 and 174162.

| Check | Result | Same tick only | Ticks |
| --- | --- | --- | --- |
| Speed | 99.99% | 91.72% | 20,028 |
| Threshold | 100.00% | 100.00% | 12,283 |
| Weapon | 100.00% | 100.00% | 19,349 |
| Keys | 99.96% (A) to 100.00% | 99.18–100% | 20,028 |
| Key timing | Same tick | | |
| Spikes | None | | |

The camera followed seven different players across the segments. Scope state agreed on 100% of ticks (T4 already passed in M2).

**Matchmaking and FACEIT:** 4 segments per demo, at round starts spread over the match, each following another player. faceit2 and faceit5 failed the weapon check by 0.1–0.3% (finding 8). The table shows them re-run with the fix; the other eight ran on the build before it, from the same sources as the HLTV runs above. Two segments each of MM_2 and NaVi vs Falcons, Ancient, re-run with the fix, still pass every check.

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

On all 40 segments, the keys came from the same tick as the speed, and no tick went above 400 u/s.

**FURIA vs NaVi, CS2 1.41.9.5:** the first run of the plugin on the 2 Nov 2026 update, with the fix for finding 8. 4 segments per map, including an overtime round on Ancient (seek to 231000) and on Nuke (232973).

| Map | Speed | Threshold | Weapon | Keys (lowest) | Ticks |
| --- | --- | --- | --- | --- | --- |
| Ancient | 100.00% | 100.00% | 100.00% | 99.95% (A) | 13,473 |
| Nuke | 100.00% | 99.99% | 100.00% | 100.00% | 13,063 |
| Cache | 100.00% | 100.00% | 100.00% | 100.00% | 13,472 |

Keys came from the same tick as the speed, and no tick went above 400 u/s.
- **Replaced segments:** one seek per map landed on the freeze time after the last round, or on a timeout, so nobody moved (finding 6). Those were replaced with other rounds.
- **A seek that went back to the start:** one seek to Nuke tick 240386 reached it, then playback jumped back to tick 0. That segment passed, but covered the start of the map, so it isn't counted above.

**Shots and ground state, CS2 1.41.9.5:** one segment per corpus demo, 15 in all, at round starts mid-match, on the build with the shot feedback and the threshold slack (finding 10). Every segment passes every check, old and new: speed 99.98% of 59,516 ticks, threshold 100% of 32,092, weapon 100% of 57,035, keys at least 99.91%.

| Demos | Shots found | Shots real | Shot verdict | On the ground (ticks) |
| --- | --- | --- | --- | --- |
| Matchmaking (5) | 95 of 95 | 95 of 95 | 84 of 84 | 100.00% of 21,317 |
| FACEIT (5) | 129 of 129 | 130 of 130 | 126 of 126 | 100.00% of 19,229 |
| HLTV (5) | 50 of 50 | 50 of 50 | 48 of 48 | 100.00% of 18,430 |

- **Timing:** 67.5% of the shots pair on the same tick, the rest 1–2 ticks apart. The log had a row about every other tick (35 frames a second, see Eligible ticks), and a shot on a tick without a row goes into the next one.
- **Fewer verdicts than shots:** a shot within a tick of the speed crossing the threshold, or of a jump or landing, isn't judged.
- **First run:** on the build without the threshold slack, 6 of the 15 segments fail the threshold or verdict check, every time at exactly the threshold speed: crouch-walking (finding 10). Detection was the same: every shot found, none extra.
- **Cost:** the panel still takes 26.6 µs a frame on average, as before the shot row. Its slowest single frame was at most 0.36 ms after the first 30 s, and up to 0.7 ms in the first 30 s after loading, the same pattern as in the earlier runs.

**T3, TrueView:** the same round (Ancient 56243) with `cl_demo_predict 0` and then `2`. Both pass every check: speed 100% on 3,073 and 2,912 ticks, keys from the same tick. The default (1) is the runs above. The HUD matches the reference in every TrueView mode.

**T6, accuracy penalty:** the HUD reads `m_fAccuracyPenalty` on every tick with a gun (18,638 ticks).
- It matches the reference within 0.001 on 99% of ticks, with a median difference of 0.0003.
- It rises while firing: median 0.014–0.016, against 0.0064 otherwise.
- It's usable as a secondary gauge.

**T5, keys after seeks:** all 14 NaVi vs Falcons segments with the fixed build, the 12 FURIA vs NaVi ones, and all 40 matchmaking and FACEIT segments had keys from the first tick after the seek, on at least 99.9% of ticks.

**T8, capture: passes.** Use OBS to record the panel; `startmovie` leaves it out.
- **`startmovie`:** frames show the game's own interface but not the panel. The launcher keeps these recordings (finding 7).
- **OBS Game Capture, 3 Nov 2026:** shows the panel. Run with OBS 33.0.0 on CS2 1.41.9.5, windowed at 1280x720, on MM_1 from tick 65487, watching player 7, at 1x. The script is [`tools/obs_capture.ps1`](../tools/obs_capture.ps1); the data is in `m4\obs`.
  - **Panel in every frame:** all 20 capture screenshots (one a second) and all 4 screenshots of OBS's output have it. The panel area's mean brightness is 43–67, against 116–210 in a strip of game next to it. It's sharp at native size, with nothing torn or missing.
  - **Recording:** 32 s of x264 video, 1,927 of 1,953 frames written, and the file finalised normally.
  - **Frame rate:** 35.1 fps while capturing and recording (rows per 64 ticks in `hud-ticks.csv`). An earlier run without OBS got 36.2 fps on the same ticks, so OBS costs about 1 fps. With OBS open and no capture: 36.1 fps against 36.6.
  - **Hook:** OBS logged "d3d11 shared texture capture successful". The game didn't crash and the plugin logged no errors. HUD update averaged 61 us, against 46 us before with the CSV on. One frame took 16.5 ms against the usual ~1.5 ms maximum; the cause isn't known.
  - **NVENC:** OBS 33 refuses NVENC on NVIDIA driver 560.94 ("outdated_driver"), so the run used x264 on the CPU. Users with an old driver need to update it for hardware encoding; it doesn't affect the panel.
  - **Not covered:** Window Capture, Display Capture, fullscreen, and other OBS versions.

**Slow motion, 3 Nov 2026:** the same build at `demo_timescale 0.1` and `0.01`, the slowest tried (CS2 accepts it). One launch per demo: `validate.ps1 -AfterSeek 'demo_timescale 0.1'`, and for 0.01 a sequence file (`<demo>.dem.json`) that switches speed just before a burst. The logs were split by their `timescale` column and each speed was compared on its own.

| Demo, speed | Seek | Ticks | Speed, threshold, weapon, keys, ground | Shots found, real, verdict | Spikes |
| --- | --- | --- | --- | --- | --- |
| Matchmaking MM_1, 0.1x | 67721, player 7 | 628 | 100% | none in the stretch | 0 |
| Matchmaking MM_1, 0.01x | from 68380 | 72 | 100% | 5 of 5 | 0 |
| FACEIT faceit2, 0.1x | 74807, player 7 | 908 | 100% | 29 of 29 | 0 |

- **Same tick only is 100% too,** against about 92% at 1x, where some values match a neighbouring tick (finding 3). In slow motion every tick gets frames and a log row, and none do.
- **The panel steps once per tick** while the scene is interpolated: about 6 updates a second at 0.1x, one every 1.6 s at 0.01x. Shot timings are in demo time, so they read the same at any speed.
- **Not covered:** 0.25x (checked by eye only), an HLTV demo, and speeds below 0.01x.

**The limit, measured from the demos, 3 Nov 2026:** the measured max speed matches the HUD's table for all 52 weapon, mode and scope combinations with enough running in the 15 demos. That's every pistol except the CZ75 and R8, the AK-47, M4A4, M4A1-S, FAMAS, Galil, AWP scoped and unscoped, SSG 08, unscoped SCAR-20, MAC-10, MP7, MP9, P90, XM1014, MAG-7, the knives, grenades and C4. Crouch-walking is exactly 0.34 of the max speed (26 combinations with enough of it) and walking exactly 0.52 (47). Output in `m4/weapon_speeds.txt`.
- **Not measured:** too little running for the MP5-SD, Negev, Sawed-Off, Nova, SG 553, scoped SCAR-20 and the R8, and none at all for the AUG, G3SG1, M249, UMP-45, PP-Bizon and CZ75. Their limits are checked against the game's weapon data only.
- **The Zeus's** table speed is 1.0, from the weapon data; it runs at 230 u/s in the demos. The HUD shows no limit for it, so nothing on the panel uses that number.
- **Re-run with the reference's own limit:** the 15 shot-feedback segments (the current build) pass: limit 100% of 34,548 ticks, threshold 100% of 32,070, shot verdict 258 of 258. 57 ticks had a weapon without a measured speed. The older logs fail the threshold check on 0.6–4% of ticks. All 223 misses the reports list are within 0.6 u/s of the limit, crouch-walking at it: they were recorded before the fix for finding 10. They passed at the time only because the comparison had no slack yet either. The faceit2 and faceit5 logs from before finding 8's fix fail the limit check together with the weapon check, as expected. Output in `m4/g1`.

**Shot timing, panel text and slow-motion glide, 3 Nov 2026** (measurement spec G3, G4, G10, G14): matchmaking MM_1, round start 65487 at 1x and 67721 at 0.1x, player 7, on the build with findings 12 to 14 fixed. Output in `m4/batch1/x1b` and `slowb`.

| Check | 1x | 0.1x |
| --- | --- | --- |
| Shot timing | 15 of 15 bursts, all on the exact tick | no shots in the stretch |
| Timing text | 15 of 15 | |
| Panel text | 100% of 5,446 ticks | |
| Glide (and the text drawn with it) | | 100% of 9,978 frames |
| Every other check | pass | pass |

- **Frames:** the log had a row for 91% of the ticks at 1x, so some ticks went undrawn, and the timings were still exact. Not covered: a frame rate well under 64 fps, where more ticks go undrawn.
- **Before the fixes:** the first run (`m4/batch1/x1`, two segments) had every burst's timing exactly a tick off (finding 13) and 2 ticks of text that didn't add up (finding 14). The run before it crashed the game (finding 12).

**Unknown ground state, first shots per round, undrawn ticks, 4 Nov 2026** (measurement spec G5, G12, G13): MM_1, player 7. Output in `m4/g12`; the reference with dry fire and round starts in `m4/g12/MM_1`.

| Run | Build | Result |
| --- | --- | --- |
| `final`: round 9 start, 1x, 60 s | final | Every check passes: tally 90 of 90 shots, all on the exact tick; tally verdict 85 of 85; first shots 100% of 694 ticks; round 9 complete, not partial, after a seek to its start |
| `x1`: round 10 start, 1x, 120 s, into round 11 | before findings 16 and 17 | Every check passes, round 2 of 2. The tally's shots of other players were all a tick early (finding 16), inside the tolerance |
| `unknown`: as `final`, ground state forced unknown | before finding 17 | The word reads UNKNOWN and "ground state unknown" on all 3,592 ticks; all 93 shots "unknown", none counted. Tally found 89 of 90: the shot of finding 17 |
| `x4`: round 11 start, 4x, 75 s | before finding 17 | Filled keys 100% of 4,355 undrawn ticks; round 4 of 4. Fails on the shots: see below |

- **At 4x the shots are judged on the wrong tick.** A frame spans about 2 ticks, and a shot goes with the frame's tick, up to 3 ticks after the real one, and its speed. Shot timing 74% within a tick, tally speed 71%, tally verdict 98.7%. One wrong verdict carries into the first-shot count for the rest of the demo (83% of ticks). Every check that isn't about shots passes. The same should hold below 64 fps at 1x, not measured (`+fps_max 40` didn't take; the test copy drew 64 fps). Measurement spec G15.
- **Undrawn ticks at 1x** are rare at the test copy's 110–140 fps: 6 to 16 per minute.
- **Cost:** reading every player's magazine adds 6–11 µs per frame at each network update; the whole HUD update is 51–64 µs with the CSV logs on.

**Fast playback, 4 Nov 2026** (measurement spec G15): MM_1, player 7. Output in `m4/g15`.

- **What the game reads:** at 1x, one network update per frame and the state moves one tick at a time (1,900 of 1,914 updates in 30 s). At 4x, 34 updates a second for 128 frames, each moving 3 to 8 ticks: the HUD never sees most ticks.
- **Shots now land on their own tick** at any speed, from the weapon's `m_fLastShotTime` against the shooter's simulation time: 486 of 511 on the reference's tick at 4x, before 1 in 4. At 1x they keep the frame's tick, which matched the reference on every shot (the last shot time's tick is one earlier there). *Corrected 4 Nov 2026: the shot's tick is the last shot time rounded up, not its whole part; the whole part judged 60 of 99 shots at 4x on the tick before (finding 22).*
- **The verdict of a shot on a tick the game didn't read** comes from the readings around it, and only when they prove it: the speed rises at most 21.5 u/s a tick on the ground, and only while a movement key is held (the decoder has every tick's keys). Simulated on MM_1's 2,756 shots it was never wrong; it leaves 10% unknown with readings 2 ticks apart and 43% at 7. In game at 4x (`x4b`): shot verdict 80 of 80, tally verdict 349 of 349, tally speed 117 of 117; 151 of the tally's shots unknown. Their timing is left out.
- **Accepted (user decision, 4 Nov 2026): the rest at fast playback.** The first-shot count was 98.75% at 4x, and the comparison lines a 4x log up 2 ticks off (the speed it uses is stale between readings), so its "same tick" figures there mean nothing. Nobody reads the data in detail at 4x. *Superseded the same day: the comparison now lines each row up by the tick it shows (finding 26), its same-tick figures hold at 4x, and they showed four HUD bugs at fast playback, fixed (findings 22 to 25).*
- **1x after the change** (`x1c`, round 10 start, 120 s, 165 fps): every check passes; shots 55 of 55, 98% on the exact tick; tally 149 of 149.

**Corpus re-run with TrueView, 4 Nov 2026** (findings 20 and 21): one segment of 100 s per demo at 1x, TrueView on (the default). Output in `m4/corpus-g15`.

| Demo | Before | After |
| --- | --- | --- |
| FURIA vs NaVi, Cache (55322, player 4) | Shots real 33% (36 for 12), shot verdict 9 of 10, tally 97%, ground 50 ticks off | Every check passes: shots 12 of 12, verdicts 10 of 10, timing 2 of 2, tally 209 of 209, all on the exact tick; ground 99.98% on the exact tick |
| Matchmaking, Mirage (MM_3, 38170, player 4) | Every check passes | Every check passes, all on the exact tick |
| FACEIT, Nuke (faceit1, 32308, player 4) | Every check passes | Every check passes, all on the exact tick |

With `cl_demo_predict 0` the pro segment passed every check before the fix, which proved the cause. MM_1 at 4x (`final4-MM_1-x4`): every verdict check passes (shot verdicts 71 of 71, tally verdicts 316 of 316); its first-shot figure (39%) comes from the comparison lining the log up a tick off at 4x, the same rows the old build had (accepted, see above). *Wrong, corrected the same day: the 39% was the HUD's, the round read "partial" to its end after the seek (finding 23).* The last build (`final5`) was run on the pro and matchmaking segments; on FACEIT and at 4x it does what the builds before did, which passed.

**Pro demos and fast playback, 4 Nov 2026** (findings 22 to 28). Segments of 100 s, TrueView on. Output in `m4/corpus-g16` to `corpus-g21`; every figure from the final comparison.

The build of commit 4423a12 on 9 segments, 5 pro maps (FURIA vs NaVi: Cache, Nuke into overtime, Ancient; NaVi vs Falcons: Mirage, Ancient), at 1x: every check passes on every segment. Shots 114 of 114, verdicts 98 of 98, tally 1,113 of 1,113, first shots 100% of 28,065 ticks. On the exact tick: shots 109 of 114. The other 5 were a tick late, finding 22.

The final build (`server.dll` `07f3e57e…`):

| Segment | Shots (same tick) | Verdicts | Tally (same tick) | First shots | Other checks |
| --- | --- | --- | --- | --- | --- |
| Cache, molodoy, 1x | 17 of 17 (100%), was 15 of 18 | 15 of 15 | 134 of 134 (99.3%) | 100% of 3,388 | all pass |
| MM_3, 1x | 39 of 39 (100%) | 34 of 34 | 156 of 156 (100%) | 100% of 2,902 | all pass, every one on the exact tick |
| MM_1, 4x | 104 of 104 (100%), was 39% | 84 of 84 | 629 of 630 (96.5%) | 100% of 8,021, was 39% | all pass; speed, keys, ground, weapon 100% on the exact tick |
| Cache, molodoy, 4x | 19 of 19 (100%) | 16 of 16 | 529 of 531 (93.4%) | 100% of 3,676 | all pass, same |

Builds between, on the way (all pass): FACEIT faceit1 1x, shots 3 of 3, tally 127 of 127, all on the exact tick. Cache 55322 1x, shots 12 of 12. Nuke 1x, shots 8 of 8. Mirage AWP 1x (w0nderful), shots 3 of 3, all on the exact tick.

**Left at fast playback, measured:**
- ~~Two shots in one network update~~: fixed, finding 29.
- **A shot on the update its shooter dies in:** their weapon is gone by the next reading. 1 shot in 531 at 4x on Cache; in the wider runs below, one per 4x segment on three of them (1 in 553 to 900), every time the shooter died 1 or 2 ticks after the shot. Not at 1x, where each update is one tick.
- ~~The tally's shot ticks follow the frame~~: fixed, finding 30.

**Shots in one update, the tally's clock, wider coverage, 4 Nov 2026** (findings 29 to 31). Segments of 100 s, TrueView on, `spec_player` as in finding 27 (the camera on the player asked for until their death). Output in `m4/corpus-g22` to `corpus-g25`; every figure from the final comparison, re-run on the saved logs after the first-shot check moved to the tick shown.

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

Every check passes on every segment; speed, keys, ground and weapon are on the exact tick throughout but for two ticks on three pro segments where the panel's speed came from positions (2 of about 6,250, also in the runs before). In all: 1,209 of 1,209 watched shots found, 1,015 of 1,015 verdicts right, 5,597 of 5,601 tally shots found. The "was" figures are this build before finding 31 (Nuke, Ancient) or the build before this session.

- **Shots split from one update** (finding 29), every one checked against the reference: 4 earlier shots of the watched player on Nuke at 4x, the first shot of a burst among them, 2 background ones on FACEIT 3, and the MAC-10 and M4A4 shots of the runs before. All on the reference's tick.
- **The 3 tally misses at 4x** are all a shot on the update its shooter died in (above).
- **Two watched shots on MM_4 at 4x went a tick early** (AK-47, 2 of 227). Both verdicts were unknown, so nothing was misjudged; the cause isn't known yet.
- **The first-shot check now reads each row at the tick it shows**, like the other checks. On Nuke at 4x a frame during a 5-tick state stall read as a burst short by its demo tick, while the panel was right for the state on screen (1 of 1,969 ticks, the only failure of the runs).

**The game's own inaccuracy, 4 Nov 2026** (measurement spec G2, finding 32). Everything above compares the HUD with the demo. This compares the HUD's rule with what the game computed for each shot. [`tools/g2/run_server.ps1`](../tools/g2/run_server.ps1) runs the test copy as a dedicated server, bound to 127.0.0.1, with 16 easy bots in casual on Dust II. GOTV records a demo while `weapon_accuracy_logging` prints every shot: its time, inaccuracy, spread, speed and ground state. That convar is hidden in release builds, and on a dedicated server its registration is dropped. [`tools/g2/shim`](../tools/g2/shim/g2shim.cpp) is a stand-in `server.dll`, installed like the plugin and removed after the run. It takes the hiding flags off every convar as the game registers it, so the convar exists. [`tools/g2/match`](../tools/g2/match/main.go) (demoinfocs) lists the demo's state at each shot, and [`tools/g2/analyze.py`](../tools/g2/analyze.py) joins the two by the shot's time. [`sweep.ps1`](../tools/g2/sweep.ps1) gives every bot one weapon and caps their speed with `sv_maxspeed` at set fractions of its max, so bots running at the cap fire at exactly that fraction. Each run put `gameinfo.gi` back to the baseline hash and left the Steam account's CS2 config unchanged. Output in `m4/g2`.

| Runs | Logged shots | Joined to the demo |
| --- | --- | --- |
| Free play, 8 min | 1,228 | 1,066 |
| Pistol rounds, cap 69 to 80 u/s | 1,234 | 1,146 |
| AK-47 and M4A4, cap 0.330 to 0.348 of max | 398 | 394 |
| AK-47 and M4A4, cap 0.33995 to 0.3401 of max | 130 | 130 |

20 logged shots had no demo row and 234 shared their time with another player's shot, so they weren't joined. Of 2,736 joined shots:

- **The speed is the shot tick's.** The speed the game logs is the demo's horizontal `m_vecVelocity` on the shot's tick, within 0.0205 u/s, on 2,736 of 2,736. That includes 264 shots where the tick before had another speed, 96 of them fired between ticks: none took the tick before's speed, or one between the two. This is the speed and tick the HUD judges by.
- **The threshold is 0.34 of the weapon's max speed**, for its mode, and not of `sv_maxspeed`. On the ground, not walking: 283 shots from 0.30 of max to just under 0.34 had no movement term; 147 shots more than 0.001 u/s over had one, every one. Exactly at 0.34 (17 shots), 3 had a small one (up to 0.0027) and 14 none: float rounding.
- **There's no margin above it.** 0.0022 u/s over 0.34 already cost an M4A4 0.0087 of inaccuracy, more than twice its standing value. Running, the term rises with about the 0.3 power of (fraction − 0.34) / 0.61; shift-walking, in a straight line (45 and 21 shots, 4 weapons: a rough shape only).
- **The HUD's rule agrees with the game on 2,712 of 2,736 shots.** The 23 the HUD calls accurate and the game doesn't are all between 0.3400 and 0.3410 of max, inside the HUD's slack of 0.002 of max (finding 10). None of the 1,066 free-play shots fell there; the sweeps put them there. With the slack at 0.05 u/s (finding 32), 18 are left, each 0.011 u/s or less over the threshold, inside what the demo can resolve; every shot at 0.3405 and 0.3410 now reads moving. The other one is the test's own limit: a P250 walking at 0.40 of max whose small movement term was hidden by the penalty recovering within the tick. The HUD called it moving, which was right.
- **The strafing and turning inaccuracy that CS2 has convars for is off** on a default server (`sv_strafing_inaccuracy_enabled` and `sv_turning_inaccuracy_enabled` false), so speed and the weapon's penalty are all there is.
- **Not covered:** crouch-walking (CS2's bots don't, and there's no `bot_crouch`), scoped shots, and shots in the air beyond "not accurate" (40, all in the air in the demo too). Covered by the next run.

**Crouch-walking, scoped and in the air, 4 Nov 2026** (finding 33). The same server with no bots and the test copy as a client on it, played by a script that held the keys and clicked with set timing (`m4/g2/client1`). Every gun but the R8 and the USP-S (the server handed out a P2000 for it) crouch-walked forward and back, 3 shots each way after 1.4 s, plus a crouched shot standing; the AK-47 also sideways, diagonally and with walk held. An AWP scoped crouched, crouch-walking and shift-walking. An AK-47 jumped standing and running, firing 0.05 to 0.85 s after the jump. `mp_swapteams` changed the gun between weapons, since a player who survives the round keeps theirs. 440 shots, all 440 joined. The client saved its convars into the Steam account's `cs2_machine_convars.vcfg` 30 s after starting, including `engine_no_focus_sleep 0` and developer convars the shim unhid in the client too. The file was put back byte for byte from a copy taken before the run.

- **Crouch-walking is accurate only when the game's speed doesn't round over the threshold.** Full crouch speed is 0.34 of max, the threshold too. On 278 shots at full crouch speed, fully ducked, a shot had a movement term exactly when its logged speed, as a float, was above `0.34f × max`: 208 of 208 that were one float step above (up to 0.000008 u/s), 0 of 70 exactly at it. Which side the speed lands on depends on the gun (the AK-47 at 73.100006 against a threshold of 73.099998; the M4A4 at exactly 76.5) and sometimes on the direction. Of the 32 guns, 16 were always over (AK-47, Galil AR, FAMAS, SG 553, M4A1-S, SCAR-20, G3SG1, MP9, PP-Bizon, XM1014, MAG-7, Sawed-Off, Glock-18, P250, Tec-9, Dual Berettas), 14 always at (M4A4, AUG, SSG 08, MAC-10, MP5-SD, UMP-45, P90, Nova, M249, Negev, P2000, Five-SeveN, CZ75-Auto, Desert Eagle), and the AWP (scoped and not) and the MP7 were both. Over, the term is large: +0.0027 for an AK-47, 56% over its crouched value.
- **The demo can't tell which.** Its speed for those shots was off from the game's by up to 0.018 u/s, both ways, so 81.599998 and 81.600006 look the same. The HUD's 0.05 u/s slack called all of them accurate: wrong on 208 of 278 here. It now calls all 278 borderline (AT LIMIT, "may be inaccurate"), and never accurate (finding 33).
- **Scoped, the threshold is 0.34 of the scoped max speed.** AWP scoped (100 u/s): crouch-walking at 34.000000, no term; at 34.000004, 0.0043 against 0.0015 crouched; shift-walking at 52, +0.10.
- **In the air, the shot is never accurate, as the HUD says.** The weapon's `m_fAccuracyPenalty` holds the jump's inaccuracy (0.147 for an AK-47, against 0.0064 standing). A term from the vertical and horizontal speed comes on top: +0.012 near the top of a standing jump, +0.09 falling fast, +0.24 jumping at full speed. A crouch-jump near its top had no extra term but still the 0.147.
- **Just after landing, standing still isn't accurate either.** Two shots standing still after a jump had 0.148 and 0.086, 23 and 13 times the standing value: the penalty from the jump was still recovering. The HUD reads speed and ground only and calls them accurate. The demo has the penalty (`m_fAccuracyPenalty`, equal to the logged inaccuracy on both).

**Still to do:** T10, which none of the corpus demos covers (finding 9).

## Findings

1. **The keys ran 4 ticks ahead of the speed. Fixed.**
   - **Cause:** the game decodes user commands a few ticks before it shows the snapshot they produced, and the HUD showed the latest decoded keys. On a counter-strafe, the panel showed the new key about 60 ms before the speed reacted.
   - **Fix:** [`hud_keys.cpp`](../plugin/cs2-server-plugin/hud_keys.cpp) now keeps each command by its `server_tick_executed`. The HUD shows the keys of the tick on screen, which it reads from the latest simulation time among the players TrueView doesn't re-simulate.
2. **After some seeks, the keys stayed unknown for minutes. Fixed.**
   - **Cause:** the HUD cleared the key decoder on every jump of the demo tick. During one seek the tick jumps several times, the last after the game has already decoded the full commands of the snapshot it landed on. The clear then threw those away, and only deltas followed. This happened on 2 of 11 segments.
   - **Fix:** command numbers run without gaps (99.999% step by 1 here). A delta that doesn't follow its predecessor now marks the keys unknown until a full command arrives. Seeks need no special handling.
3. **The demo tick runs 2 ticks ahead of the server tick on these demos.** On 5–8% of frames, the values shown belong to the tick before or after. Every such case matched the neighbouring tick, so the values are right and only the label is off.
4. **TrueView re-simulates only the spectated player, up to 3 ticks ahead on the HLTV demos.** That shows in its simulation time, which is why the HUD takes the displayed tick from the other players. The networked speed isn't affected. The weapon was, see finding 8.
5. **`spec_player` takes a number, not a name.** A player who is dead at the seek isn't switched to. The number is the controller entity index. Run with the seek, it did nothing (finding 27).
6. **A paused match gives no movement to line up**, so such a log counts as "no data". Two segments of the first run landed in a pause and at the end of the map. The same goes for a seek into a timeout, or into the freeze time after the last round, which lasts until the recording stops (over 12,000 ticks on Nuke).
7. **`startmovie` wrote its frames into the plugin folder, which the launcher deletes. Fixed.**
   - **Cause:** under the launcher the folder is `game/csgo/cs_demo_ui/movie/`, first in CS2's search path, and the launcher removes it when CS2 closes.
   - **Fix:** the launcher now moves the recordings to `Videos\cs-demo-ui`, or `recordings` in `hud-launcher.ini`, before removing the folder.
   - **If the move fails,** the folder stays, without `server.dll` and without the `gameinfo.gi` line, and the next start tries again.
8. **On two FACEIT demos, the panel showed the next weapon for one frame, up to 8 ticks early. Fixed.**
   - **Cause:** TrueView re-simulates the spectated player from their commands at the start of each frame, and a weapon switch can show there before the demo has it. The frame's network update then puts the demo's weapon back before anything is drawn. The HUD read the weapon at frame start, in between, so the panel flicked to the next weapon for one frame and back, and sometimes showed a switch the demo never has.
   - **Scale:** on the HLTV demos the early switches came 2–3 ticks ahead, inside the comparison's tolerance. On faceit2 and faceit5 they came 5–8 ticks ahead, and 0.1–0.3% of ticks failed the weapon check. With `cl_demo_predict 0`, faceit2 passed.
   - **Fix:** [`hud_state.cpp`](../plugin/cs2-server-plugin/hud_state.cpp) notes the spectated player's active weapon right after each network update (`FRAME_NET_UPDATE_POSTDATAUPDATE_END`) and shows that one. A test build logged the weapon at every frame stage on a faceit2 segment with TrueView on: read there, it matched the reference on every tick.
9. **Every demo in the corpus has an entity update (`CSVCMsg_PacketEntities`) on every tick:** HLTV, matchmaking and FACEIT alike, all at 64 ticks. So none of them tests T10. That needs a 128-tick demo, or one recorded with a lower `tv_snapshotrate`.
10. **Crouch-walking moves at exactly the accuracy threshold, and the panel called it moving. Fixed.**
    - **Cause:** CS2's crouch-walking speed is 34% of the weapon's max speed, the same fraction as the threshold. The logs show it for the AK-47, M4A4, M4A1-S, Desert Eagle and scoped AWP: 76.5 u/s with a 225 u/s rifle. The networked speed rounds to 76.495–76.508 there, so the speed read above and below the threshold from one tick to the next, the bar flicked between green and amber, and a crouch-walking burst on matchmaking Mirage was judged "moving".
    - **Fix:** speeds up to 0.2% of the max speed above the threshold (0.45 u/s at 225) count as accurate, in the zones, the shot verdict and the comparison alike (`kHudThresholdSlackFraction` in [`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)). The game's movement inaccuracy only starts growing at the threshold, so this adds well under 1% of it. *Corrected 4 Nov 2026: it doesn't grow slowly, it jumps (finding 32). The slack is now 0.05 u/s (`kHudThresholdSlack`), the demo's precision.*
11. **The reference parser sometimes reads two ticks in one frame** and has no row for the first. The shot checks don't require a reference row on the HUD's tick, since its partner shot is a tick away.
12. **A bigger panel frame crashed the game. Fixed.**
    - **Cause:** adding a flag to each of the graph's 128 samples grew `HudPanelFrame` from 3.9 to 4.9 KB. With link-time code generation, MSVC 14.51 then put the static `publishedFrame` in read-only memory (`.rdata`, holding its default values), although the game thread copies every frame into it. The first copy was an access violation in `memcpy`, on both runs. The 3.9 KB frame had been in `.data`.
    - **Fix:** the two frames the panel hands between threads are on the heap ([`hud_panel.cpp`](../plugin/cs2-server-plugin/hud_panel.cpp)). A scan of the DLL's disassembly finds no other copy into a read-only section.
13. **The shot row's timing was a tick off on every burst. Fixed.**
    - **Cause:** above 64 frames a second, the game draws some ticks twice. A shot that shows up on the second frame of a tick belongs to the next tick: the network update that showed it also brought that tick's speed, and the reference has it there. The CSV log already moved such shots to the next row, which is why "shots found" was exact. The shot tracker took them on the tick still on screen, so "stopped N ms before" read a tick short and "too early" a tick long (18 of 18 bursts).
    - **Fix:** [`hud_state.cpp`](../plugin/cs2-server-plugin/hud_state.cpp) holds such shots for the next tick, as the log does. Now 15 of 15 on the exact tick.
14. **The line under the word didn't always add up with the numbers on screen. Fixed.** It subtracted the exact speeds and cut the result, so 156.1 against a limit of 73.1 could read "82 over limit" next to 156 and "limit 73". It now subtracts the two numbers as shown.
15. **The reference counted clicks on an empty magazine as shots. Fixed in the reference.** An AWP "fired" at 74710, 93 ticks after its fifth shot, and later 14 ticks apart (an AWP needs about 93): the player clicking with an empty magazine. The server sends `weapon_fire` for those and `m_fLastShotTime` moves, so both reference sources had them; the HUD's magazine doesn't move, so it rightly had none. 22 in MM_1, all that player's. The reference now marks them `dry` and the comparison leaves them out.
16. **Other players' shots were a tick early. Fixed.** Read at the network update, they took its demo tick, one before the tick the update brings (96 of 96 in the first run), while the shot row's were all on the reference's tick (finding 13's cause). They now go with the next frame's tick and wait on a frame that repeats its tick, like the shot row's: 90 of 90 on the exact tick.
17. **A shot on the tick of a weapon switch was lost, and sniper shots were judged unscoped. Fixed.** An AK-47 shot with a switch to a grenade on the same tick: the magazine of the weapon put away went down, but the HUD only follows the active weapon's, and the tick's limit was the grenade's (none). AWPs and scouts drop the scope on the tick they fire, so that tick's limit is the unscoped one, twice the scoped: a scoped AWP shot at 50 u/s read accurate. Now the weapon put away is read once more on a switch, and every shot is judged by the limit of the tick before, the one it was fired with, for the shot row, the tally and both sides of the comparison.
18. **Shots on a frame that repeated its tick twice were lost. Fixed.** Finding 13's fix held such shots for the next tick, but dropped them when the next frame repeated the tick again. At 110–140 fps that was rare; at 165 fps, with 2 or 3 frames a tick, 11 of 55 shots went missing (every other shot of a spray). They're now held until the tick moves on.
19. **A run's `+fps_max 40` capped the main install. Fixed in the test bench.** CS2 saves `fps_max` in the Steam account's `cs2_machine_convars.vcfg`, which the main install shares, so the test copy ran at 64 fps afterwards and the main game would have been capped. Put back to 400 (the value in the copy saved on 3 Nov). The test bench now notes and restores `fps_max` along with `engine_no_focus_sleep`.
20. **With TrueView, the spectated player's shots were counted up to 3 times on a pro demo. Fixed.** FURIA vs NaVi, Cache: 36 shots on the shot row for 12 fired, the first-shot count 97%, one verdict in 10 wrong; FACEIT and matchmaking demos were clean. The demo itself is clean (the reference parser read the magazine and `m_fLastShotTime` on every tick of the spray: one drop per shot). In the game, the state of the spectated player and of dead players' pawns goes back and forth by up to 3 ticks between network updates and frames, the weapon with it: the shot showed, then the state from before it, then the shot again, and the magazine went down, up (read as a reload ending in a shot) and down. With `cl_demo_predict 0` the same segment passed every check, which proved TrueView the cause. Now:
    - **Each shot counts once:** the detector keeps each weapon's newest last shot time counted; a reading older than that is skipped, and a drop without a newer time isn't a new shot.
    - **On its own tick:** a shot's tick is the newest reading of the weapon without it, plus one (not before the last shot time's tick, for fast playback); *since replaced by the last shot time rounded up (finding 22)*. It waits for the frame whose tick on screen (the living players' time, as for the keys) reaches it, judged by that frame's speed.
    - **The state history** skips readings a few ticks back instead of starting over, and ticks skipped are judged on the tick on screen: the network readings jumped ahead 1,310 times in 100 s, so every burst's timing was left out.

    The validation results are in the corpus re-run below.
21. **With TrueView on that demo, jumps and landings showed 2 ticks early. Fixed.** The same cause: the panel took the ground state of the newest network update, up to 3 ticks ahead of the tick on screen. 50 ticks wrong in 100 s, none with TrueView off or on the FACEIT and matchmaking demos. The ground check didn't see it: it skipped 2 ticks either side of every jump and landing. It now allows a tick, like the other checks, with a 99.9% target (clean runs are at 100%). The fix uses the networked velocity, which doesn't run ahead: in the demos it's never vertical on the ground (2.2 million ticks), and in the air it's vertical on every tick but the first of a jump or a fall. So while the spectated player's state goes back and forth, a vertical speed is in the air and none is on the ground. That first tick of a jump shows on the ground, 1 tick late (2 in 100 s). Otherwise the ground state as read is kept: it is exact, also on the landing tick, where the velocity still shows the fall.
22. **A shot's tick was the tick before on every shot fired within a tick. Fixed.** The tick came from the whole part of the weapon's `m_fLastShotTime`. But a shot fired partway through a tick shows from that tick's state on, so the whole part is the tick before. At 1x the readings, one per tick, corrected it: the newest reading without the shot, plus one. At 4x they're 2 to 8 ticks apart, so 60 of 99 shots on MM_1 were judged on the state of the tick before. With TrueView at 1x the readings misled the other way: the pawn's time can run a tick ahead of its weapon, which put 3 of molodoy's 18 shots on Cache a tick late. The tick is now the last shot time rounded up, with a margin of a float step (at least 0.01 ticks). Times on a tick come out within 0.003 ticks of it, and real fractions were at least 0.013 in, over 1,621 shots. Offline, that rule put 343 of 343 watched shots on the reference's tick: 15 logs, MM, FACEIT and 5 pro maps, 1x and 4x, TrueView on and off. The HUD at the time got 278 of them. A time on a tick (3% of shots) can't tell on its own: 95 of 101 such shots were that tick's and 6 the next's, all 6 on matchmaking. Two players fired at 671.375 s on MM_3, one shot on each of the two ticks. For those only, a reading of that tick without the shot moves it to the next, except while TrueView runs the watched player ahead. The readings no longer move any other shot. Unit tests: the old rule fails 7 of the new checks. *Corrected 4 Nov 2026: the margin was wrong, finding 31. Only a time exactly on a tick is ambiguous; a float step above one is within the next tick.*
23. **After a seek at fast playback, the round read "partial" to its end. Fixed.** The game showed 70351 to 70353, stepped back to 70349, fast-forwarded again and played on from 70354, all in the freeze time. The tally took 70349, the earliest freeze tick seen, as the round's start. That tick was a stretch of its own that the watching after it never reached. Now any freeze tick the watching since reaches is the start. MM_1 at 4x: first shots 39% (every row "partial"), then 100%.
24. **A shot on the network update where the camera switched to the shooter was lost. Fixed.** The shot row's detector takes the first reading of a new pawn as its baseline, and the background reader had just dropped that player. MM_1 at 4x: the camera went from a dead player to one firing a USP, and the first-shot count was a burst short for the rest of the round (99.09%). Now every pawn is followed in the background, the spectated one too. Its shots are kept only on that first update. A player the camera leaves goes on from an unbroken baseline.
25. **At 4x, an update spanning more than 8 ticks lost its shots. Fixed.** The magazine reader took a forward step of more than 8 ticks for a seek. At 4x the tick on screen steps 9 to 26 ticks 10 to 21 times in 100 s, while the tally counts frames up to 32 ticks apart as watched. Cache at 4x: two M4 shots of a burst in one update were missing. The reader now follows on up to 32 ticks, like the HUD's seek rule (`kHudMaxTickJump`). It allows one more shot per 4 ticks than the 5 per update before; the fastest guns fire every 4.5 ticks.
26. **The comparison lined a fast-playback log up by its demo tick. Fixed.** At 4x the state shown trails or leads the demo's tick counter by 1 to 3 ticks, frame by frame. Every networked speed matched the reference at its own `keys_tick`, but only 93% at its demo tick. So the "same tick" figures there measured the drift, and they hid finding 22, which looked like the same noise. Rows are now lined up by the tick they show (see "How it works"). The tally and the round counter keep the demo's counter with an offset of their own: -1 at 4x, against the speed's -2. On the old 4x log, same tick: speed 93.3% to 100%, keys 99.7% to 100%, ground 99.94% to 100%, the tally 14% to 84%. The shots stayed at 39%, which was finding 22. The spike check now counts only speeds the reference doesn't have within a tick: a landing from a fall was 410 u/s on both sides.
27. **`spec_player` ran before the seek landed, so the camera stayed on the default player. Fixed in the test tooling.** The test commands are queued together at the demo's start. In all 9 pro segments of the first runs the camera started on the default player (controller 4). The player asked for got 0 to 27% of the rows, only when the camera went to them after a death. The results hold for whoever was watched, the comparison uses the player in the log. `validate.ps1` now runs `spec_player` 16 ticks after the seek, from an actions file the plugin plays (`sequences.cpp`). It sits next to a hard link of the demo, so the original never gets one. Since then the camera followed the player asked for on 6,238 of 6,250 rows; the rest came before the switch.
28. **Other players' shots could be filed a tick late. Fixed.** At the update, a player's state can come a tick behind the others' (1 shot in 134 on Cache at 1x). The tally then filed the shot under the next frame's tick, a tick late. Its verdict was right, read on the shot's own tick. A shot now goes under the frame's tick minus how far its own tick is behind the newest of the players not spectated, as the shot row's shots do. *Superseded the same day by finding 30: the frame's own lead still moved at 4x.*
29. **Several shots in one network update went on the newest one's tick. Fixed.** At fast playback one update can bring two or more shots of a spray, and the weapon keeps only the newest one's `m_fLastShotTime`. The earlier shots got the newest's tick: 2 shots in about 1,100 at 4x, 4 to 6 ticks late (a MAC-10 on MM_1, an M4A4 on Cache). Now each one gets its own tick from the weapon's fire interval, read at runtime: its next attack time (`m_nNextPrimaryAttackTick` and its ratio) minus its last shot time. In the demos that gives each gun's interval exactly, to the 0.5 ms grid all of them sit on (AK-47 0.100 s, M4A4 0.090, MAC-10 0.075, Glock 0.150, AWP 1.455; 2,885 shots on MM_1). No shot comes sooner than an interval after the one before. So an earlier shot is at most one interval per later shot before the newest, and at least one interval per shot after the one counted before the update. In a spray the two bounds meet: the tick is exact. Fire held from the earliest possible tick through the newest shot is a spray too: an automatic gun fires as soon as it can, and a semi-automatic one can't fire twice with the key held. For the oldest shot, a single press of the fire key, or the tick the gun became ready with fire held, settles it. Otherwise the shot keeps the ticks it can be on, and its verdict is the one every one of those ticks gives, else unknown. Burst fire (FAMAS, Glock) and the R8 are left out: their next attack doesn't follow their shots. In game, both shots from the earlier runs landed on the reference's tick (MAC-10 at 1386.175 s, judged on its own tick; M4A4 at 1707.4327 s), and so did every split shot in the runs below. Unit tests cover both real cases and the edge cases.
30. **The first-shot tally filed shots by each frame's own lead. Fixed.** A shot went under its frame's demo tick, less how far it was behind the tick that frame showed. At 4x the state shown trails or leads the demo's counter by 1 to 3 ticks on 25 to 40% of frames, so 4 to 7% of tally shots were a tick or more off (same tick 93 to 96%). Now each shot goes on its own tick, less a steady lead: the most common difference between the tick shown and the demo's tick, one per demo tick (from its first frame) since the last seek or change of speed. Two first tries were worse and show why. The most common of the last 64 frames slid down during a state stall at 4x: a spray filed 1 to 3 ticks late, Cache tally same tick 48%. Counting every frame took in frames that repeat a tick: those already show the next tick's state, a lead one higher, about half the frames at 165 fps (Cache at 1x, 62%). Simulated offline on the four logs: one offset for every shot but the 7 on a tick. In game: tally same tick 100% at 1x (Cache 134 of 134, MM_3 156 of 156) and 99.8% at 4x (MM_1 629 of 630, Cache 530 of 530 found), every remaining miss explained. The lead at 4x is one less than at 1x (Cache 44436 against 44437), which is why it starts over when the speed changes.
31. **A shot one float step after a tick went on the tick before. Fixed.** Finding 22's margin took a time within a float step of a tick as on the tick. Late in a long match a step is 1/32 of a tick: on Nuke into overtime (shot times around 4,500 s) 6 of 66 watched shots at 1x were a tick early, 1 of 45 on Ancient at 3,072 s. The exact `m_fLastShotTime` of every gun shot in 9 demos (28,784 shots; MM, FACEIT and pro) against the tick it first shows on: a step above a tick is the next tick 110 of 110 times, a step below is that tick 114 of 114, and within a tick it is the time rounded up on 22,027 of 22,032 shots. The other 5, on MM_5, reached the demo 1 to 5 ticks late. Only a time exactly on a tick is either: that tick 787 times, the next 77. The rule is now the time rounded up, exact because the tick interval is a power of two, and the reading without the shot settles only a time exactly on a tick. The earlier figures came from times logged to 4 decimals, too coarse to show a float step.
32. **The game confirms the 0.34, and the HUD's slack above it was too wide. Fixed.** From the game's own log of 2,736 shots (results, "The game's own inaccuracy"). Moving costs accuracy above exactly 0.34 of the weapon's max speed, judged by the horizontal speed of the shot's tick, as the HUD does. But it costs at once: 0.0022 u/s over, an M4A4 shot was more than twice as inaccurate as standing. The HUD's slack, 0.002 of max speed (0.43 u/s for an AK-47), was added so crouch-walking, which moves at exactly 0.34, reads accurate. It calls shots up to 0.342 of max accurate: 23 shots in the sweeps that the game made 2 to 6 times less accurate. What the slack has to cover is how far the HUD's speed can be from the game's. The demo's `m_vecVelocity` was within 0.0205 u/s of it (2,736 shots). The networked `m_vecServerVelocity` the HUD reads was within 0.03 u/s of `m_vecVelocity` at 40 to 120 u/s, on steady ticks of two pro segments (205 ticks). So about 0.05 u/s, a ninth of today's slack. The bot demos have no `m_vecServerVelocity`, so the HUD itself wasn't played on them. The slack is now 0.05 u/s over the threshold, in the HUD (`kHudThresholdSlack` in [`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)) and the comparison alike. Against the game's log, 18 shots are still called accurate, each 0.011 u/s or less over (was 23, up to 0.23 u/s over). On the saved logs of the last 19 corpus segments, the new rule changes 36 of 148,848 ticks (0.02%, the "at the limit" ticks inside the old band) and none of their 1,016 shot verdicts or 4,777 tally verdicts. In game with the new build, MM_5's pistol round (the segment with the most such ticks) passes every check: panel text 6,085 of 6,085, threshold 100% of 3,859, shot verdicts 39 of 39 (`m4/slack`).
33. **Crouch-walking at full crouch speed is inaccurate on half the guns, and the demo can't show which shots. Fixed: borderline.** From the game's log of 278 crouch-walking shots (results, "Crouch-walking, scoped and in the air"). Full crouch speed is the threshold, 0.34 of max, give or take float rounding, and the game penalises a speed one float step over it (0.000008 u/s) as fully as finding 32 says. 16 of 32 guns always land a step over, 14 never, 2 depend on the direction. The demo's speed is 0.018 u/s coarse, so the HUD can't see the step; its 0.05 u/s slack called every such shot accurate, wrong on 208 of 278. Now a speed within the slack of the threshold either way is borderline (`HudSpeedAccuracyFor` in [`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)): the word reads AT LIMIT in yellow with "may be inaccurate", a shot gets the verdict AT LIMIT with no timing, the graph marks it with a yellow "=", and the first-shot count leaves it out as it does an unknown one. The comparison (`compare_reference.py`) has the same three states. Against the game's log of every G2 run (3,176 shots), the HUD now calls no shot accurate that the game penalised (226 before: these 208 and 18 in the sweeps); 310 read borderline, of which the game penalised 226 and not 84. A per-gun answer from this run's table would say more for 30 of the 32 guns, but rests on one run and float rounding that a game update can move. In game with the new build, the three saved segments with the most ticks in the band pass every check (`m4/borderline`): Mirage 112247 p7, FACEIT 3 21563 p1 and MM_1 45084 p7 at 1x, panel text 21,637 of 21,637 ticks, shot verdicts 141 of 141, first shots 11,356 of 11,356 ticks. The word read AT LIMIT on 238 ticks, and 24 shots were borderline, all later shots of three crouch-walking AK-47 sprays (logged at 73.084 to 73.114 against 73.1). Their bursts' first shots were accurate or moving, so the shot row's AT LIMIT was seen only in the unit tests and the preview.
34. **Standing still just after landing isn't accurate. Open.** The jump's inaccuracy stays in the weapon's `m_fAccuracyPenalty` after landing and recovers over about a second: an AK-47 standing still on the ground shot at 23 and 13 times its standing inaccuracy. The HUD judges speed and ground only and calls such shots accurate. The demo has the penalty, equal to the game's logged inaccuracy on both shots, so the whole-shot verdict (measurement spec G6) can use it.
35. **The graph's key lanes ran a tick early on 7% of ticks. Fixed.** The graph kept the last frame of each tick, and at 135 fps and up a later frame can already hold the next tick's keys and weapon, never its speed. On FURIA vs NaVi (Ancient), the graph's stored keys matched the demo on 1,638 of 1,760 ticks, the per-tick log (each tick's first frame, what these checks use) on 1,821 of 1,821. The graph now keeps the first frame. Found while checking the graph a seek rebuilds ([history.md](history.md)) against the one watching leaves: after the fix the two agree on every key.
36. **The graph after a seek is the one watching leaves. New, 5 Nov 2026.** A seek or a switch of player used to start the graph empty. It's now rebuilt from what was watched in the last 32 seconds and from a history file the launcher writes while CS2 starts ([history.md](history.md)). Rebuilt from what was watched, it matched what was on screen bit for bit on 2,422 of 2,422 ticks. From the file, it matched a run that watched straight through on 4,433 of 4,480 ticks, at 4x on 2,548 of 2,560, and through the launcher on 638 of 640. Every other tick is a weapon switch, where watching takes the new weapon a tick early (finding 8), or a frame the watching run dropped. Shot markers and the shot row matched on every rebuild, and every rebuilt speed agrees with the reference parser.
37. **A hit's slowdown read as the player's own stop. New, 5 Nov 2026: hit marks and "tagged".** A tester filmed a shot the shot row called "stopped 219 ms before" that came right after an enemy's hit cut his speed. CS2 slows a hit player through the pawn's `m_flVelocityModifier`: the hit sets it to 0.2 to 0.9, the speed is capped at that fraction of the weapon's max speed, and it recovers 0.00625 a tick. Over the 17 corpus demos, every player (`tools/measure_hits.py`, `validation/hits.json`, from `tools/reference -hurts`): every one of 6,441 drops of the modifier came 0 to 2 ticks after a `player_hurt` event for that player (2 ticks 5,832 times, 1 tick 600, same tick 9), none without one. Where the new cap was under the speed before, the speed was cut on the drop's own tick in 2,640 of 2,642 hits, and on the ground the speed stayed at or under modifier x max speed on 232,730 of 232,732 ticks with the modifier below 1 (15 demos; the two G2 demos have no networked velocity). The 2 exceptions are hits within a tick: the speed fell 149 and 156 u/s on the drop's tick and the last 2 to 22 u/s on the next. Of the non-fatal bullet hits, 5,646 dropped it, 35 didn't because the player died within 3 ticks, 43 because their modifier was already lower, 1 unexplained. Fire (946), falls (57) and the bomb (29) never drop it; HE, knife, smoke and flash impacts do. The damage itself (`m_iHealth`, `m_flTimeOfLastInjury`, the event) is 2 ticks before the cut, so the HUD marks the drop of the modifier ([`hud_hits.h`](../plugin/cs2-server-plugin/hud_hits.h)): a pink drop with an impact mark on the graph, and an accurate shot whose accurate stretch began on a hit's tick says "tagged N ms before" (6.6% of accurate first shots in the corpus: matchmaking 6.7%, FACEIT 6.3%, pro 6.9%). The history file carries the flag (version 2), so a seek keeps the marks.
    - **First in-game run: 80 false hits on a pro demo.** Read at frame start, the modifier was a tick off on 1% of ticks (TrueView), so the HUD reads it at the network update. Even there, on FURIA vs NaVi TrueView hands over a state 2 or 3 ticks ahead every few ticks, then the real one, and compared tick to tick each step back read as a drop: "hits real" 13 of 93. Every reading lies on the recovery line of its own state tick, so a hit is now a reading below the line through the newest reading and below the reading of the state before it (some hits hold the modifier still for a few ticks, MM_1 100986, which isn't a new cut). The unit tests replay that run's readings.
    - **In game with the fix** (`m4/hits`, 5 segments of FURIA vs NaVi Ancient and MM_2, one at 0.25x, the build's DLL `DFD30D89`): hits real, hits found and hit cause 22 of 22, every one on its tick; hit stop ("tagged" exactly when the reference's own accurate stretch starts on a drop) 10 of 10; timing text 15 of 15; every earlier check still passes but glide (finding 38). After a seek forward past three more hits, the graph rebuilt from the history file had hits on the reference's 4 ticks and nothing else, and the shot row still said "tagged".
38. **In slow motion the word reads IN AIR a fraction of a tick early. Open.** At 0.25x a tick gets about 13 frames, and its later frames can already hold the next tick's ground state (the network update arrived; HudSpeedHistory keeps each tick's first frame for the same reason). The per-tick log is right (ground 944 of 944, same tick), but the glide check judges every frame: 59 of 10,812 frames on 8 ticks, each a jump, a landing or the death, read the next tick's ground state while the speed still glided. Not seen in the earlier slow-motion runs (MM_2 at 0.25x, 5 Nov 2026, is the first with a jump in it); unrelated to the hit marks, which take such a frame's hit to the next tick.
