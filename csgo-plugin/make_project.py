"""Wires the spike into the copied upstream sources and writes a project that takes the SDKs from the upstream
checkout."""
from pathlib import Path

ROOT = Path(r"C:\Users\windo\Documents\CS")
PLUGIN = ROOT / "csgo" / "csgo-plugin"
UPSTREAM = ROOT / "upstream" / "cs-demo-manager"
DEPS = UPSTREAM / "csgo-server-plugin" / "csgo-server-plugin" / "deps"
IMGUI = UPSTREAM / "cs2-server-plugin" / "cs2-server-plugin" / "deps" / "imgui"


def sub(text, old, new):
    assert text.count(old) == 1, old
    return text.replace(old, new)


main = (PLUGIN / "main.cpp").read_text(encoding="utf-8")
if "hud_spike.h" not in main:
    main = sub(main, '#include "game_ui.h"\n', '#include "game_ui.h"\n#include "hud_spike.h"\n')
    main = sub(main, "FrameStageNotifyFn originalFrameStageNotify = NULL;\n",
               "FrameStageNotifyFn originalFrameStageNotify = NULL;\nvoid* clientDllObject = NULL;\n")
    main = sub(main, "    PlaybackFrame();\n\n#ifdef _WIN32\n    originalFrameStageNotify(stage);",
               "    PlaybackFrame();\n    SpikeFrameStage(clientDllObject, (int)stage);\n\n#ifdef _WIN32\n"
               "    originalFrameStageNotify(stage);")
    main = sub(main, "    auto vtable = *(void***)cClient;\n",
               "    clientDllObject = cClient;\n    SpikeLoad();\n    auto vtable = *(void***)cClient;\n")
    (PLUGIN / "main.cpp").write_text(main, encoding="utf-8", newline="\n")

project = (UPSTREAM / "csgo-server-plugin" / "csgo-server-plugin" / "csgo-server-plugin.vcxproj").read_text(
    encoding="utf-8")
project = project.replace("deps/hl2sdk", str(DEPS / "hl2sdk")).replace("deps/json", str(DEPS / "json"))
project = project.replace("deps/easywsclient;", f"{DEPS / 'easywsclient'};{IMGUI};")
project = project.replace(r"deps\easywsclient\easywsclient.cpp", str(DEPS / "easywsclient" / "easywsclient.cpp"))
project = project.replace(r"deps\hl2sdk\interfaces\interfaces.cpp", str(DEPS / "hl2sdk" / "interfaces" / "interfaces.cpp"))
sources = "".join(f'    <ClCompile Include="{path}" />\n' for path in [
    "hud_spike.cpp", IMGUI / "imgui.cpp", IMGUI / "imgui_draw.cpp", IMGUI / "imgui_tables.cpp",
    IMGUI / "imgui_widgets.cpp", IMGUI / "backends" / "imgui_impl_dx9.cpp", IMGUI / "backends" / "imgui_impl_win32.cpp"])
project = sub(project, '    <ClCompile Include="main.cpp" />\n', '    <ClCompile Include="main.cpp" />\n' + sources)
project = project.replace("mathlib.lib;tier0.lib;tier1.lib;", "mathlib.lib;tier0.lib;tier1.lib;d3d9.lib;")
(PLUGIN / "csgo-plugin.vcxproj").write_text(project, encoding="utf-8", newline="\n")
print("ok")
