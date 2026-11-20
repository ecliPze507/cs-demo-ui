cs-demo-ui {VERSION}
In-game HUD for CS2 and CS:GO demos: the watched player's speed against their
weapon's accuracy limit, whether each shot was at accurate speed, and their
keys.

WATCHING A DEMO

1. Keep hud-launcher.exe, server.dll, hud-csgo.dll and hud-history.exe in one
   folder.
2. Start Steam.
3. Drag a .dem file onto hud-launcher.exe. Keep its window open while you
   watch: when the game closes, it removes the plugin. CS:GO demos play in
   CS:GO Legacy.

The HUD needs the game's -insecure mode, which turns VAC off for that session;
the launcher starts the game that way. Start it from Steam as usual before
playing on VAC servers again.

The panel's buttons show while the mouse cursor does. Its menu (three lines,
top right) turns parts of the panel off, steps through every kill and writes
a kill spreadsheet. Panel settings: hud-launcher --settings (with CS2 closed).

Anything left behind after a crash is removed at the next start, or with:

  hud-launcher --restore

Every option: hud-launcher --help
Guide: https://github.com/kauffinger/cs-demo-ui/blob/main/docs/how-to-use.md

CHECKING YOUR DOWNLOAD

- SHA256SUMS.txt on the release page lists the SHA-256 of every file there.
- "hud-launcher --version" prints the SHA-256 of the only server.dll,
  hud-csgo.dll and hud-history.exe it accepts. It refuses any others.
{ATTESTATION}

This tool never asks you to disable antivirus, add exclusions, run as
administrator, open password-protected archives, or log in to Steam. None of
its files makes network connections.

Licences: THIRD-PARTY-NOTICES.md
Source and issues: https://github.com/kauffinger/cs-demo-ui
