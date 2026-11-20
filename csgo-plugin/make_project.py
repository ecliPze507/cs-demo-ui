"""Writes csgo-plugin.vcxproj from upstream's CS:GO plugin project: its settings, with the SDKs taken from an upstream
checkout, plus the panel's sources from plugin/cs2-server-plugin.

  python -I csgo-plugin/make_project.py [upstream checkout]
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
UPSTREAM = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE.parent.parent / "upstream" / "cs-demo-manager"
DEPS = UPSTREAM / "csgo-server-plugin" / "csgo-server-plugin" / "deps"
IMGUI = UPSTREAM / "cs2-server-plugin" / "cs2-server-plugin" / "deps" / "imgui"
HUD = Path("..") / "plugin" / "cs2-server-plugin"

# The panel's files that need nothing from CS2.
HUD_SOURCES = [
    "hud_panel.cpp", "hud_panel_model.cpp", "hud_panel_layout.cpp", "hud_speed_history.cpp", "hud_shots.cpp",
    "hud_weapon.cpp", "hud_settings.cpp", "hud_fonts.cpp", "hud_recovery.cpp", "hud_game_shot.cpp",
    "hud_fire_bullets.cpp", "hud_hits.cpp",
]


def sub(text, old, new, count=1):
    assert text.count(old) == count, (old, text.count(old))
    return text.replace(old, new)


project = (UPSTREAM / "csgo-server-plugin" / "csgo-server-plugin" / "csgo-server-plugin.vcxproj").read_text(
    encoding="utf-8")
project = project.replace("deps/hl2sdk", str(DEPS / "hl2sdk")).replace("deps/json", str(DEPS / "json"))
includes = f"{DEPS / 'easywsclient'};{IMGUI};{HUD};{Path('..') / 'shared'};$(ProjectDir);"
project = project.replace("deps/easywsclient;", includes)
project = project.replace(r"deps\easywsclient\easywsclient.cpp", str(DEPS / "easywsclient" / "easywsclient.cpp"))
project = project.replace(r"deps\hl2sdk\interfaces\interfaces.cpp", str(DEPS / "hl2sdk" / "interfaces" / "interfaces.cpp"))
imgui_sources = [IMGUI / "imgui.cpp", IMGUI / "imgui_draw.cpp", IMGUI / "imgui_tables.cpp", IMGUI / "imgui_widgets.cpp",
                 IMGUI / "backends" / "imgui_impl_dx9.cpp", IMGUI / "backends" / "imgui_impl_win32.cpp"]
sources = "".join(f'    <ClCompile Include="{path}" />\n'
                  for path in ["hud_csgo.cpp"] + [HUD / name for name in HUD_SOURCES] + imgui_sources)
fonts = Path("..") / "fonts" / "saira-semi-condensed"
resources = (f'    <ResourceCompile Include="{HUD / "hud_fonts.rc"}">\n'
             f"      <AdditionalIncludeDirectories>{fonts};{HUD}</AdditionalIncludeDirectories>\n"
             "    </ResourceCompile>\n")
project = sub(project, '    <ClCompile Include="main.cpp" />\n',
              '    <ClCompile Include="main.cpp" />\n' + sources + resources)
project = project.replace("mathlib.lib;tier0.lib;tier1.lib;", "mathlib.lib;tier0.lib;tier1.lib;d3d9.lib;")
project = sub(project, "WIN32;COMPILER_MSVC;COMPILER_MSVC32;NDEBUG;",
              "WIN32;COMPILER_MSVC;COMPILER_MSVC32;NDEBUG;HUD_CSGO;IMGUI_USE_WCHAR32;_CRT_SECURE_NO_WARNINGS;")
project = sub(project, "      <ConformanceMode>true</ConformanceMode>\n",
              "      <ConformanceMode>true</ConformanceMode>\n      <LanguageStandard>stdcpp17</LanguageStandard>\n", 2)
(HERE / "csgo-plugin.vcxproj").write_text(project, encoding="utf-8", newline="\n")
print("wrote csgo-plugin.vcxproj")
