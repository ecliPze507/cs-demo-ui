# The graph after a seek

After any seek (replay buttons, CS2's timeline, a round skip, a switch of player), the panel rebuilds the seconds before the tick it lands on, as if watched: speed curve, key lanes, shot markers, shaded gap and shot row. These used to start empty.

Two sources:

1. **What was watched.** The plugin keeps what the panel took, tick by tick, for the last 32 seconds (2,048 ticks at 64/s), across seeks ([`hud_history_store.h`](../plugin/cs2-server-plugin/hud_history_store.h), `HudRetention`). A seek back into that window gets it back exactly: the graph's samples and the shot tracker's calls are replayed in order, so markers, the last burst and its timing come out as they were.
2. **The history file.** `hud-launcher.exe` runs `hud-history.exe` (next to it) in the background while CS2 loads. It reads the demo once (about 15 s for a 450 MB demo) and writes every player's state on every tick to a file the plugin reads. Any seek (forward, back past 32 s, into an unwatched part) or switch of player then has the 10 seconds before it.

Once lined up, the file takes priority. Watched ticks fill only ticks it lacks, or everything without a file. The file has the demo's own value on every tick; watched ticks right after a seek don't, because CS2 drops a frame or two there and shows the tick before's state.

## How the file is made and read

[`tools/history`](../tools/history/main.go) uses the validation's parser (demoinfocs-golang, pinned) and reads the fields the plugin reads from the game:

- the pawn's networked velocity (`m_vecVelocity` in the demo; CS2 decodes it into the `m_vecServerVelocity` the HUD reads);
- `m_hGroundEntity`, `m_lifeState`, `m_bIsScoped`;
- the active weapon's item definition index and `m_weaponMode`;
- the keys of the user command the server ran on the tick;
- the tick's gun shots: the game's own record of each one, the server's FireBullets temp entity (`CMsgTEFireBullets`, [validation.md](validation.md) finding 40), with what the HUD judges it by in a shot table (version 5, below). A demo without any keeps the server's `weapon_fire` events minus empty-magazine clicks, as in `tools/reference`.

Format ([`format.go`](../tools/history/format.go), [`hud_history_file.h`](../plugin/cs2-server-plugin/hud_history_file.h)): raw, 28 bytes per player and tick; 70 MB for a 66-minute HLTV map (10 players, 252,000 ticks). Version 2 (5 Nov 2026) adds two hit flag bits: whether the velocity modifier was read on the tick and the one before, and whether it dropped ([`hud_hits.h`](../plugin/cs2-server-plugin/hud_hits.h)). The plugin still reads version 1 files (no hits). Version 3 (5 Nov 2026) flags the records in the match (bit 6): not warmup, and from the first round's end of freeze time on, as `tools/shotreport` counts. The plugin reads version 1 and 2 files as all in the match. Version 4 (5 Nov 2026) adds the stance (bits 6 and 7 of the state byte): the pawn's `FL_DUCKING`, which the burst rule times a gun's recovery by ([`hud_recovery.h`](../plugin/cs2-server-plugin/hud_recovery.h)). Older files read as standing. Version 5 (5 Nov 2026) adds the shot table (below); the plugin reads versions 1 to 4 with each record's shot count and no table. Version 6 (6 Nov 2026) adds the kill table (below) and grows the header to 104 bytes; the plugin reads versions 1 to 5 without kills. Version 7 (7 Nov 2026) adds shot flag bit 3, the shot did damage to an enemy; the plugin reads older files without it (no white lines). Version 8 (7 Nov 2026) adds the velocity modifier to each record (4 bytes, with record flag bit 7: read on the tick), TAGGED's value on the player's own tick ([validation.md](validation.md) finding 55); the plugin reads older files' 24-byte records and takes that value from its live readings. Version 9 (8 Nov 2026) adds the kick table (below) and grows the header to 112 bytes; the plugin reads versions 1 to 8 without kicks.

### The shot table (version 5)

Every gun shot as the game recorded it, so the HUD judges a shot by the game's own values after a seek too ([measurement-spec.md](measurement-spec.md): verdict by the record's movement term, fresh penalties, the punch mark). The shots are the FireBullets records: one per trigger pull, on the tick the record arrives with (the shot's tick: the report's tick on 48,637 of 48,637 shots), the shooter from the record's pawn handle. So the table has the shots fired on the tick the shooter died (the gun drops in the same update, so `weapon_fire` and `m_fLastShotTime` lose them) and a Glock burst's second and third bullets, and no clicks on an empty magazine. A record's `shots` count is the table's for its player and tick; header flag bit 1 (`flagShotTable`) says so. The writer checks it, and that the table is sorted, before writing.

