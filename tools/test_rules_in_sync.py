"""The HUD (C++), the shot report and the history writer (Go) share rules, written in each language, and the comparisons
(compare_reference.py, compare_graph.py) write some of the same constants in their own code. This fails when one side
changes without the others: python -I -m unittest discover -s tools"""

import ast
import re
import unittest
from fractions import Fraction
from pathlib import Path

import gen_weapon_speeds

ROOT = Path(__file__).resolve().parent.parent
PLUGIN = ROOT / "plugin" / "cs2-server-plugin"
REPORT = ROOT / "tools" / "shotreport"
HISTORY = ROOT / "tools" / "history"
HUD_TICK_RATE = 64  # the HUD's tick constants are counted at 64 ticks


def read(path):
    return path.read_text(encoding="utf-8")


def hud_sources():
    """The HUD's own C++ files, whichever of them holds a constant."""
    return "\n".join(read(p) for p in sorted(PLUGIN.glob("hud_*")) if p.suffix in (".h", ".cpp"))


def go_sources(folder):
    return "\n".join(read(p) for p in sorted(folder.glob("*.go")) if not p.name.endswith("_test.go"))


def compare_reference_source():
    return read(ROOT / "tools" / "compare_reference.py")


def evaluate(expression, exact=False):
    """A number, maybe negative, or a sum or difference of numbers (1.0 - 1e-9). exact: as Go works out a constant,
    exactly and then rounded to a float64; else in doubles, as C++ and Python do."""
    expression = expression.strip()

    def value(node):
        if isinstance(node, ast.Constant) and type(node.value) in (int, float):
            return Fraction(ast.get_source_segment(expression, node)) if exact else node.value
        if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.USub):
            return -value(node.operand)
        if isinstance(node, ast.BinOp) and isinstance(node.op, (ast.Add, ast.Sub)):
            left, right = value(node.left), value(node.right)
            return left + right if isinstance(node.op, ast.Add) else left - right
        raise AssertionError(f"not a number: {expression}")

    return float(value(ast.parse(expression, mode="eval").body))


def cpp_constant(text, name):
    match = re.search(rf"constexpr\s+\w+\s+{name}\s*=\s*([^;]+);", text)
    if not match:
        raise AssertionError(f"{name} not found")
    return evaluate(re.sub(r"(?<=[0-9.])[fF]\b", "", match.group(1)))


def go_constant(text, name):
    match = re.search(rf"^\s*{name}\s*=\s*([-+0-9.eE ]+?)\s*(//.*)?$", text, re.MULTILINE)
    if not match:
        raise AssertionError(f"{name} not found")
    return evaluate(match.group(1), exact=True)


def python_constant(text, name):
    """A module-level NAME = value, or one name of NAME, OTHER = value, value."""
    for node in ast.parse(text).body:
        if not isinstance(node, ast.Assign) or len(node.targets) != 1:
            continue
        target, value = node.targets[0], node.value
        if isinstance(target, ast.Name) and target.id == name:
            return evaluate(ast.get_source_segment(text, value))
        if isinstance(target, ast.Tuple) and isinstance(value, ast.Tuple) and len(target.elts) == len(value.elts):
            for element, part in zip(target.elts, value.elts):
                if isinstance(element, ast.Name) and element.id == name:
                    return evaluate(ast.get_source_segment(text, part))
    raise AssertionError(f"{name} not found")


def integer(text):
    """An integer literal or a shift of two, as C++ (with u suffixes) and Go write them."""
    parts = [int(p.strip().rstrip("uUlL"), 0) for p in text.split("<<")]
    return parts[0] << parts[1] if len(parts) == 2 else parts[0]


def go_seconds(text, field):
    match = re.search(rf"{field}:\s*ticks\(([0-9.]+)\)", text)
    if not match:
        raise AssertionError(f"{field} not found in newTiming")
    return float(match.group(1))


