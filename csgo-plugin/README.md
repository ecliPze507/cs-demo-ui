# CS:GO plugin (spike)

Upstream's CS:GO server plugin (`main.cpp`, `utils.*`, `plugin.h`, `cdll_int.h`, `game_ui.h`, copied from CS Demo
Manager's `csgo-server-plugin` at cdb45a82) plus `hud_spike.cpp`: an ImGui window on Direct3D 9 that lists each
player's speed, health and movement keys and marks the spectated one. It proves the panel can be ported; it is not
the panel.

- **Build:** `powershell -NoProfile -ExecutionPolicy Bypass -File csgo-plugin\build.ps1` writes
  `out\csgo-plugin\csdm.dll` (32-bit). The project takes hl2sdk, json, easywsclient and ImGui from an upstream
  checkout at `Documents\CS\upstream\cs-demo-manager` with its submodules; `make_project.py` wrote it with those
  paths.
- **Run:** copy `csdm.dll` and upstream's `static\csdm.vdf` to `csgo\addons` of a CS:GO copy and start it with
  `-insecure +playdemo <demo>`. The plugin deletes the `.vdf` itself. `hud_spike.log` and `hud_spike_speeds.csv`
  appear next to `csgo.exe`.
- The copy writes the Steam account's 730 cfg folder (CS:GO's `steam.inf` says app 730): back it up first with
  `tools\ingame\steamcfg.ps1`.

What the spike found is in the comments of `hud_spike.cpp`: the Direct3D functions need detours, part of hl2sdk's
client interfaces doesn't match the final game, and the spectated player comes from the camera position.