The record arrives in the shot tick's packet ahead of that tick's entity update, so what the tool reads on arrival is the tick before's state and what it reads at the frame's end the shot tick's.

Header bytes 88–91: entry count; 92–95: entry size, 80. The table starts at headerSize + playerCount × playerEntrySize + playerCount × tickCount × recordSize. Entries sorted by tick, then player; little-endian, NaN unknown:

| Offset | Type | Field | Source |
| --- | --- | --- | --- |
| 0 | u32 | player | index into the player table |
| 4 | i32 | tick | demo tick, as the records |
| 8 | u16 | item definition | the record's `item_def_index` |
| 10 | u16 | flags | bit 0: the record had `Extra` (matchmaking); bit 1: the shooter's pawn was dead at the end of the tick (`m_lifeState`, `m_iHealth`); bit 2: the record's `mode` is 1 (the gun's secondary mode as fired: scoped, burst, silencer off; the Dual Berettas' hand), the mode Rule F judges the shot in; bit 3 (version 7): the shot took health from an enemy, by the shot report's pairing of `player_hurt` events with shots (a gun's, on the shot's tick or up to 2 after, else the tick before) |
| 12, 16 | f32 | inaccuracy, spread | the record |
| 20 | f32 | recoil index before | the firing weapon's `m_flRecoilIndex`, end of the tick before: what times the shot tick's own recovery when it ran before the shot. The record's `recoil_index` has decayed a tick more on exactly those shots (by it, 4 of 281 matchmaking shots crossed an integer and got Extra's verdict wrong; by this, 1, a stance-change tick, [validation.md](validation.md) finding 39) |
| 24, 28 | f32 | movement and air terms | the record's `Extra` |
| 32 | f32 | penalty before | the firing weapon's `m_fAccuracyPenalty`, end of the tick before |
| 36 | f32 | penalty after | the same weapon's, end of the shot's tick (with the shot's own firing penalty). No rule reads it: a scoped AWP or SSG 08 shot sets it exactly to the unscoped floor |
| 40 | f32 × 3 | hit punch, tick before | the pawn's `m_pAimPunchServices.m_unpredictableBaseAngle` |
| 52 | f32 | attack time − its base time | ticks; base time = `m_unpredictableBaseTick` / 2 of the tick before |
| 56 | f32 × 3 | hit punch, shot tick | as at 40, end of the shot's tick |
| 68 | f32 | attack time − its base time | as at 52, the shot tick's base |
| 72, 76 | f32 | aim punch pitch, yaw | the record's `Extra` |

The firing weapon is the active one, or the shooter's gun of the record's definition; its entity is read again at the frame's end even when the shooter dropped it (death) or switched away. The attack time is the shot tick's `m_predictableBaseTick` / 2 + `m_predictableBaseTickInterpAmount` − 0.5: a shot writes its own recoil's base half a tick after itself (14,945 of 14,945 matchmaking shots). The difference is stored rather than the two times, so it keeps float32 precision.

**Checked** (`hud-history.exe` from `tools/history/build.ps1`, against the investigation's own FireBullets extractor on MM_1, FACEIT 1 and FURIA vs NaVi Cache): 8,351 of 8,351 shots, the same player and tick, the count in each record equal to the table's, every field bit for bit equal (the recoil index before against the extractor's `m_flRecoilIndex` of the tick before; it differs from the record's own on 31 shots) except `penalty after` on 26: 21 death ticks (the extractor has no active weapon there) and 5 switches on the shot's tick (it reads the new active weapon; the file the firing gun). `tools/reference -shots` writes the same records with its own code: 8,351 of 8,351 equal in every field. Dead shooters: 5, 5 and 11, all at 0 health on the shot's tick. (A scoped AWP shot's penalty after is 0.0808, the unscoped standing base: the AWP drops its scope on the tick it fires.)

### The kill table (version 6)

Every death the game reported (`player_death`), for the panel's kill steps and the kill sheet ([`hud_kills.h`](../plugin/cs2-server-plugin/hud_kills.h), [`hud_kill_sheet.h`](../plugin/cs2-server-plugin/hud_kill_sheet.h)). The plugin works out where each fight started from the shot table: the killer's shots ending in the kill, no gap over 2 s, none over 10 s back, the last within 1 s of it.

Header bytes 96–99: entry count; 100–103: entry size, 64. The table follows the shot table (or the records, without one). Entries sorted by tick; little-endian, NaN unknown:

| Offset | Type | Field | Source |
| --- | --- | --- | --- |
| 0 | i32 | tick | demo tick, as the records |
| 4 | u32 | killer | index into the player table; 0xFFFFFFFF the world (a fall, the bomb) |
| 8 | u32 | victim | index into the player table |
| 12 | u32 | assister | as killer; 0xFFFFFFFF none |
| 16 | u16 | item definition | the killing weapon's `m_iItemDefinitionIndex`, 0 unknown (a grenade's entity is often gone) |
| 18 | u16 | flags | bit 0 headshot, 1 wallbang, 2 through smoke, 3 no scope, 4 attacker blind, 5 team kill, 6 in the match (as the records' bit 6), 7 flash assist, 8 after the bomb was planted in the round |
| 20 | u16 | round | 1 for the first, as CS2 counts (rounds played + 1) |
| 24 | f32 | round seconds | since the round's freeze time ended; NaN in freeze time, before the first, and without the demo's tick rate |
| 28 | f32 | round time | the round's length (`m_iRoundTime`): CS2's clock shows round time − round seconds |
| 32 | f32 | distance | units between killer and victim |
| 36 | char[28] | weapon | the parser's name for it ("AK-47", "HE Grenade"; "M4A1" is the M4A1-S) |

**Checked** on FACEIT 3 (Cache): 181 deaths, 178 in the match, the shot report's count of deaths in the match; 177 kills reviewed (one death by the world). Every gun kill has a fight; the 15 without are the knife (a knife round opens that demo) and grenades.

### The kick table (version 9)

Where each hit punch starts, so the HUD can time a hit's aim punch ([`hud_game_shot.h`](../plugin/cs2-server-plugin/hud_game_shot.h), `HudHitPunchTicksUntil`). A kick is a tick on which the pawn's `m_pAimPunchServices.m_unpredictableBaseTick` changed to a value other than 0, on the same pawn as on the last tick read; a new pawn, or a player's first tick, only sets the base. The base counts the pawn's own ticks, a few hundred off the demo's, so the change marks the hit, not its value. A body hit sets it on the damage tick; arm, leg and helmeted head hits set nothing.

Header bytes 104–107: entry count; 108–111: entry size, 24. The table follows the kill table. Entries sorted by tick, then player, at most one per player and tick; little-endian:

| Offset | Type | Field | Source |
| --- | --- | --- | --- |
| 0 | u32 | player | index into the player table |
| 4 | i32 | tick | demo tick, as the records: the tick the base changed on |
| 8 | f32 × 3 | angle | the pawn's `m_unpredictableBaseAngle` at the end of that tick (pitch, yaw, roll) |
| 20 | u32 | reserved | 0 |

The records' hit flag (bit 5) comes 2 ticks after its kick: the velocity modifier drops after the punch is set.

**Checked** (`hud-history.exe` against a scratch extractor that writes every frame's base and angle bits and every `player_hurt` with its hit group, on Jeff's AK_spread_test, MM_2, FACEIT 1 and FURIA vs NaVi Cache): 1,020 of 1,020 kicks with the same player, tick and angle bits (20, 394, 237 and 369); no base changed on a later frame of a tick. Every gun hit to the chest, stomach, neck or bare head has a kick on its tick (984); no arm or leg hit (225) or helmeted head hit (189) does. Of the rest: 14 of 142 HE hits, 7 of 7 bomb hits, no fire or knife hits, and 16 kicks without damage, all (−10, 0, 0) and 14 to 81 ticks after a bomb explosion: the blast. 248 kicks are on the tick the pawn died: the killing hit, with no hit flag after it. Of the 751 hit flags with a kick up to 6 ticks before, the nearest kick is 2 ticks before on 743, 1 tick on 4 (on one, a second kick a tick after the flag's own) and 6 ticks on 3 (an arm or leg hit after a body hit, which a wide window would pair with the wrong kick). 5 kicks from gun hits on live players have no hit flag: the modifier was already lower from an earlier hit, or the player died a tick or two later. Bomb damage and the blast leave the modifier alone.

The file also has the whole demo, so two things read all of it, with the HUD's own shot rules ([`hud_shot_index.h`](../plugin/cs2-server-plugin/hud_shot_index.h)): the panel's ◁ ▷ buttons, which jump between the bad shots of the player on screen (indexed on a background thread when the demo starts: 0.4 to 0.8 s for a 60 MB file), and the launcher's summary when CS2 closes. Both leave out what isn't in the match. Against the shot report on 15 demos, the index has the same bursts on the same ticks with the same verdicts: 9,615 of 9,615 with bursts by the gun's recovery (validation.md finding 39; 8 report-only "bursts" are one player's empty-magazine AWP clicks the HUD rightly doesn't count). With the 250 ms rule before it: 10,648 of 10,648.

The plugin works out speed, limit, colours and verdicts with its own code (`HudRecordFromFile`), so the HUD's rules stay in one place. A seek reads only the stretch it needs: 1,280 ticks of one player (30 KB).

The launcher keeps the files in `%LOCALAPPDATA%\cs-demo-ui\history`, named after the demo, its size and date, and the reader's SHA-256: the same demo reuses its file, and a new release's reader writes its own. The newest five are kept.

### No network code

demoinfocs-golang can also read a live CSTV broadcast over HTTP. One check in its `NewParser` (was it given a broadcast reader?) links Go's `net/http`, dialler included, into any program using the parser, though nothing calls it. [`tools/history/build.ps1`](../tools/history/build.ps1) builds `hud-history.exe` without it:

- verifies every module against `go.sum` (`go mod verify`) and `pkg/demoinfocs/parser.go` against its SHA-256;
- removes exactly the import and the three-line check from a copy of the module and builds against the copy through its own `go.mod` (`-modfile` with a `replace`), so `tools/history/go.mod` stays the plain pin;
- fails if any `net` package or the broadcast reader is still in the build (`go list -deps`).

Checked:

- Demos read exactly as before: on FURIA vs NaVi Ancient and Cache, patched and plain builds write byte-identical history files (SHA-256 `723edfc8…`, `22ff69fc…`).
- No function that opens a socket is left: `net`, `syscall.Socket`, `Connect`, `Bind` and `Listen` are gone (`go tool nm` on an unstripped build with the same sources).
- Reproducible: the Go toolchain pinned in `tools/pins.txt` (`GOTOOLCHAIN`), `-trimpath`, no VCS stamps or build ID, so two folders and two machines give the same bytes.
- `tools/third_party.py go-check` checks the linked modules are exactly those `THIRD-PARTY-NOTICES.md` lists.

## Lining the file up

The file uses the parser's ticks; the game's demo tick counter is a tick or two off, depending on playback speed. The plugin uses the file only once it's lined up with what's on screen (`HudAlignHistoryFile`):

- It compares the speed of every kept moving tick with the file's, at offsets around the expected one.
- It aligns by the *shown* tick (the server tick of the state on screen), not the demo tick. At 4x the shown state trails the demo counter by 1 to 3 ticks on a third of frames (docs/validation.md); aligned by demo tick, 4x matched 111 of 276 ticks at best. By shown tick, every tick matches at any speed, with one offset per demo.
- It needs at least 95% of at least 64 moving ticks to match, with no other offset close. A file from another demo matches at none, so it's never used. On success it logs `history file lines up at shown tick …: 114 of 114 moving ticks match`.

A rebuild maps each demo tick to the file through the shown tick's usual lead at the current speed: the largest lead seen at least three times, since the shown state only ever lags.

The game's and the file's speeds aren't bit for bit equal: CS2 decodes the quantized velocity about one part per million larger than the parser, 0.00026 u/s at most. That's 100 times less than the HUD's own distance from the game's speed (0.02 to 0.03 u/s, finding 32), far below a pixel, a shown digit or the 0.05 u/s borderline band. The match tolerance is 0.01 u/s.

## Fix: the key lanes ran a tick early

The graph kept each tick's *last* frame. At 135 fps and up a tick gets 2 or 3 frames, and a later one can already hold the next tick's keys and weapon (its network update arrived), never its speed. On FURIA vs NaVi, the graph's keys matched the demo at the speed's tick on 1,638 of 1,760 ticks; the per-tick log (first frame, what the validation checks) on 1,821 of 1,821. The graph now keeps the first frame (`HudSpeedHistory::Store`): the lanes match the log, and the rebuilt graph matches the watched one.

## Proof

All runs: CS2 test copy, FURIA vs NaVi (IEM Beijing, Ancient), b1t, same `server.dll`. Each run logs the whole graph and shot tracker (`hud-graph.csv`, every sample with its float bits) on chosen ticks (`HUD_DEV_GRAPH_DUMPS`) and on each rebuild; [`tools/compare_graph.py`](../tools/compare_graph.py) compares them tick by tick. Data: `m4/history-proof`.

- **W:** watched straight through from the round start (baseline).
- **B:** as W, then seeks back to four ticks watched before, without the history file.
- **F:** with the file, from the next round (where it lines up), seeks into this round (never watched in that run), including a switch of player.
- **F4:** F at 4x.
- **L:** through `hud-launcher.exe`, empty cache: it ran `hud-history.exe` while CS2 started.

| Comparison | Graph ticks identical | Every other tick | Shot markers and last burst |
| --- | --- | --- | --- |
| B, rebuilt from what was watched, against what it showed before the seek | 2,422 of 2,422, bit for bit | none differ (139 not kept: the test's own jumps to tick 0 overwrote them) | identical on 5 of 5 frames |
| F, rebuilt from the file, against W | 4,433 of 4,480 | 41 weapon-switch ticks, 6 where W dropped a frame | identical on 7 of 7 frames |
| L, through the launcher, against W | 638 of 640 | 2 weapon-switch ticks | identical |
| F4, 4x, against W one tick later | 2,548 of 2,560 | 10 weapon-switch ticks, 2 where W dropped a frame | identical on 4 of 4 frames |
| W against W from the build before: two watched runs | 47,148 of 47,362 | 122 weapon-switch ticks, 92 where one dropped a frame | identical on 76 of 76 frames |

- **Weapon-switch ticks** (the tick before a switch, or the switch): watching, the panel takes the new weapon a tick before the demo has it, so the bar's fraction and the limit differ for that tick. The validation allows 2 ticks there (finding 8). The file has the demo's own weapon.
- **Dropped frames:** a frame the game didn't draw in the watched run (the test's first 640-row log write): that tick has no speed, and the next has the tick before's. The rebuild has the demo's value.
- **Reference parser** (tools/reference) agrees with every rebuilt speed within its 3 decimals: F 5,124 of 5,124, and after the switch the other player's 1,281 of 1,281; F4 3,217 of 3,217; L 1,281 of 1,281.
- **Live HUD** on this build still passes every validation check on W's log: speed 99.90%; limit, threshold, weapon, every key and ground 100%; shots 43 of 43; verdicts 39 of 39.
- **Cost:** a rebuild takes 0.3 to 3 ms, once per seek. Keeping the watched ticks costs about 1 µs a frame.

To rerun a comparison:

```bash
powershell -NoProfile -File tools/testbench.ps1 -Demo <demo> -Csv -HistoryFile <demo>.hudhist -GraphDumps "129780:8,130300:8" -Exec "demo_gototick 127309"
python -I tools/compare_graph.py watched-graph.csv seeks-graph.csv --restores --speed-tolerance 0.001 --reference <demo>.reference.csv
```

## Limits

- **The file needs the launcher,** or `HUD_HISTORY_FILE` set for CS2. Without it, a seek gets back only what was watched in the last 32 seconds; a seek elsewhere starts empty.
- **The file lines up after 64 moving ticks are watched** (about a second of someone running). Until then a seek uses only what was watched; once it lines up, the graph on screen is rebuilt with what came before.
- **The live tick right after a seek** comes from the game: for the first frame or two, CS2 can show the tick before's state.
- **Demos before protocol 14089** carry no networked velocity, so the file has no speeds and isn't used.
