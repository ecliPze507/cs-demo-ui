cs-demo-ui {VERSION}
An in-game HUD for CS2 demos: the watched player's speed against their weapon's
accuracy threshold, whether each shot was fired at accurate speed, their
weapon, and their keys.

WATCHING A DEMO

1. Start Steam.
2. Keep hud-launcher.exe and server.dll in the same folder.
3. Drag a .dem file onto hud-launcher.exe. Keep its window open while you
   watch: when CS2 closes, it removes the plugin from CS2 again.

The HUD needs CS2's -insecure mode, which turns VAC off for that session, and
the launcher starts CS2 that way. Start CS2 from Steam as usual before you play
on VAC servers again.

Recordings made with CS2's startmovie command are moved to your Videos
folder, in Videos\cs-demo-ui, when CS2 closes. To use another folder, put
"recordings = D:\clips" in hud-launcher.ini next to hud-launcher.exe.

If anything is left behind after a crash, the next start of hud-launcher
removes it. You can also run:

  hud-launcher --restore

More options: hud-launcher --help

CHECKING YOUR DOWNLOAD

- SHA256SUMS.txt on the release page lists the SHA-256 of every file there.
- "hud-launcher --version" prints the SHA-256 of the only server.dll it
  accepts. It refuses any other.
- With the GitHub CLI:
  gh attestation verify server.dll -R kauffinger/cs-demo-ui

This tool never asks you to disable antivirus, add exclusions, run as
administrator, open password-protected archives, or log in to Steam. Neither
file makes network connections.

Licences: THIRD-PARTY-NOTICES.md
Source and issues: https://github.com/kauffinger/cs-demo-ui
