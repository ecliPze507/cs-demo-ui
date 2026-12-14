"""Linked targets must miss when any of their inputs change."""

import unittest
from pathlib import Path
from xml.etree import ElementTree

from ci_targets import INPUTS, keys

ROOT = Path(__file__).resolve().parents[1]


def changed(path):
    def compute(oid):
        return keys(f"100644 blob {oid}\t{path}\0".encode(), "windows")

    a, b = compute("before"), compute("after")
    return {name for name in a if a[name] != b[name]}


class TargetKeysTest(unittest.TestCase):
    def test_invalidation(self):
        hud = {"hud", "csgo", "tests", "preview"}
        for path, expected in {
            "plugin/cs2-server-plugin/deps/imgui": set(INPUTS),
            "shared/hud_contract.h": hud,
            "fonts/saira-semi-condensed/font.ttf": hud,
            "csgo-plugin/deps/hl2sdk": {"csgo"},
            "tests/deps/doctest": {"tests"},
            "launcher/core/events.cpp": {"tests", "preview"},
            "launcher/src/session.cpp": {"tests"},
            "launcher/window/window_ui.cpp": {"preview"},
            "tools/build.ps1": set(INPUTS),
            "Directory.Build.props": set(INPUTS),
            ".github/actions/msvc-cache/sccache.props": set(INPUTS),
            "tools/history/main.go": set(),
            "docs/development.md": set(),
        }.items():
            with self.subTest(path=path):
                self.assertEqual(changed(path), expected)

    def test_names_image_and_flavour(self):
        a = keys(b"100644 blob abc\tshared/a.h\0", "windows1")
        b = keys(b"100644 blob abc\tshared/b.h\0", "windows1")
        c = keys(b"100644 blob abc\tshared/a.h\0", "windows2")
        self.assertEqual(len(set(a.values())), len(INPUTS))
        for name in INPUTS:
            self.assertNotEqual(a[name], c[name])
            if name != "upstream":
                self.assertNotEqual(a[name], b[name])

    def test_external_project_sources(self):
        for name, project in (("tests", "tests/tests.vcxproj"), ("csgo", "csgo-plugin/csgo-plugin.vcxproj"),
                              ("preview", "tools/hud_preview/hud_preview.vcxproj"),
                              ("hud", "plugin/cs2-server-plugin/hud.props")):
            base = (ROOT / project).parent
            for item in ElementTree.parse(ROOT / project).iter():
                if item.tag.split("}")[-1] not in ("ClCompile", "ResourceCompile") or "Include" not in item.attrib:
                    continue
                source = item.attrib["Include"].replace("\\", "/")
                path = (base / source).resolve().relative_to(ROOT).as_posix()
                self.assertIn(name, changed(path), path)
