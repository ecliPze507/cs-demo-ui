"""Tests for compare_reference.py on small synthetic logs: python -I -m unittest discover -s tools"""

import csv
import io
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

import compare_reference

STEAMID = "76561198000000001"
REFERENCE_HEADER = ["tick", "frame", "steamid", "name", "team", "alive", "x", "y", "z", "vx", "vy", "vz", "speed",
                    "velocity_prop", "weapon_def", "weapon_class", "weapon_mode", "is_scoped", "accuracy_penalty",
                    "buttons", "ducking", "walking", "freezetime"]
GAME_HEADER = ["demo_tick", "paused", "timescale", "skipping", "steamid", "alive", "speed", "speed_source",
               "weapon_def", "is_scoped", "threshold", "shows_threshold", "above_threshold", "buttons",
               "buttons_valid"]
W, D = 1 << 3, 1 << 10
THRESHOLD = 73.1


def speed_at(tick):
    """Speeds that don't repeat within the offsets searched, so only the true offset matches."""
    return float(tick * 37 % 251)


def buttons_at(tick):
    return W if tick * 13 % 97 < 60 else D


def weapon_at(tick):
    return "7" if tick < 1300 else "9"


def write_reference(path, first=900, last=1500):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        w = csv.writer(handle)
        w.writerow(REFERENCE_HEADER)
        for tick in range(first, last):
            w.writerow([tick, tick + 30, STEAMID, "p", 2, 1, 0, 0, 0, speed_at(tick), 0, 0, f"{speed_at(tick):.3f}", 1,
                        weapon_at(tick), "CAK47", 0, 0, 0, buttons_at(tick), 0, 0, 0])


def write_game(path, offset=-2, key_lead=0, speed_error=None, spike_tick=None, weapon_error_tick=None):
    """Game rows for demo ticks 1000..1399: server tick = demo tick + offset; keys key_lead ticks ahead of it."""
    with open(path, "w", newline="", encoding="utf-8") as handle:
        w = csv.writer(handle)
        w.writerow(GAME_HEADER)
        for demo_tick in range(1000, 1400):
            server_tick = demo_tick + offset
            speed = speed_at(server_tick)
            if speed_error is not None and demo_tick % 10 == 0:
                speed += speed_error
            if demo_tick == spike_tick:
                speed = 450.0
            weapon = weapon_at(server_tick)
            if demo_tick == weapon_error_tick:
                weapon = "1"
            w.writerow([demo_tick, 0, "1.000", 0, STEAMID, 1, f"{speed:.3f}", "networked", weapon, 0, THRESHOLD, 1,
                        int(speed > THRESHOLD), buttons_at(server_tick + key_lead), 1])


def run(reference, game):
    output = io.StringIO()
    with redirect_stdout(output):
        code = compare_reference.main([str(reference), str(game)])
    return code, output.getvalue()


class CompareReferenceTest(unittest.TestCase):
    def setUp(self):
        self.folder = Path(tempfile.mkdtemp())
        self.reference = self.folder / "ref.csv"
        self.game = self.folder / "game.csv"
        write_reference(self.reference)

    def check(self, output, name):
        line = next(line for line in output.splitlines() if line.strip().startswith(name))
        return line.split()[len(name.split())]

    def test_matching_logs_pass_and_the_offset_is_found(self):
        write_game(self.game, offset=-2)
        code, output = run(self.reference, self.game)
        self.assertEqual(code, 0, output)
        self.assertIn("server tick = demo tick -2", output)
        for name in ("speed", "threshold", "weapon", "button W", "button D", "key timing", "spikes"):
            self.assertEqual(self.check(output, name), "PASS", f"{name}\n{output}")

    def test_keys_ahead_of_the_speed_fail_key_timing_only(self):
        write_game(self.game, offset=-2, key_lead=4)
        code, output = run(self.reference, self.game)
        self.assertEqual(code, 1)
        self.assertEqual(self.check(output, "key timing"), "FAIL")
        self.assertIn("keys shown 4 ticks ahead of the speed", output)
        self.assertEqual(self.check(output, "button W"), "PASS", output)

    def test_wrong_speeds_fail(self):
        write_game(self.game, offset=-2, speed_error=20.0)
        code, output = run(self.reference, self.game)
        self.assertEqual(code, 1)
        self.assertEqual(self.check(output, "speed"), "FAIL", output)

    def test_one_tick_of_jitter_is_tolerated(self):
        # Every row one tick late: values match the neighbouring tick, the strict figure drops.
        write_game(self.game, offset=-2)
        rows = list(csv.reader(open(self.game, newline="", encoding="utf-8")))
        for row in rows[1::7]:
            row[0] = str(int(row[0]) + 1) if row[0].isdigit() else row[0]
        rows = [rows[0]] + sorted(rows[1:], key=lambda r: int(r[0]))
        with open(self.game, "w", newline="", encoding="utf-8") as handle:
            csv.writer(handle).writerows(rows)
        code, output = run(self.reference, self.game)
        self.assertEqual(self.check(output, "speed"), "PASS", output)

    def test_a_spike_fails(self):
        write_game(self.game, offset=-2, spike_tick=1200)
        code, output = run(self.reference, self.game)
        self.assertEqual(code, 1)
        self.assertEqual(self.check(output, "spikes"), "FAIL", output)

    def test_a_wrong_weapon_fails(self):
        write_game(self.game, offset=-2, weapon_error_tick=1100)
        code, output = run(self.reference, self.game)
        self.assertEqual(code, 1)
        self.assertEqual(self.check(output, "weapon"), "FAIL", output)

    def test_a_log_without_movement_is_no_data(self):
        # A paused match: nobody moves, so every offset matches and none can be trusted.
        write_game(self.game, offset=-2)
        rows = list(csv.reader(open(self.game, newline="", encoding="utf-8")))
        for row in rows[1:]:
            row[6] = "0.000"
        with open(self.game, "w", newline="", encoding="utf-8") as handle:
            csv.writer(handle).writerows(rows)
        code, output = run(self.reference, self.game)
        self.assertEqual(code, 1)
        self.assertIn("too little movement", output)
        self.assertIn("All files (0 of 1 with data): no data", output)

    def test_without_key_data_key_timing_is_no_data(self):
        write_game(self.game, offset=-2)
        rows = list(csv.reader(open(self.game, newline="", encoding="utf-8")))
        for row in rows[1:]:
            row[14] = "0"
        with open(self.game, "w", newline="", encoding="utf-8") as handle:
            csv.writer(handle).writerows(rows)
        code, output = run(self.reference, self.game)
        self.assertEqual(self.check(output, "key timing"), "no")
        self.assertEqual(self.check(output, "button W"), "no")
        self.assertEqual(code, 0, output)

    def test_a_weapon_switch_is_ignored_near_the_switch(self):
        # The game switches 2 ticks early (shown before the reference has it): ignored within 2 ticks of the switch.
        write_game(self.game, offset=-2)
        rows = list(csv.reader(open(self.game, newline="", encoding="utf-8")))
        for row in rows[1:]:
            if int(row[0]) - 2 in (1298, 1299):
                row[8] = "9"
        with open(self.game, "w", newline="", encoding="utf-8") as handle:
            csv.writer(handle).writerows(rows)
        code, output = run(self.reference, self.game)
        self.assertEqual(self.check(output, "weapon"), "PASS", output)


if __name__ == "__main__":
    unittest.main()
