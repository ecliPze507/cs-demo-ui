cs-demo-ui {VERSION}
In-game HUD for CS2 and CS:GO demos: the watched player's speed against their
weapon's accuracy limit, whether each shot was at accurate speed, and their
keys.

WATCHING A DEMO

1. Keep all files from the zip in one folder.
2. Start Steam.
3. Open cs-demo-ui.exe and drop a .dem file on its window, or drag the demo
   onto cs-demo-ui.exe. It reads the demo and shows your first-shot score
   and your bad shots in duels, with CS2 not started.
4. Click "Watch in CS2", or a shot to start CS2 on it. When the game closes,
   cs-demo-ui removes the HUD. CS:GO demos play in CS:GO Legacy at once.

The HUD needs the game's -insecure mode, which turns VAC off while you watch;
cs-demo-ui starts the game that way. Start the game from Steam as usual before
playing on VAC servers again.

The panel's buttons show while the mouse cursor does. Its menu (three lines,
top right) turns parts of the panel off, steps through every kill and saves
a kill spreadsheet. Panel settings: the window's menu (...), with CS2 closed.

If CS2 crashes, the HUD is removed at the next start, or with "Remove the
HUD from CS2" in the window's menu.

The console version, hud-launcher.exe, works too: drag a demo onto it. Every
option: hud-launcher --help
Guide: https://github.com/kauffinger/cs-demo-ui/blob/main/docs/how-to-use.md

CHECKING YOUR DOWNLOAD

- SHA256SUMS.txt on the release page lists the SHA-256 of every file there.
- "hud-launcher --version" prints the SHA-256 of the only server.dll,
  hud-csgo.dll and hud-history.exe it accepts. It refuses any others.
  cs-demo-ui.exe runs only the hud-launcher.exe it was built with: About in
  its menu prints that one's SHA-256 too.
{ATTESTATION}

This tool never asks you to disable antivirus, add exclusions, run as
administrator, open password-protected archives, or log in to Steam. None of
its files makes network connections.

Licences: THIRD-PARTY-NOTICES.md
Source and issues: https://github.com/kauffinger/cs-demo-ui
