# The graph after a seek

Until now, any skip in the demo started the graph and the shot row empty: the replay buttons, CS2's timeline, a round skip, a switch of player. Now the panel rebuilds the seconds before the tick it lands on, with the speed curve, key lanes, shot markers, the shaded gap and the shot row, as if the stretch had been watched.

It has two sources.

1. **What was watched.** The plugin keeps what the panel took, tick by tick, for the last 32 seconds (2,048 ticks at 64 per second), across seeks ([`hud_history_store.h`](../plugin/cs2-server-plugin/hud_history_store.h), `HudRetention`). A seek back to something watched in that time gets it back exactly: the graph's samples and the shot tracker's calls are replayed in order, so the markers, the last burst and its timing come out as they were.
2. **The history file.** When you drop a demo on `hud-launcher.exe`, it runs `hud-history.exe` (next to it) in the background while CS2 loads. That reads the demo once, in about 15 seconds for a 450 MB demo, and writes every player's state on every tick to a file the plugin reads. A seek anywhere, forward, back past the 32 seconds, or to a part never watched, then has the 10 seconds before it. So does switching to another player.

When the file is there and lined up, it's taken first. Watched ticks fill only ticks the file lacks, and are all there is without the file. The file has the demo's own value on every tick, and the watched ticks right after a seek don't: CS2 drops a frame or two there and shows the tick before's state.

## How the file is made and read

[`tools/history`](../tools/history/main.go) uses the same parser as the validation (demoinfocs-golang, pinned), and reads the same fields the plugin reads from the game:

- the pawn's networked velocity (`m_vecVelocity` in the demo, which CS2 decodes into the `m_vecServerVelocity` the HUD reads);
- `m_hGroundEntity`, `m_lifeState` and `m_bIsScoped`;
- the active weapon's item definition index and `m_weaponMode`;
- the keys of the user command the server ran on the tick;
- the gun shots of the tick, the server's `weapon_fire` events without clicks on an empty magazine, as in `tools/reference`.

It stores them raw, 24 bytes per player and tick (version 2 since 5 Nov 2026: two flag bits for hits, whether the velocity modifier was read on the tick and the one before and whether it dropped, [`hud_hits.h`](../plugin/cs2-server-plugin/hud_hits.h); the plugin still reads version 1 files, without hits) ([`format.go`](../tools/history/format.go), [`hud_history_file.h`](../plugin/cs2-server-plugin/hud_history_file.h)), 60 MB for a 66-minute HLTV map (10 players, 252,000 ticks). The plugin works out speed, limit, colours and verdicts with its own code (`HudRecordFromFile`), so the HUD's rules stay in one place. It reads only the stretch a seek needs, 1,280 ticks of one player (30 KB).

The launcher keeps the files in `%LOCALAPPDATA%\cs-demo-ui\history`, named after the demo, its size and date and the reader's SHA-256, so the same demo starts with its file ready and a new release's reader writes its own. The newest five stay; older ones go.

### No network code

demoinfocs-golang can also read a live CSTV broadcast over HTTP. Its `NewParser` checks whether it was given a broadcast reader, and that one check links Go's `net/http` into any program that uses the parser, dialler included, though nothing calls it. [`build.ps1`](../tools/history/build.ps1) builds `hud-history.exe` without it:

- it verifies every module against `go.sum` (`go mod verify`) and `pkg/demoinfocs/parser.go` against its SHA-256;
- it removes exactly the import and the three-line check from a copy of the module, and builds against the copy through a `go.mod` of its own (`-modfile` with a `replace`), so `tools/history/go.mod` stays the plain pin;
- it fails if any `net` package, or the broadcast reader, is still in the build (`go list -deps`).

A demo file is read exactly as before: on FURIA vs NaVi Ancient and Cache, the patched and the plain build write byte-identical history files (SHA-256 `723edfc8…` and `22ff69fc…`). In the patched build, no function that opens a socket is left: `net`, `syscall.Socket`, `Connect`, `Bind` and `Listen` are all gone (`go tool nm` on an unstripped build with the same sources). It's built with Go 1.27.3 (`GOTOOLCHAIN`), `-trimpath`, without VCS stamps or a build ID, so two folders and two machines give the same bytes. `tools/third_party.py go-check` checks the modules it links are exactly the ones `THIRD-PARTY-NOTICES.md` lists.

## Lining the file up

The file's ticks are the parser's, and the game's demo tick counter is a tick or two from them. How far depends on the playback speed. The plugin doesn't trust the file until it has lined it up with what it's showing (`HudAlignHistoryFile`):

- it compares the speed of every moving tick it kept with the file's, at offsets around the expected one;
- it lines up by the *shown* tick, the server tick of the state on screen, not the demo tick. At 4x the state shown trails the demo's counter by 1 to 3 ticks on a third of the frames (docs/validation.md), and lined up by the demo tick, 4x matched 111 of 276 ticks at best. By the shown tick, every tick matches, at any speed, with one offset per demo;
- it uses the file only when at least 95% of at least 64 moving ticks match, and no other offset comes close. A file from another demo matches at none, so it's never used. With the file, it logs `history file lines up at shown tick …: 114 of 114 moving ticks match`.

