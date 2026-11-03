# Validation (M4)

The HUD's numbers are checked against an independent demo parser, tick by tick. This page covers how that works, how to run it, and the results so far.

**Status, 3 Nov 2026:** **All 15 demos that play on today's CS2 pass every criterion:** 5 HLTV, 5 matchmaking and 5 FACEIT. That's 64 segments and 217,102 eligible ticks, after three fixes this work found (see Findings). The three newest ran on CS2 1.41.9.5, the others on 1.41.9.4.
- **Corpus:** complete. The HLTV, matchmaking and FACEIT quotas are met; POV and pre-14089 demos were dropped (see Corpus).
- **Tests:** T3, T5 and T6 are done. T8 and T10 are partly done.

## How it works

1. **Reference.** [`tools/reference`](../tools/reference/main.go) reads the demo with [demoinfocs-golang](https://github.com/markus-wa/demoinfocs-golang) `v6.0.0-rc.1` (pinned in `go.sum`). It writes one row per server tick and player:
   - position, and velocity: the networked `m_vecVelocity`, or position deltas on demos older than protocol 14089;
   - weapon, weapon mode, scope state and accuracy penalty;
   - the keys of the user command the server ran on that tick.
2. **In-game log.** [`tools/testbench.ps1`](../tools/testbench.ps1) `-Csv` plays the demo in the separate CS2 copy with `HUD_CSV=1`. The plugin writes `hud-ticks.csv`: one row per demo tick shown, for the watched player, with exactly what the panel shows.
3. **Comparison.** [`tools/compare_reference.py`](../tools/compare_reference.py) joins the two on player and server tick and applies the plan's pass criteria:

   | Check | Pass |
   | --- | --- |
   | Speed | Within 1 u/s or 1% (networked) / 3% (position deltas) on at least 99% of eligible ticks |
   | Above or below the accuracy threshold | At least 99.5% agreement, ignoring 1 tick either side of a crossing |
   | Weapon | 100%, ignoring 2 ticks either side of a switch |
   | Keys | At least 99% per key for W, A, S, D, crouch, walk and jump; fire at least 95% |
   | Key timing | The keys shown belong to the same tick as the speed shown, within 1 tick |
   | Spikes | No tick above 400 u/s |

   Eligible ticks: the playback isn't paused or fast-forwarding; the player has been alive for 16 ticks; and the tick is 32 ticks clear of a seek.

[`tools/validate.ps1`](../tools/validate.ps1) runs all three for one demo. Each segment seeks to a demo tick, optionally spectates a player, logs for a set time, and the comparison runs over all segments.

### Timing

- **The game's demo tick runs a fixed number of ticks ahead of the server tick:** 2 on these demos. The comparison finds the offset per log, from ticks where the player moves. A player standing still matches every offset.
- **On about 5% of frames, the values shown are one tick earlier or later than the demo tick says.** They're the right values, labelled one tick off. Matches within one tick count, and the strict same-tick figure is reported beside them.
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

- **Segments:** a segment is `tick:player`, where the player is a number for `spec_player`, 1 to 10. Names don't work: the game reads them as 0. A player who is dead at that tick isn't switched to, so seek to a round start; the reference's `freezetime` column shows where rounds begin.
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

**T3, TrueView:** the same round (Ancient 56243) with `cl_demo_predict 0` and then `2`. Both pass every check: speed 100% on 3,073 and 2,912 ticks, keys from the same tick. The default (1) is the runs above. The HUD matches the reference in every TrueView mode.

**T6, accuracy penalty:** the HUD reads `m_fAccuracyPenalty` on every tick with a gun (18,638 ticks).
- It matches the reference within 0.001 on 99% of ticks, with a median difference of 0.0003.
- It rises while firing: median 0.014–0.016, against 0.0064 otherwise.
- It's usable as a secondary gauge.

**T5, keys after seeks:** all 14 NaVi vs Falcons segments with the fixed build, the 12 FURIA vs NaVi ones, and all 40 matchmaking and FACEIT segments had keys from the first tick after the seek, on at least 99.9% of ticks.

**T8, capture:** `startmovie` frames show the game's own interface but not the panel. A capture of the presented window does show it, so OBS Game Capture should too, but OBS hasn't been tested. The launcher now keeps `startmovie` recordings (finding 7).

**Still to do:** T10, which none of the corpus demos covers (finding 9), and OBS for T8.

## Findings

1. **The keys ran 4 ticks ahead of the speed. Fixed.**
   - **Cause:** the game decodes user commands a few ticks before it shows the snapshot they produced, and the HUD showed the latest decoded keys. On a counter-strafe, the panel showed the new key about 60 ms before the speed reacted.
   - **Fix:** [`hud_keys.cpp`](../plugin/cs2-server-plugin/hud_keys.cpp) now keeps each command by its `server_tick_executed`. The HUD shows the keys of the tick on screen, which it reads from the latest simulation time among the players TrueView doesn't re-simulate.
2. **After some seeks, the keys stayed unknown for minutes. Fixed.**
   - **Cause:** the HUD cleared the key decoder on every jump of the demo tick. During one seek the tick jumps several times, the last after the game has already decoded the full commands of the snapshot it landed on. The clear then threw those away, and only deltas followed. This happened on 2 of 11 segments.
   - **Fix:** command numbers run without gaps (99.999% step by 1 here). A delta that doesn't follow its predecessor now marks the keys unknown until a full command arrives. Seeks need no special handling.
3. **The demo tick runs 2 ticks ahead of the server tick on these demos.** On 5–8% of frames, the values shown belong to the tick before or after. Every such case matched the neighbouring tick, so the values are right and only the label is off.
4. **TrueView re-simulates only the spectated player, up to 3 ticks ahead on the HLTV demos.** That shows in its simulation time, which is why the HUD takes the displayed tick from the other players. The networked speed isn't affected. The weapon was, see finding 8.
5. **`spec_player` takes a number, not a name.** A player who is dead at the seek isn't switched to.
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
