"""Tests for measure_weapon_speeds.py on a small synthetic reference: python -I -m unittest discover -s tools"""

import csv
import io
import json
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

import gen_weapon_speeds
import measure_weapon_speeds
from test_compare_reference import REFERENCE_HEADER

W = 1 << 3
RECOVERY = (0.3, 0.3, 0.2, 0.2, 0, 0, 0.1, 0.1)  # not used here
INACCURACY = ((0.01, 0.01), (0.01, 0.01), (0.01, 0.01))
TABLE = gen_weapon_speeds.generate([(7, "weapon_ak47", 215.0, 215.0, "Rifle", RECOVERY, INACCURACY, False, False),
                                    (9, "weapon_awp", 200.0, 100.0, "Sniper", RECOVERY, INACCURACY, True, True),
                                    (60, "weapon_m4a1_silencer", 225.0, 225.0, "Rifle", RECOVERY, INACCURACY, True,
                                     False)],
                                   "0" * 40)


def row(tick, speed, weapon="7", mode="0", scoped=0, buttons=W, ducking=0, walking=0, airborne=0, freezetime=0):
    return [tick, tick, "1", "p", 2, 1, 0, 0, 0, speed, 0, 0, f"{speed:.3f}", 1, weapon, "C", mode, scoped, 0, buttons,
            ducking, walking, freezetime, airborne]


def write_reference(path, rows):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        w = csv.writer(handle)
        w.writerow(REFERENCE_HEADER)
        w.writerows(rows)


def runs(weapon, top, ticks, mode="0", scoped=0):
    """Speeding up from 60 u/s to top, then running at it: the ramp passes each speed once."""
    rows = [row(t, 60 + (top - 60) * t / 40, weapon, mode, scoped) for t in range(40)]
    return rows + [row(40 + t, top + (0.004 if t % 2 else -0.004), weapon, mode, scoped) for t in range(ticks)]


class MeasureWeaponSpeedsTest(unittest.TestCase):
    def setUp(self):
        self.folder = Path(tempfile.mkdtemp())
        self.table = self.folder / "table.h"
        self.table.write_text(TABLE, encoding="utf-8")

    def measure(self, rows):
        reference = self.folder / "ref.csv"
        write_reference(reference, rows)
        output = io.StringIO()
        with redirect_stdout(output):
            code = measure_weapon_speeds.main([str(reference), "--table", str(self.table), "--json",
                                               str(self.folder / "out.json"), "--jobs", "1"])
        data = json.loads((self.folder / "out.json").read_text(encoding="utf-8"))
        return code, {(g["weapon_def"], g["weapon_mode"], g["scoped"]): g for g in data["weapons"]}, output.getvalue()

    def test_the_running_plateau_is_the_max_speed(self):
        rows = runs("7", 215.0, 400)
        # Crouch-walking and walking at their own plateaus; jumps, freeze time and standing still don't count.
        rows += [row(500 + t, 73.1, ducking=1) for t in range(300)]
        rows += [row(900 + t, 111.8, walking=1) for t in range(300)]
        rows += [row(1300 + t, 280.0, airborne=1) for t in range(300)]
        rows += [row(1700 + t, 240.0, freezetime=1) for t in range(300)]
        rows += [row(2100 + t, 240.0, buttons=0) for t in range(300)]
        code, groups, output = self.measure(rows)
        self.assertEqual(code, 0, output)
        g = groups[(7, "0", False)]
        self.assertEqual(g["max_speed"], 215.0)
        self.assertEqual(g["crouch_speed"], 73.1)
        self.assertEqual(g["walk_speed"], 111.8)
        self.assertEqual(g["ticks_above"], 0)
        self.assertTrue(g["agrees"])

    def test_scoped_and_silencer_modes_are_compared_as_the_hud_picks_them(self):
        rows = runs("9", 200.0, 300) + runs("9", 100.0, 300, mode="1", scoped=1) + runs("60", 225.0, 300, mode="1")
        code, groups, output = self.measure(rows)
        self.assertEqual(code, 0, output)
        self.assertEqual(groups[(9, "1", True)]["table_speed"], 100.0)
        self.assertEqual(groups[(9, "0", False)]["table_speed"], 200.0)
        # The M4A1-S's m_weaponMode flips with the silencer; its scoped speed is the same.
        self.assertEqual(groups[(60, "1", False)]["table_speed"], 225.0)

    def test_a_table_that_differs_fails(self):
        code, groups, output = self.measure(runs("7", 210.0, 300))
        self.assertEqual(code, 1)
        self.assertFalse(groups[(7, "0", False)]["agrees"])
        self.assertIn("differs", output)

    def test_too_few_ticks_at_the_top_are_not_used(self):
        code, groups, output = self.measure(runs("7", 215.0, 50))
        g = groups[(7, "0", False)]
        self.assertIsNone(g["max_speed"])
        self.assertEqual(g["likely_max_speed"], 215.0)
        self.assertEqual(code, 0, output)


if __name__ == "__main__":
    unittest.main()
