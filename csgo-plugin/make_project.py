"""Writes csgo-plugin.vcxproj from upstream's CS:GO plugin project: its settings, with the panel's sources from
plugin/cs2-server-plugin, the SDK from deps/hl2sdk (upstream's pin) and json and ImGui from the CS2 plugin's deps
(the same commits as upstream's). HUD_MINIMAL leaves out upstream's WebSocket client. All paths relative, so the DLL
holds no build folder.

  python -I csgo-plugin/make_project.py [upstream checkout]
"""
import sys
from pathlib import PureWindowsPath as Path

HERE = __import__("pathlib").Path(__file__).resolve().parent
UPSTREAM = (__import__("pathlib").Path(sys.argv[1]) if len(sys.argv) > 1
            else HERE.parent.parent / "upstream" / "cs-demo-manager")
HL2SDK = Path("deps") / "hl2sdk"
HUD = Path("..") / "plugin" / "cs2-server-plugin"
JSON = HUD / "deps" / "json"
IMGUI = HUD / "deps" / "imgui"

# The panel's files that need nothing from CS2.
HUD_SOURCES = [
    "hud_panel.cpp", "hud_credit.cpp", "hud_panel_model.cpp", "hud_panel_layout.cpp", "hud_speed_history.cpp",
    "hud_shots.cpp", "hud_weapon.cpp", "hud_settings.cpp", "hud_fonts.cpp", "hud_recovery.cpp", "hud_game_shot.cpp",
    "hud_fire_bullets.cpp", "hud_hits.cpp",
]


def sub(text, old, new, count=1):
    assert text.count(old) == count, (old, text.count(old))
    return text.replace(old, new)


project = (UPSTREAM / "csgo-server-plugin" / "csgo-server-plugin" / "csgo-server-plugin.vcxproj").read_text(
    encoding="utf-8")
project = project.replace("deps/hl2sdk", str(HL2SDK)).replace("deps/json", str(JSON))
project = project.replace("deps/easywsclient;", f"{IMGUI};{HUD};{Path('..') / 'shared'};$(ProjectDir);")
project = sub(project, '    <ClCompile Include="deps\\easywsclient\\easywsclient.cpp" />\n', "")
project = project.replace(r"deps\hl2sdk\interfaces\interfaces.cpp", str(HL2SDK / "interfaces" / "interfaces.cpp"))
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
              "WIN32;COMPILER_MSVC;COMPILER_MSVC32;NDEBUG;HUD_CSGO;HUD_MINIMAL=1;IMGUI_USE_WCHAR32;"
              "_CRT_SECURE_NO_WARNINGS;")
project = sub(project, "      <ConformanceMode>true</ConformanceMode>\n",
              "      <ConformanceMode>true</ConformanceMode>\n      <LanguageStandard>stdcpp17</LanguageStandard>\n", 2)
# Release: the DLL the launcher installs. Same bytes from any folder (as plugin/cs2-server-plugin/hud.props).
project = sub(project, "    <TargetName>csdm</TargetName>\n    <OutDir>..\\..\\static\\</OutDir>\n",
              "    <TargetName>hud-csgo</TargetName>\n"
              "    <OutDir>$(MSBuildThisFileDirectory)..\\out\\csgo-plugin-$(Configuration)\\</OutDir>\n"
              "    <IntDir>$(MSBuildThisFileDirectory)..\\out\\obj\\csgo-plugin-$(Configuration)\\</IntDir>\n")
# The C runtime linked in, as the CS2 plugin's: CS:GO doesn't ship the 32-bit one.
project = sub(project, "      <IgnoreSpecificDefaultLibraries>LIBCMT</IgnoreSpecificDefaultLibraries>\n",
              "      <AdditionalOptions>/Brepro /PDBALTPATH:%25_PDB%25 %(AdditionalOptions)</AdditionalOptions>\n")
project = sub(project, "      <IntrinsicFunctions>true</IntrinsicFunctions>\n",
              "      <IntrinsicFunctions>true</IntrinsicFunctions>\n"
              "      <AdditionalOptions>/Brepro %(AdditionalOptions)</AdditionalOptions>\n"
              "      <MultiProcessorCompilation>true</MultiProcessorCompilation>\n"
              "      <RuntimeLibrary>MultiThreaded</RuntimeLibrary>\n")
(HERE / "csgo-plugin.vcxproj").write_text(project, encoding="utf-8", newline="\n")
print("wrote csgo-plugin.vcxproj")
