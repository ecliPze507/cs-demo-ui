# hud-launcher

Plays a CS2 demo with the cs-demo-ui HUD: installs the plugin for that one session and removes everything it added when CS2 closes.

```
hud-launcher <demo.dem> [--game <CS2 folder>] [-- <CS2 launch options>]
hud-launcher --restore [--game <CS2 folder>]
```

- Drag a `.dem` file onto `hud-launcher.exe`, or run it from a terminal. Keep its window open while you watch; it cleans up when CS2 closes.
- `--game`: the CS2 folder (holding `game\bin\win64\cs2.exe`). Default: `game = <folder>` in `hud-launcher.ini` next to the launcher, else Steam's CS2.
- `--restore`: only remove what an earlier session left behind.
- After `--`: passed to CS2, e.g. `-- -sw -width 1280 -height 720`.
- Exit codes: 0 done and clean; 1 refused, or failed before CS2 ran; 2 something left to clean up.

## What it does

1. **Finds CS2:** Steam's folder from the registry, then the library listing app 730 in `steamapps\libraryfolders.vdf`, then that library's `appmanifest_730.acf`.
2. **Refuses to start** when:
   - it runs as administrator, or Steam does;
   - CS2 is already running, or Steam isn't;
   - FACEIT or ESEA is running;
   - the demo path has non-ASCII characters (CS2 can't play those);
   - CS Demo Manager's own plugin line is in `gameinfo.gi`;
   - `server.dll` next to the launcher isn't the exact build it was compiled with (SHA-256 built in).
3. **Sweeps leftovers** from earlier sessions, in this folder and any folder an unfinished journal names. Won't start on a folder it couldn't clean.
4. **Installs,** in this order, so a crash at any point leaves a journal for the next start:
   1. a journal, `%LOCALAPPDATA%\cs-demo-ui\sessions\<session>.journal`, with `gameinfo.gi`'s hash before and after, the line it adds and the plugin's hash;
   2. `game\csgo\cs_demo_ui\bin\server.dll`, read back and checked;
   3. one line in `game\csgo\gameinfo.gi`, directly above `Game csgo`: `Game	csgo/cs_demo_ui	// cs-demo-ui session <id>`.

   Each file is written to a temp file and renamed into place, never half-written.
5. **Reads the demo for the graph's history** in the background at low priority while CS2 starts: `hud-history.exe` (next to the launcher) writes every player's state on every tick to `%LOCALAPPDATA%\cs-demo-ui\history\<demo>-<hash>.hudhist`; CS2 gets the path in `HUD_HISTORY_FILE`, so after a seek the graph shows the seconds before it ([docs/history.md](../docs/history.md)). The same demo reuses its file; the name also hashes the reader, so another release's reader writes its own. `hud-history.exe` must be the exact build the launcher was compiled with (SHA-256 built in), held open against changes from the check until it has started. Missing or different: the launcher says so and continues without history. A reading still running when CS2 closes is stopped.
6. **Starts `cs2.exe` suspended** with `-insecure -novid +playdemo "<demo>"`, reads its command line back, and resumes it only if `-insecure` is there.
7. **Watches** until no `cs2.exe` from that folder runs. One that appears without `-insecure` is ended.
8. **Restores:** removes only its own line from `gameinfo.gi`, even if Steam changed the file meanwhile (it says so), then the plugin folder. A locked `server.dll` is retried for 60 s, then it offers to end the CS2 holding it. The journal is deleted once the folder is clean.

   The whole plugin folder goes, not just the DLL: as the first `Game` search path, it's where CS2 writes `ServerConfig.vdf` and `_iconcache`. Links inside it are removed, never followed.

The plugin also removes the line itself on load (in `Connect`), and before quitting when the game was started without `-insecure`, so a leftover line can't load it twice.

Ctrl+C or closing the window while CS2 runs removes the line at once; the plugin folder stays until CS2 closes and the next start (or `--restore`) removes it.

## What it leaves

- `game\bin\win64\csdm.log` (plugin log) and `game\csgo\cfg\csdm_settings.json` (panel position and visibility), as CS Demo Manager's plugin does. Neither loads anything.
- History files in `%LOCALAPPDATA%\cs-demo-ui\history`, outside the game folder: the newest five, about 60 MB each per hour of match. Older ones and unfinished readings are removed at the next start.

## Choices that differ from the plan

- **Starts `cs2.exe` directly,** not `steam.exe -applaunch 730` as CS Demo Manager does. The process handle lets it confirm `-insecure` before the game runs any code. Steam shows no launch-options dialog, the user's Steam launch options don't apply, and Steam must be running.
- **Folder `csgo\cs_demo_ui`,** not `csgo\hud`: a name nothing else uses, so a sweep can never delete another tool's folder.

## Tests

- **Unit tests** (`tests/`): `gameinfo.gi` line editing, journals, Steam's file formats, command lines, and install/clean-up against a fake CS2 folder in `%TEMP%` (hash mismatch, locked DLL, changes during the session, session killed half-way).
- **[`tools/launcher_safety.ps1`](../tools/launcher_safety.ps1)**: safety tests S1–S3 against a separate copy of CS2 with a real demo.
- **S4** (plugin loaded without `-insecure`): by hand, on a throwaway offline account only.
