cs-demo-ui {VERSION}
In-game HUD for CS2 demos: the watched player's speed against their weapon's
accuracy threshold, whether each shot was at accurate speed, their weapon,
and their keys.

WATCHING A DEMO

1. Start Steam.
2. Keep hud-launcher.exe, server.dll and hud-history.exe in one folder.
3. Drag a .dem file onto hud-launcher.exe. Keep its window open while you
   watch: when CS2 closes, it removes the plugin again.

While CS2 starts, hud-history.exe reads the demo once in the background (15 to
20 seconds for a long pro demo). Then the graph keeps the seconds before any
point you jump to, or a switch of player. The result is kept for the five
newest demos (up to about 60 MB each) in %LOCALAPPDATA%\cs-demo-ui\history,
so the same demo starts with it ready.

Some demos, FACEIT's among them, crash CS2 right after loading, with or
without the HUD. For those, CS2 plays a copy without the fault, made in
%LOCALAPPDATA%\cs-demo-ui\playable (next to the demo if that path has
non-ASCII characters) and deleted when CS2 closes. It needs as much disk
space as the demo.

With hud-history.exe there, the launcher turns on CS2's TrueView: the player
you follow is drawn as they saw themselves, a few ticks ahead of the server,
and the panel shows that moment too. For the server's view instead:
hud-launcher match.dem -- +cl_demo_predict 0

The camera starts on you (the Steam account signed in) when you're in the
demo. To follow someone else: hud-launcher match.dem --player <SteamID64>, or
"player = <SteamID64>" in hud-launcher.ini ("player = off": nobody).

With the mouse cursor out, the two arrows on top of the panel ("4/17" between
them) jump between the moving or airborne first shots of the player on screen,
and the buttons beside them go back or forward 2, 5 or 10 seconds. That strip
of buttons can be dragged anywhere. INFO, under the graph's left end, shows
the last shot's timing and details. The panel's menu (three lines,
top right) switches the arrows to every kill in the demo, writes a spreadsheet
of the kills next to the demo ("Write kill sheet"), and turns most parts of
the panel off, so a clip shows only what it's about. For many demos without
watching: hud-launcher --sheet a.dem b.dem

When CS2 closes, the launcher's window sums up the player's first shots in
the whole demo, with one thing to practise, and adds a row to
%LOCALAPPDATA%\cs-demo-ui\progress.csv to compare demos. Panel settings:
hud-launcher --settings (with CS2 closed).

The HUD needs CS2's -insecure mode, which turns VAC off for that session; the
launcher starts CS2 that way. Start CS2 from Steam as usual before playing on
VAC servers again.

startmovie recordings are moved to Videos\cs-demo-ui when CS2 closes. For
another folder, put "recordings = D:\clips" in hud-launcher.ini next to
hud-launcher.exe.

Anything left behind after a crash is removed at the next start, or with:

  hud-launcher --restore

More options: hud-launcher --help

CHECKING YOUR DOWNLOAD

- SHA256SUMS.txt on the release page lists the SHA-256 of every file there.
- "hud-launcher --version" prints the SHA-256 of the only server.dll and
  hud-history.exe it accepts. It refuses any others.
{ATTESTATION}

This tool never asks you to disable antivirus, add exclusions, run as
administrator, open password-protected archives, or log in to Steam. None of
its files makes network connections.

Licences: THIRD-PARTY-NOTICES.md
Source and issues: https://github.com/kauffinger/cs-demo-ui
