# CS:GO plugin

The counter-strafe panel in CS:GO. Upstream's CS:GO server plugin (`main.cpp`, `utils.*`, `plugin.h`, `cdll_int.h`,
`game_ui.h`, copied from CS Demo Manager's `csgo-server-plugin` at cdb45a82) plus `hud_csgo.cpp`, which reads the
spectated player each tick and draws the panel with ImGui on Direct3D 9. The panel's own code is
`plugin/cs2-server-plugin`'s (`hud_panel.cpp` and what it needs), built here for 32-bit with CS:GO's weapon table.

Shown so far: weapon, limit, speed, state word, distance to the limit, bar, speed graph, key lanes, shot marks with
their verdicts, and TAGGED with the slow-down. Not yet: hit marks on the graph, the first-shot tally, graph history
after seeks, the menu and mouse, settings.

- **Build:** `powershell -NoProfile -ExecutionPolicy Bypass -File csgo-plugin\build.ps1` writes
  `out\csgo-plugin\csdm.dll` (32-bit). The project takes hl2sdk, json, easywsclient and ImGui from an upstream
  checkout at `Documents\CS\upstream\cs-demo-manager` with its submodules; `make_project.py` wrote it with those
  paths.
- **Run:** copy `csdm.dll` and upstream's `static\csdm.vdf` to `csgo\addons` of a CS:GO copy and start it with
  `-insecure +playdemo <demo>`. The plugin deletes the `.vdf` itself. `hud_csgo.log` appears next to `csgo.exe`,
  and with `HUD_CSV=1` in the environment `hud_csgo.csv` (a row per tick shown), `hud_csgo_shots.csv` (a row per
  judged shot) and a screenshot a quarter second after a shot.
- **Test runs:** `hud_csgo_script.txt` next to `csgo.exe` holds console commands the plugin sends one by one;
  `hud_shot NAME` saves the frame as `hud_shot_NAME.bmp` (a window capture is black while the display sleeps).
- The copy writes the Steam account's 730 cfg folder (CS:GO's `steam.inf` says app 730): back it up first with
  `tools\ingame\steamcfg.ps1`.

What the port had to learn is in the comments of `hud_csgo.cpp`: the Direct3D functions need detours, part of
hl2sdk's client interfaces doesn't match the final game, and the spectated player comes from the camera position.