class RulesInSync(unittest.TestCase):
    def test_speed_rules(self):
        hud, go, reference = hud_sources(), go_sources(REPORT), compare_reference_source()
        for cpp_name, go_name, python_name in [
                ("kHudAccuracyThresholdFraction", "accuracyThresholdFraction", "ACCURACY_FRACTION"),
                ("kHudThresholdSlack", "thresholdSlack", "THRESHOLD_SLACK"),
                ("kHudFullInaccuracyFraction", "fullInaccuracyFraction", None)]:
            value = cpp_constant(hud, cpp_name)
            self.assertEqual(value, go_constant(go, go_name), cpp_name)
            if python_name:
                self.assertEqual(value, python_constant(reference, python_name), python_name)

    def test_shot_timing_rules(self):
        hud, go, reference = hud_sources(), go_sources(REPORT), compare_reference_source()
        for cpp_name, field, python_name in [
                ("kHudFallbackBurstGapTicks", "fallbackBurstGap", "FALLBACK_BURST_GAP_TICKS"),
                ("kHudLateStopTicks", "lateStop", "LATE_STOP_TICKS")]:
            value = cpp_constant(hud, cpp_name)
            self.assertEqual(value, go_seconds(go, field) * HUD_TICK_RATE, cpp_name)
            self.assertEqual(value, python_constant(reference, python_name), python_name)
        # The codes the log's timing_ticks column carries besides a tick count.
        for cpp_name, python_name in [("kHudTimingPending", "TIMING_PENDING"), ("kHudKeptMoving", "KEPT_MOVING"),
                                      ("kHudTimingUnknown", "TIMING_UNKNOWN")]:
            self.assertEqual(cpp_constant(hud, cpp_name), python_constant(reference, python_name), python_name)

    def test_burst_rule(self):
        # The recoil index's decay and the recovered tolerance; for the rest of the rule, the tests of the HUD and the
        # report have the same cases, copied by hand (tests/test_recovery.cpp, tools/shotreport/analyze_test.go
        # TestBurstRecovery).
        hud, go, reference = hud_sources(), go_sources(REPORT), compare_reference_source()
        for cpp_name, go_name, python_name in [
                ("kRecoilIndexDecayPerSecond", "const recoilIndexDecayPerSecond", "RECOIL_INDEX_DECAY_PER_SECOND"),
                ("kRecoveredProgress", "const recoveredProgress", "RECOVERED_PROGRESS")]:
            value = cpp_constant(hud, cpp_name)
            self.assertEqual(value, go_constant(go, go_name), cpp_name)
            self.assertEqual(value, python_constant(reference, python_name), python_name)

    def test_weapon_tables(self):
        rows = gen_weapon_speeds.read_table()
        self.assertGreater(len(rows), 30)
        self.assertEqual(rows, gen_weapon_speeds.read_go_table(), "regenerate both with tools/gen_weapon_speeds.py")
        # Both as the generator writes them, so no row is edited by hand or missed by the readers.
        commit = gen_weapon_speeds.source_commit(gen_weapon_speeds.OUTPUT)
        self.assertEqual(gen_weapon_speeds.generate(rows, commit), read(gen_weapon_speeds.OUTPUT))
        self.assertEqual(gen_weapon_speeds.generate_go(rows, commit), read(gen_weapon_speeds.GO_OUTPUT))

    def test_game_shot_rules(self):
        # The rules that judge a shot by the game's own record (FireBullets): the movement term, the recovered gun at a
        # burst's first shot and the punch mark (hud_game_shot.h, tools/shotreport/firebullets.go). The validation's
        # reference judges with its own copy (compare_reference.py), checked here too.
        hud, go, reference = hud_sources(), go_sources(REPORT), compare_reference_source()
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
                ("kHudPunchSolveSteps", "punchSolveSteps", "PUNCH_SOLVE_STEPS"),
                ("kHudEliteItemDefinitionIndex", "const eliteItemDefinitionIndex", "ELITE_ITEM_DEF")]:
            value = cpp_constant(hud, cpp_name)
            self.assertEqual(value, go_constant(go, go_name), cpp_name)
            self.assertEqual(value, python_constant(reference, python_name), python_name)
        # The shot before counts for the recovered-gun check only in the same life: the HUD's clock restarts after a
        # jump of more than this many ticks, the report splits a track there. The comparison ends the first-shot
        # tally's watched stretches there.
        max_jump = cpp_constant(hud, "kHudMaxTickJump")
        self.assertEqual(max_jump, go_constant(go, "const lifeGapTicks"))
        self.assertEqual(max_jump, python_constant(reference, "WATCH_GAP_TICKS"))
        self.assertEqual(max_jump, python_constant(reference, "LIFE_GAP_TICKS"))

    def test_history_reader(self):
        # tools/history rebuilds the graph's history from a demo as the plugin records it live: the same hit rule,
        # crouch flag and player key. The validation's hit checks use the hit rule too (compare_reference.py).
        hud, go = hud_sources(), go_sources(HISTORY)
        min_drop = cpp_constant(hud, "kHudHitMinDrop")
        self.assertEqual(min_drop, go_constant(go, "const hitMinDrop"))
        self.assertEqual(min_drop, python_constant(compare_reference_source(), "HIT_MIN_DROP"))
        cpp_ducking = re.search(r"constexpr\s+\w+\s+kFlDucking\s*=\s*([^;]+);", hud)
        go_ducking = re.search(r"^const flDucking\s*=\s*(.+?)\s*$", go, re.MULTILINE)
        self.assertTrue(cpp_ducking and go_ducking, "kFlDucking / flDucking not found")
        self.assertEqual(integer(cpp_ducking.group(1)), integer(go_ducking.group(1)))
        cpp_key = re.search(r"constexpr\s+\w+\s+kHudBotKeyMark\s*=\s*([^;]+);", hud)
        go_key = re.search(r"^const botKeyBase\s*=\s*(.+?)\s*$", go, re.MULTILINE)
        self.assertTrue(cpp_key and go_key, "kHudBotKeyMark / botKeyBase not found")
        self.assertEqual(integer(cpp_key.group(1)), integer(go_key.group(1)))

    def test_graph_window(self):
        # compare_graph.py compares the graph's window: the ticks the history keeps (hud_speed_history.h).
        self.assertEqual(cpp_constant(hud_sources(), "kHudHistoryTicks"),
                         python_constant(read(ROOT / "tools" / "compare_graph.py"), "HISTORY_TICKS"))


if __name__ == "__main__":
    unittest.main()
