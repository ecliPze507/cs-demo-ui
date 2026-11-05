# hud-launcher

Plays a CS2 demo with the cs-demo-ui HUD. It installs the plugin into CS2 for that one session, and removes everything it added when CS2 closes.

```
hud-launcher <demo.dem> [--game <CS2 folder>] [-- <CS2 launch options>]
hud-launcher --restore [--game <CS2 folder>]
```

- Drag a `.dem` file onto `hud-launcher.exe`, or run it from a terminal. Keep its window open while you watch; it cleans up when CS2 closes.
- `--game` picks the CS2 folder (the one holding `game\bin\win64\cs2.exe`). Without it, the launcher reads `game = <folder>` from `hud-launcher.ini` next to it, and otherwise uses the CS2 that Steam installed.
- `--restore` only removes what an earlier session left behind.
- Anything after `--` goes to CS2, for example `-- -sw -width 1280 -height 720`.
- Exit codes: 0 done and clean; 1 refused, or failed before CS2 ran; 2 something is left to clean up.

## What it does

1. **Finds CS2:** Steam's folder from the registry, then the library listing app 730 in `steamapps\libraryfolders.vdf`, then that library's `appmanifest_730.acf`.
2. **Refuses to start** when:
   - it runs as administrator, or Steam does;
   - CS2 is already running, or Steam isn't;
   - FACEIT or ESEA is running;
   - the demo path has characters outside ASCII (CS2 can't play those);
   - CS Demo Manager's own plugin line is in `gameinfo.gi`;
   - `server.dll` next to the launcher isn't the exact build the launcher was compiled with (SHA-256 built in).
3. **Sweeps leftovers** from earlier sessions, in this folder and in any folder an unfinished journal names. It won't start a session on a folder it couldn't clean.
4. **Installs for this session,** in this order, so a crash at any point leaves a journal for the next start:
   1. a journal, `%LOCALAPPDATA%\cs-demo-ui\sessions\<session>.journal`, with `gameinfo.gi`'s hash before and after, the line it adds and the plugin's hash;
   2. `game\csgo\cs_demo_ui\bin\server.dll`, read back and checked;
   3. one line in `game\csgo\gameinfo.gi`, directly above `Game csgo`: `Game	csgo/cs_demo_ui	// cs-demo-ui session <id>`.

   Files are written to a temp file and renamed into place, so none is ever half-written.
5. **Reads the demo for the graph's history,** in the background and at low priority, while CS2 starts: `hud-history.exe`, next to the launcher, writes every player's state on every tick to `%LOCALAPPDATA%\cs-demo-ui\history\<demo>-<hash>.hudhist`, and CS2 gets the path in `HUD_HISTORY_FILE`. After a seek, the panel's graph then shows the seconds before it ([docs/history.md](../docs/history.md)). The same demo again reuses its file; the name also hashes the reader, so another release's reader writes its own. Like `server.dll`, `hud-history.exe` must be the exact build the launcher was compiled with (SHA-256 built in), held open against changes from the check until it has started. Without it, or with another one, the launcher says so and goes on without the history. A reading still going when CS2 closes is stopped.
6. **Starts `cs2.exe` suspended** with `-insecure -novid +playdemo "<demo>"`, reads its command line back, and lets it run only if `-insecure` is there.
7. **Watches** until no `cs2.exe` from that folder runs. One that appears without `-insecure` is ended.
8. **Restores:** removes only its own line from `gameinfo.gi`, even if Steam changed the file meanwhile (it says so), then the plugin folder. A locked `server.dll` is retried for 60 s, and then it offers to end a CS2 that's still holding it. The journal goes once the folder is clean.

   The whole plugin folder goes, not just the DLL: as the first `Game` search path, it's where CS2 writes `ServerConfig.vdf` and `_iconcache` during the session. Links inside it are removed, never followed.

The plugin also removes the line itself as soon as it loads (in `Connect`), and before it quits when the game was started without `-insecure`. So even a leftover line can't load the plugin twice.

Ctrl+C or closing the window while CS2 runs removes the line at once. The plugin folder then stays until CS2 closes, and the next start (or `--restore`) removes it.

## What it leaves

The plugin writes its log to `game\bin\win64\csdm.log` and the panel's position and visibility to `game\csgo\cfg\csdm_settings.json`, as CS Demo Manager's plugin does. Both stay, since neither loads anything.

The history files stay in `%LOCALAPPDATA%\cs-demo-ui\history`, outside the game folder: the newest five, about 60 MB each for an hour of a match. Older ones, and readings that never finished, are removed at the next start.

## Choices that differ from the plan

- **It starts `cs2.exe` directly** rather than `steam.exe -applaunch 730`, as CS Demo Manager does. That gives it the game's process handle, so it can confirm `-insecure` before the game runs any code. Steam doesn't show its launch-options dialog, and the user's Steam launch options don't apply. Steam must be running.
- **The folder is `csgo\cs_demo_ui`,** not `csgo\hud`. A name nothing else uses means a sweep can never delete another tool's folder.

## Tests

- **Unit tests** in `tests/` cover the `gameinfo.gi` line editing, journals, Steam's file formats and command lines. They also run install and clean-up against a fake CS2 folder in `%TEMP%`: hash mismatch, a locked DLL, changes made during the session, and a session killed half-way.
- **[`tools/launcher_safety.ps1`](../tools/launcher_safety.ps1)** runs safety tests S1–S3 against a separate copy of CS2 with a real demo.
- **S4** (the plugin loaded without `-insecure`) must be run by hand, on a throwaway offline account only.
