# Measurement spec

What each thing on the panel means, where the HUD gets it, what checks it, and how close it has to be. [validation.md](validation.md) has how the checks run and their results; this page says what they should prove.

**Status, 4 Nov 2026:** first version written from the code at `64e49fb`, kept up to date since. 15 things on the panel. 12 are checked against an independent source, 1 for consistency only, and 2 aren't checked at all. The limit, state word, shot verdict, shot timing and first shots share one assumption with the HUD, the 0.34, which the game's own per-shot log now confirms (G2, 4 Nov 2026). The gaps are listed at the end, each with how to close it. G1, G3, G4, G5, G10, G12, G13, G14 and G15 are closed (G15 accepting what's left at fast playback), G2 mostly.

## Rules

1. **Truth is what the game computed for that tick.** Today the stand-in is the demo, read by a second parser ([demoinfocs](../tools/reference/main.go)). Where the demo can't say what the game did (spread, sub-tick timing), truth needs the game's own values: a ground-truth session (gap G2).
2. **A check is only independent if it shares nothing with the HUD.** Not code, not tables, not constants. A check that takes a number from the HUD's log to judge the reference proves the HUD agrees with itself.
3. **Everything shown belongs to one tick**, and the panel knows which. The log records that tick next to every value.
4. **Unknown is shown as unknown,** never as a default that looks like data.
5. **One rule, one implementation.** Two pieces of code computing the same thing will drift apart.
6. **Every mismatch gets a cause.** A pass rate below 100% is a list of cases to explain, not a margin.

## What the panel shows

| # | Shown | Checked against | Status |
| --- | --- | --- | --- |
| 1 | Weapon name | Reference active weapon | Independent |
| 2 | "scoped" | Reference scope flag (T4) | Independent |
| 3 | Limit ("limit 77", the bar's mark) | 0.34 of the max speed measured from demos | Independent max speed; 0.34 shared (G2) |
| 4 | Speed (the large number) | Reference `m_vecVelocity` | Independent code, same demo field |
| 5 | State word, its colour, the bar colour | Reference speed against its own limit, reference ground flag | Independent; 0.34 shared (G2) |
| 6 | Distance ("12 under limit", "at the limit") | Follows from the speed, limit and ground state shown ("panel text") | Consistency only: the inputs are checked by 3 to 5 |
| 7 | Bar fill | Nothing (drawing) | **Not checked** (G11) |
| 8 | Speed graph | As 4, per tick | Independent, drawing not checked |
| 9 | Key lanes (W, A, S, D, WALK, DUCK) and the keyboard row | Reference user commands | Independent |
| 10 | Shot markers | Reference `weapon_fire` events | Independent |
| 11 | Shot verdict (ACCURATE, MOVING, IN AIR, UNKNOWN) | Reference speed against its own limit of the tick before | Independent; 0.34 shared (G2, G6) |
| 12 | Shot timing ("stopped 47 ms before", "tagged 47 ms before", "31 ms too early") | Worked out from the reference's own speed, limit and ground flag; "tagged" from its velocity modifier | Independent; 0.34 shared (G2) |
| 13 | Shot details (speed at the shot, "1st of 4", "1.2 s ago") | Nothing | **Not checked** |
| 14 | First shots ("3/4 round · 21/30 demo", "partial", the 12 squares) | Reference shots, verdicts and round starts, over the stretches watched | Independent; 0.34 shared (G2) |
| 15 | Slow-motion glide (speed between two ticks) | Reference speeds of the two ticks, per frame | Independent |
| 16 | Hit marks (the impact burst and pink drop on the graph) | Reference `m_flVelocityModifier`, and the server's `player_hurt` events | Independent; the events aren't read by the HUD at all |

## Each value

### 1. Weapon name

- **Means:** the spectated player's active weapon on the tick shown.
- **Source:** the active weapon handle, read right after the network update (`FRAME_NET_UPDATE_POSTDATAUPDATE_END`, finding 8), class name to display name in [`hud_panel_model.cpp`](../plugin/cs2-server-plugin/hud_panel_model.cpp). Knife skins show "Knife".
- **Tolerance:** 100%, ignoring 2 ticks either side of a switch.

### 2. Scoped

- **Means:** the player is scoped in on the tick shown.
- **Source:** the pawn's `m_bIsScoped`.
- **Tolerance:** 100%.

### 3. Limit

- **Means:** the highest speed at which moving adds no inaccuracy, for this weapon in its current mode.
- **Source:** `0.34 × m_flMaxSpeed`. The max speed comes from [`hud_weapon_speeds.generated.h`](../plugin/cs2-server-plugin/hud_weapon_speeds.generated.h), generated from the game's `weapons.vdata` (GameTracking-CS2), looked up by item definition index; the mode from `m_weaponMode` or `m_bIsScoped` ([`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)). 0.34 is CS:GO's value; Valve never published CS2's, but the game's own per-shot log confirms it (G2).
- **Shown:** rounded to the nearest unit.
- **Tolerance:** exact to the game's own value.
- **Checked:** the comparison's "limit" check, 100% of ticks within 0.01 u/s. Its max speeds come from [`validation/weapon_speeds.json`](../validation/weapon_speeds.json): the speed players settle at running with each weapon, measured from the corpus by [`tools/measure_weapon_speeds.py`](../tools/measure_weapon_speeds.py). They match the table for all 52 weapon, mode and scope combinations with enough running. 12 weapons and the scoped SCAR-20 have too little running or none, and are checked against the game's data only ([validation.md](validation.md)). The game's own per-shot log confirms 0.34 for CS2, against the weapon's max speed for its mode (G2, finding 32).

### 4. Speed

- **Means:** the player's horizontal speed on the tick shown, in units per second.
- **Source:** the horizontal length of the networked `m_vecServerVelocity`; on demos without it, position change over at least 6 ticks ([`hud_velocity.h`](../plugin/cs2-server-plugin/hud_velocity.h)).
- **Shown:** rounded to the nearest unit. In slow motion, blended between the tick before and this one (15).
- **Tolerance:** 1 u/s or 1% (networked), 3% (position change), on at least 99% of ticks. No tick above 400 u/s.
- **Checked:** against the reference's `m_vecVelocity`. That's independent code reading the same demo field, so it proves the HUD reads the field correctly. That the field is what the game uses for spread is checked by G2 (finding 32): the game's speed at each shot is the demo's `m_vecVelocity` of the shot's tick, within 0.0205 u/s.

### 5. State word and colours

- **Means:** ACCURATE when on the ground under the limit; AT LIMIT ("may be inaccurate") within 0.05 u/s of it either way; MOVING when on the ground above it; IN AIR when not on the ground; SPEED for weapons without a limit (knife, grenades, C4, Zeus). Green, yellow, amber, red.
- **Source:** the ground flag is `m_hGroundEntity` being set. The speed rule is `HudSpeedAccuracyFor` in [`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h): the band of 0.05 u/s either side is the demo's precision (validation.md, findings 10 and 32), and the game's own side of the limit there is a float step the demo can't show (finding 33). Borderline shots get the verdict AT LIMIT, with no timing, left out of the first-shot count.
- **Tolerance:** at least 99.5% agreement, ignoring 1 tick either side of a crossing, jump or landing.
- **Checked:** the reference's speed and ground flag, against the reference's own limit (3).
- **Unknown:** when the ground flag can't be read (a field a CS2 update renamed), the word reads UNKNOWN in grey, the line "ground state unknown", and shots get the verdict UNKNOWN, with no timing, left out of the first-shot count (G5, closed). Checked in game with the flag forced unknown (`validate.ps1 -ForceGroundUnknown`).
- **Open:** a player on a ladder should have no ground entity, so would read IN AIR; not yet seen in a log (G7).

### 6. Distance to the limit

- **Means:** how far the speed is from the limit, in whole units.
- **Source:** `HudFormatLimitDistance` in [`hud_panel_model.cpp`](../plugin/cs2-server-plugin/hud_panel_model.cpp), from the word. Accurate: "N under limit", or "just under limit" within 1 unit. At the limit: "may be inaccurate". Moving: "N over limit", or "just over limit" within 1 unit. Whole units cut towards the limit, so "N" means at least N. An accurate speed never reads "over", a moving one never "under" (G14, fixed).
- **Checked:** "panel text": the logged word and line follow from the logged speed, limit and ground state, through a separate Python version of both rules.

### 7 and 8. Bar and graph

- **Means:** speed as a share of the weapon's max speed, the limit marked; the last 128 ticks of it, with shots on the curve.
- **Source:** as 3 and 4. Weapons without a limit use 250 u/s as the scale.
- **Checked:** the numbers are (4); what's drawn isn't (G11).

### 9. Keys

- **Means:** the keys of the user command the server ran on the tick shown.
- **Source:** each command kept by its `server_tick_executed` ([`hud_keys.cpp`](../plugin/cs2-server-plugin/hud_keys.cpp), finding 1).
- **Tolerance:** at least 99% per key for W, A, S, D, crouch, walk and jump; fire at least 95%. Keys from the same tick as the speed, within 1 tick.
- **Undrawn ticks:** a tick the game drew no frame on gets its keys from the decoder, which keeps each player's last 64 ticks, and a faint mark under the graph; its speed was never read, so the curve passes over it (G13, closed). Checked as "filled keys": 100% of 4,355 such ticks at 4x. Only when the decoder has nothing for that tick do the lanes hold the keys before, for up to 4 ticks.

### 10. Shots

- **Means:** each gun shot the spectated player fired, on its tick.
- **Source:** the active weapon's `m_iClip1` going down, read after the network update ([`hud_shots.h`](../plugin/cs2-server-plugin/hud_shots.h)).
- **Tolerance:** at least 99% found and 99% real, within 2 ticks, paired one to one.
- **Checked:** against `weapon_fire` game events, which the HUD doesn't use. Coverage is 15 segments, 274 shots (G8 lists weapons not seen).

### 11. Shot verdict

- **Means:** today, "fired on the ground at or below the limit". That's accurate **speed**, not an accurate **shot**: it leaves out recoil not yet recovered, the penalty after landing (`m_fAccuracyPenalty`), and standing against crouching (G6).
- **Fast playback:** when the game skipped the shot's tick, the verdict comes from the readings around it, only when they prove it; else UNKNOWN, "tick skipped, play slower" (G15).
- **Source:** the same rule as 5: the speed and ground state at the shot's tick, the limit of the tick before. That's the weapon and scope the shot was fired with: snipers drop the scope on the tick they fire, and a player can switch weapons on it (validation.md, finding 17).
- **Tolerance:** at least 99% of paired shots, ignoring shots 1 tick from a change.
- **Checked:** against the reference's own limit (3). The ignored shots are the close counter-strafes the HUD is for (G9).

### 12. Shot timing

- **Means:** for an accurate shot, how long the player had been accurate when they fired; for a moving shot, how long until they became accurate. Whole ticks times the tick length (15.6 ms at 64 ticks).
- **Source:** `HudShotTracker` ([`hud_shots.cpp`](../plugin/cs2-server-plugin/hud_shots.cpp)).
- **Tolerance:** exact, in ticks.
- **Checked:** "shot timing" and "timing text". The log carries the shot row's ticks and text (`burst_tick`, `timing_ticks`, `timing_text`). The comparison works the ticks out from the reference alone, from the reference's own shot tick, and the text from the ticks with a separate Python version of the formatter. 15 of 15 bursts on the exact tick (validation.md), after finding 13.
- **One formatter:** the graph's label and the shot row both use `HudFormatShotTiming` (G10, fixed; the label used to say "31 ms early" and "stopped 1500 ms before").
- **"tagged":** an accurate shot whose accurate stretch began on a tick the player was hit (16) says "tagged 47 ms before": the hit cut the speed under the limit, the player didn't stop. Pink, and the graph's band for it is pink with no label (the user's call). Checked by "hit stop": the log's `burst_by_hit` against whether the reference's own stretch starts on a drop of its modifier; the text by "timing text".

### 13. Shot details

- **Means:** the speed when the burst's first shot was fired, how many shots the burst had, and how long ago it was.
- **Source:** a burst is shots less than 16 ticks (250 ms) apart.
- **Open:** a rifle takes longer than 250 ms to recover from a spray, so the "first shot" of a burst may not be a fresh first shot (G6).

### 14. First shots

- **Means:** the spectated player's accurate first shots out of all their bursts: this round ("3/4 round"), then the demo so far ("21/30 demo"), and the verdicts of their last 12 bursts.
- **Source:** [`hud_tally.h`](../plugin/cs2-server-plugin/hud_tally.h). Every player's shots are kept for the whole demo, the spectated one's from the shot row and everyone else's read at each network update, so switching players or seeking back keeps them, and a shot watched twice counts once. Rounds come from the game rules' `m_nRoundStartCount`. A burst counts only when the 250 ms before its first shot were watched. Counts go up to the tick shown.
- **"partial":** part of the round up to the tick shown wasn't watched (a seek past it, fast-forward), so bursts may be missing. Watching from the round's start, or from inside its freeze time, is complete.
- **Checked:** "first shots" (validation.md), and every player's shots through "tally found", "tally real", "tally verdict" and "tally speed"; the round counter through "round".
- **Fast playback:** shots on ticks the game didn't read count only with a proven verdict (G15); the count was 98.75% right at 4x, accepted.

### 15. Slow-motion glide

- **Means:** below 0.5x, the number, word and bar glide from the previous tick's speed to this one's, like the game's own view (`598f195`).
- **Checked:** "glide": `hud-frames.csv` has a row per frame in slow motion with the drawn speed, word and line. Every frame's speed lies between the reference's speeds of the tick before and the tick shown, and the word and line follow from it: 9,978 of 9,978 frames at 0.1x. The word and the line under it follow the blended speed. A blend of two speeds under the limit is under it too, so the word only changes between two ticks that are on different sides of the limit.

### 16. Hit marks

- **Means:** the spectated player was hit on this tick, and the hit cut their speed ("tagging"). The graph draws the drop into that tick in pink with a small impact burst on it.
- **Source:** the pawn's `m_flVelocityModifier`, read when a network update ends ([`hud_hits.h`](../plugin/cs2-server-plugin/hud_hits.h)): a hit sets it between 0.2 and 0.9, the speed is capped at that fraction of the weapon's max speed, and it recovers 0.00625 a tick. A tick is a hit when it's lower than on the tick before.
- **Why this field:** over the corpus (validation.md, finding 37), every drop of it follows a `player_hurt` event for that player by 0 to 2 ticks, and the speed is cut on the drop's own tick. The damage itself (`m_iHealth`, `m_flTimeOfLastInjury`, the event) comes 2 ticks before the cut, and fire, falls and the bomb hurt without slowing. The drop is the slowdown.
- **Checked:** "hits real", "hits found" (every HUD hit is a reference drop and the other way round, within a tick) and "hit cause" (every HUD hit has a `player_hurt` 0 to 3 ticks before, from `tools/reference -hurts`). After a seek, the graph's hits come from the history file's hit flag (version 2), checked against the reference: the file's hits are the reference's drops, tick for tick, on both demos tested. In game (validation.md, finding 37): 22 of 22 hits on their tick, each with its `player_hurt`, at 1x and 0.25x; after a seek, the rebuilt graph's hits on the reference's 4 ticks.

## Gaps

Ordered by how much they could hide. "Offline" means it doesn't need CS2.

| Gap | What | How to close | Needs |
| --- | --- | --- | --- |
| G1 | ~~The limit isn't checked, and the threshold and verdict checks use the HUD's own limit~~ | **Closed 3 Nov 2026.** Max speeds measured from the corpus match the table on all 52 measured combinations; the comparison judges the reference with them and checks the HUD's limit. Left: 12 weapons and the scoped SCAR-20 with too little running in the corpus | Done |
| G2 | ~~0.34, 0.95 and "horizontal speed" are CS:GO values, never checked in CS2. Same for the sub-tick question: is spread judged at the tick or at the shot's moment within it?~~ | **Mostly closed 4 Nov 2026** ([validation.md](validation.md), finding 32): the game's own inaccuracy for 2,736 shots from a local dedicated server. Moving costs accuracy above exactly 0.34 of the weapon's max speed, judged by the horizontal speed of the shot's tick. The HUD's slack, 0.002 of max speed, called shots up to 0.342 accurate that the game doesn't; now 0.05 u/s, the demo's precision. Crouch-walking, scoped and air shots, played on the same server (finding 33): at full crouch speed the game's speed is on the threshold or one float step over, and over is penalised; the demo can't show which, so the HUD now says AT LIMIT within 0.05 u/s either way. Open: the jump's penalty after landing (finding 34, G6) | Done |
| G3 | ~~Shot timing isn't logged or checked~~ | **Closed 3 Nov 2026.** Logged and checked; found and fixed every burst being a tick off (finding 13). Left: frame rates well under 64 fps | Done |
| G4 | ~~The slow-motion glide isn't logged, and its check predates it~~ | **Closed 3 Nov 2026.** Per-frame log and the "glide" check, 100% at 0.1x | Done |
| G5 | ~~An unknown ground flag counts as on the ground~~ | **Closed 4 Nov 2026.** The word, line and verdicts say UNKNOWN; checked in game with the flag forced unknown | Done |
| G6 | The verdict judges speed only | Decide: rename it ("speed OK"), or also use `m_fAccuracyPenalty` and recoil recovery, checked against G2's spread | Decision |
| G7 | Ladders read as IN AIR | Find ladder ticks in the corpus (move type in the reference); decide what to show | Offline |
| G8 | Shots and verdicts are covered for few weapons and situations | A coverage table from the reference: ticks and shots per weapon, mode and situation, flagging thin ones | Offline |
| G9 | Ticks and shots next to a crossing are left out of the checks | Score them separately, at the same-tick standard | Offline |
| G10 | ~~The accuracy rule and the timing text each have two implementations~~ | **Closed 3 Nov 2026.** The word, its colour and the graph's colour use `HudSpeedAccuracyFor` like the shot verdicts (`HudLiveStateFor`); the graph's label uses the shot row's formatter | Done |
| G11 | What's drawn isn't checked | Reference images of [`tools/hud_preview`](../tools/hud_preview) for fixed frames, compared in CI | Offline |
| G12 | ~~First shots resets on every seek and player change~~ | **Closed 4 Nov 2026.** Per round and per player, with the demo so far and "partial"; checked against the reference's shots, verdicts and round starts. Found findings 15 to 17 on the way | Done |
| G13 | ~~Key lanes fill ticks without a frame with the previous tick's keys~~ | **Closed 4 Nov 2026.** Their keys come from the decoder, marked under the graph, logged and checked ("filled keys") | Done |
| G14 | ~~"at the limit" can show next to MOVING~~ | **Closed 3 Nov 2026.** The line follows the word: "just over limit" when moving under a unit over | Done |
| G15 | ~~Above 1x a shot takes the frame's tick and speed, up to 3 ticks late~~ | **Closed 4 Nov 2026.** Shots land on their own tick (`m_fLastShotTime`); a tick the game didn't read gets a verdict only when the readings around it prove it, else UNKNOWN, and no timing. 4x: verdicts 80 of 80 and 349 of 349. The rest at fast playback is accepted (validation.md) | Done |

Also: runs before 3 Nov 2026, 21:00 had a log row for only about half the ticks, because CS2 slept while unfocused (validation.md, Eligible ticks). The test bench now turns that sleep off, and runs log every tick.
