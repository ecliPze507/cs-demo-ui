"""The HUD (C++) and the shot report (Go) judge shots by the same rules, written in both languages. This fails when
one side changes without the other: python -I -m unittest discover -s tools"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PLUGIN = ROOT / "plugin" / "cs2-server-plugin"
REPORT = ROOT / "tools" / "shotreport"
HUD_TICK_RATE = 64  # the HUD's tick constants are counted at 64 ticks


def read(path):
    return path.read_text(encoding="utf-8")


def cpp_constant(text, name):
    match = re.search(rf"constexpr\s+\w+\s+{name}\s*=\s*([0-9.]+)f?\s*;", text)
    if not match:
        raise AssertionError(f"{name} not found")
    return float(match.group(1))


def go_constant(text, name):
    match = re.search(rf"^\s*{name}\s*=\s*([0-9.]+)\s*$", text, re.MULTILINE)
    if not match:
        raise AssertionError(f"{name} not found")
    return float(match.group(1))


def go_seconds(text, field):
    match = re.search(rf"{field}:\s*ticks\(([0-9.]+)\)", text)
    if not match:
        raise AssertionError(f"{field} not found in newTiming")
    return float(match.group(1))


class RulesInSync(unittest.TestCase):
    def test_speed_rules(self):
        hud, go = read(PLUGIN / "hud_weapon.h"), read(REPORT / "weapons.go")
        for cpp_name, go_name in [("kHudAccuracyThresholdFraction", "accuracyThresholdFraction"),
                                  ("kHudThresholdSlack", "thresholdSlack"),
                                  ("kHudFullInaccuracyFraction", "fullInaccuracyFraction")]:
            self.assertEqual(cpp_constant(hud, cpp_name), go_constant(go, go_name), cpp_name)

    def test_shot_timing_rules(self):
        hud = read(PLUGIN / "hud_shots.h") + read(PLUGIN / "hud_recovery.h")
        go = read(REPORT / "analyze.go")
        for cpp_name, field in [("kHudFallbackBurstGapTicks", "fallbackBurstGap"), ("kHudLateStopTicks", "lateStop")]:
            self.assertEqual(cpp_constant(hud, cpp_name), go_seconds(go, field) * HUD_TICK_RATE, cpp_name)

    def test_burst_rule(self):
        # The recoil index's decay; the rest of the rule is checked tick for tick by the tests of both
        # (tests/test_recovery.cpp, tools/shotreport/analyze_test.go TestBurstRecovery).
        cpp, go = read(PLUGIN / "hud_recovery.cpp"), read(REPORT / "recovery.go")
        self.assertEqual(cpp_constant(cpp, "kRecoilIndexDecayPerSecond"),
                         go_constant(go, "const recoilIndexDecayPerSecond"))

    def test_weapon_tables(self):
        number = r"([0-9.]+)"
        cpp_rows = re.findall(
            rf'\{{(\d+), "(\w+)", {number}f, {number}f, HudWeaponCategory::(\w+),\s*'
            rf"\{{{number}f, {number}f, {number}f, {number}f, (\d+), (\d+)\}},\s*\{{{number}f, {number}f\}}\}}",
            read(PLUGIN / "hud_weapon_speeds.generated.h"))
        go_rows = re.findall(
            rf'\{{(\d+), "(\w+)", {number}, {number}, category(\w+), '
            rf"weaponRecovery\{{{number}, {number}, {number}, {number}, (\d+), (\d+)\}}, "
            rf"\[2\]float64\{{{number}, {number}\}}\}}",
            read(REPORT / "weapons_generated.go"))
        self.assertGreater(len(cpp_rows), 30)
        self.assertEqual(cpp_rows, go_rows, "regenerate both with tools/gen_weapon_speeds.py")


if __name__ == "__main__":
    unittest.main()