A rebuild then maps each demo tick to the file through the shown tick's usual lead at the current speed: the largest lead seen at least three times, since the state shown only ever lags it.

The game's speed and the file's are not bit for bit equal. CS2 decodes the quantized velocity about one part per million larger than the parser does, 0.00026 u/s at most. That is a hundred times less than the HUD's own distance from the game's speed (0.02 to 0.03 u/s, finding 32), far below a pixel, a shown digit or the 0.05 u/s borderline band. The match uses 0.01 u/s.

## A fix found on the way: the key lanes ran a tick early

The graph kept the *last* frame of each tick. At 135 fps and up a tick gets 2 or 3 frames, and a later one can already hold the next tick's keys and weapon (that tick's network update arrived), never its speed. On the FURIA vs NaVi run, the graph's stored keys matched the demo at the speed's tick on 1,638 of 1,760 ticks. The per-tick log, which the validation checks, takes the first frame and matched on 1,821 of 1,821. The graph now keeps each tick's first frame (`HudSpeedHistory::Store`). The lanes match the log, and the rebuilt graph matches the watched one.

## Proof

All runs on the CS2 test copy, FURIA vs NaVi (IEM Beijing, Ancient), b1t, on the same `server.dll`. Each run logs the whole graph and shot tracker (`hud-graph.csv`, every sample with its float bits) on chosen ticks (`HUD_DEV_GRAPH_DUMPS`) and on each rebuild. [`tools/compare_graph.py`](../tools/compare_graph.py) compares them tick by tick. Data in `m4/history-proof`.

- **W:** watched straight through from the round start, the baseline.
- **B:** the same, then seeks back to four ticks watched before, without the history file.
- **F:** with the file, from the next round (where it lines up), seeks into this round, never watched in that run, including a switch of player.
- **F4:** F at 4x.
- **L:** through `hud-launcher.exe` itself, with an empty cache: it ran `hud-history.exe` while CS2 started.

| Comparison | Graph ticks identical | Every other tick | Shot markers and last burst |
| --- | --- | --- | --- |
| B, rebuilt from what was watched, against what it showed before the seek | 2,422 of 2,422, bit for bit | none differ (139 not kept: the test's own jumps to tick 0 overwrote them) | identical on 5 of 5 frames |
| F, rebuilt from the file, against W | 4,433 of 4,480 | 41 weapon-switch ticks, 6 where W dropped a frame | identical on 7 of 7 frames |
| L, through the launcher, against W | 638 of 640 | 2 weapon-switch ticks | identical |
| F4, 4x, against W one tick later | 2,548 of 2,560 | 10 weapon-switch ticks, 2 where W dropped a frame | identical on 4 of 4 frames |
| W against W from the build before: two watched runs | 47,148 of 47,362 | 122 weapon-switch ticks, 92 where one dropped a frame | identical on 76 of 76 frames |

- **Weapon-switch ticks:** the tick before a switch, or the switch itself. Watching, the panel takes the new weapon a tick before the demo has it, so the bar's fraction and the limit shown differ for that tick. The validation allows 2 ticks there (finding 8). The file has the demo's own weapon.
- **Dropped frames:** in the watched run, a frame the game didn't draw (the test's first 640-row log write), so that tick has no speed and the next one the tick before's. The rebuilt graph has the demo's value there.
- **The reference parser** (tools/reference) agrees with every rebuilt speed within its 3 decimals: 5,124 of 5,124 and, after the switch, the other player's 1,281 of 1,281 (F); 3,217 of 3,217 (F4); 1,281 of 1,281 (L).
- **The live HUD** on this build still passes every check of the validation on W's log: speed 99.90%, limit, threshold, weapon, every key and ground 100%, shots 43 of 43, verdicts 39 of 39.
- **Cost:** a rebuild takes 0.3 to 3 ms, once per seek. Keeping the watched ticks costs about 1 µs a frame.

To run a comparison again:

```bash
powershell -NoProfile -File tools/testbench.ps1 -Demo <demo> -Csv -HistoryFile <demo>.hudhist -GraphDumps "129780:8,130300:8" -Exec "demo_gototick 127309"
python -I tools/compare_graph.py watched-graph.csv seeks-graph.csv --restores --speed-tolerance 0.001 --reference <demo>.reference.csv
```

## Limits

- **The file needs the launcher,** or `HUD_HISTORY_FILE` set for CS2. Without it, a seek gets back only what was watched in the last 32 seconds, and a seek elsewhere starts empty as before.
- **The file lines up once moving ticks have been watched,** 64 of them, about a second of someone running. Before that, a seek uses only what was watched. Once it lines up, the graph on screen is rebuilt with what came before it.
- **The panel's own live tick after a seek** comes from the game as before: in the first frame or two, CS2 can show the tick before's state.
- **Demos from before protocol 14089** carry no networked velocity, so the file has no speeds and isn't used.
