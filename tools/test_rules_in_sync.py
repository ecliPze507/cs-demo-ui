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
        cpp_pair = rf"\{{{number}f, {number}f\}}"
        go_pair = rf"\[2\]float64\{{{number}, {number}\}}"
        cpp_rows = re.findall(
            rf'\{{(\d+), "(\w+)", {number}f, {number}f, HudWeaponCategory::(\w+),\s*'
            rf"\{{{number}f, {number}f, {number}f, {number}f, (\d+), (\d+)\}},\s*{cpp_pair},\s*"
            rf"\{{{cpp_pair}, {cpp_pair}, {cpp_pair}\}}\}}",
            read(PLUGIN / "hud_weapon_speeds.generated.h"))
        go_rows = re.findall(
            rf'\{{(\d+), "(\w+)", {number}, {number}, category(\w+), '
            rf"weaponRecovery\{{{number}, {number}, {number}, {number}, (\d+), (\d+)\}}, {go_pair}, "
            rf"weaponInaccuracy\{{{go_pair}, {go_pair}, {go_pair}\}}\}}",
            read(REPORT / "weapons_generated.go"))
        self.assertGreater(len(cpp_rows), 30)
        self.assertEqual(cpp_rows, go_rows, "regenerate both with tools/gen_weapon_speeds.py")

    def test_game_shot_rules(self):
        # The rules that judge a shot by the game's own record (FireBullets): the movement term, the recovered gun at a
        # burst's first shot and the punch mark (hud_game_shot.h, tools/shotreport/firebullets.go). The validation's
        # reference judges with its own copy (compare_reference.py), checked here too.
        hud = read(PLUGIN / "hud_game_shot.h")
        go = read(REPORT / "firebullets.go") + read(REPORT / "weapons.go")
        reference = read(ROOT / "tools" / "compare_reference.py")
        for cpp_name, go_name, python_name in [
                ("kHudMoveTermMin", "moveTermLimit", "MOVE_TERM_MIN"),
                ("kHudFreshPenaltyShare", "freshPenaltyShare", "FRESH_PENALTY_SHARE"),
                ("kHudFreshPenaltySlack", "freshPenaltySlack", "FRESH_PENALTY_SLACK"),
                ("kHudFreshEventWindowTicks", "freshEventWindowTicks", "FRESH_EVENT_LOOKBACK_TICKS"),
                ("kHudPunchStepSeconds", "punchStepSeconds", "PUNCH_STEP_SECONDS"),
                ("kHudPunchStepsPerTick", "punchStepsPerTick", "PUNCH_STEPS_PER_TICK"),
                ("kHudPunchDecayExponential", "punchDecayExponential", "PUNCH_DECAY_EXPONENTIAL"),
                ("kHudPunchDecayLinear", "punchDecayLinear", "PUNCH_DECAY_LINEAR"),
                ("kHudPunchVelocityDecay", "punchVelocityDecay", "PUNCH_VELOCITY_DECAY"),
                ("kHudPunchCutoffDegrees", "punchCutoffDegrees", "PUNCH_CUTOFF_DEGREES"),
                ("kHudPunchBulletScale", "punchBulletScale", "PUNCH_BULLET_SCALE"),
                ("kHudPunchBaseLeadTicks", "punchBaseLeadTicks", "PUNCH_BASE_LEAD_TICKS"),
                ("kHudPunchMaxSteps", "punchMaxSteps", "PUNCH_MAX_STEPS"),
                ("kHudPunchSolveSteps", "punchSolveSteps", "PUNCH_SOLVE_STEPS")]:
            value = cpp_constant(hud, cpp_name)
            self.assertEqual(value, go_constant(go, go_name), cpp_name)
            self.assertEqual(value, python_constant(reference, python_name), python_name)
        self.assertEqual(cpp_constant(hud, "kHudEliteItemDefinitionIndex"),
                         go_constant(go, "const eliteItemDefinitionIndex"))
        # The shot before counts for the recovered-gun check only in the same life: the HUD's clock restarts after a
        # jump of more than this many ticks, the report splits a track there.
        self.assertEqual(cpp_constant(read(PLUGIN / "hud_velocity.h"), "kHudMaxTickJump"),
                         go_constant(read(REPORT / "analyze.go"), "const lifeGapTicks"))


def python_constant(text, name):
    match = re.search(rf"^{name}\s*=\s*([0-9.]+)\s*(#.*)?$", text, re.MULTILINE)
    if not match:
        raise AssertionError(f"{name} not found")
    return float(match.group(1))


if __name__ == "__main__":
    unittest.main()
