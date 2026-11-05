"""Tests for compare_graph.py: python -I -m unittest discover -s tools -p "test_*.py" """

import contextlib
import csv
import io
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compare_graph  # noqa: E402

HEADER = ["dump", "reason", "frame_tick", "steamid", "kind", "tick", "speed", "fraction", "has_zone", "has_buttons",
          "on_ground", "buttons", "accuracy", "drawn", "verdict", "threshold", "burst_shots", "accurate_before",
          "until_accurate", "tick_read"]


def dump_rows(number, reason, frame, samples, markers=(), summary=None, steamid="7"):
    rows = []
    for tick, speed, buttons in samples:
        rows.append([number, reason, frame, steamid, "sample", tick, speed, f"{speed / 215:.9g}", 1, 1, 1, buttons, 0,
                     1, "", "", "", "", "", ""])
    for tick, speed, verdict in markers:
        rows.append([number, reason, frame, steamid, "marker", tick, speed, "", "", "", "", "", "", "", verdict, "", "",
                     "", "", ""])
    if summary:
        tick, speed, verdict = summary
        rows.append([number, reason, frame, steamid, "summary", tick, speed, "", "", "", "", "", "", "", verdict,
                     "73.0999985", 1, -1, 3, 1])
    return rows


def write(directory, name, rows):
    path = os.path.join(directory, name)
    with open(path, "w", newline="", encoding="utf-8") as f:
        writer = csv.writer(f)
        writer.writerow(HEADER)
        writer.writerows(rows)
    return path


def run(*argv):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        code = compare_graph.main(list(argv))
    return code, out.getvalue()


class CompareGraphTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.mkdtemp()
        self.samples = [(t, 100.0 + t % 7, 8) for t in range(1000, 1641)]
        self.markers = [(1200, 105.0, "moving"), (1500, 20.0, "accurate")]

    def test_identical_rebuilt_graph(self):
        watched = write(self.directory, "w.csv", dump_rows(1, "tick", 1640, self.samples, self.markers,
                                                           (1500, 20.0, "accurate")))
        rebuilt = write(self.directory, "r.csv", dump_rows(1, "restore", 1640, self.samples, self.markers,
                                                           (1500, 20.0, "accurate")))
        code, out = run(watched, rebuilt, "--restores", "--json", os.path.join(self.directory, "out.json"))
        self.assertEqual(code, 0, out)
        self.assertIn("640 of 640 graph ticks bit for bit", out)
        with open(os.path.join(self.directory, "out.json"), encoding="utf-8") as f:
            self.assertTrue(json.load(f)["passed"])

    def test_a_key_a_marker_and_a_speed_bit_are_caught(self):
        changed = [(t, s + (0.00001 if t == 1300 else 0), 520 if t == 1301 else b) for t, s, b in self.samples]
        watched = write(self.directory, "w.csv", dump_rows(1, "tick", 1640, self.samples, self.markers))
        rebuilt = write(self.directory, "r.csv", dump_rows(1, "restore", 1640, changed, self.markers[:1]))
        code, out = run(watched, rebuilt, "--restores")
        self.assertEqual(code, 1)
        self.assertIn("638 of 640 graph ticks bit for bit", out)
        self.assertIn("DIFFER", out)
        # Within a tolerance the speed counts as the same; the key and the marker still don't.
        code, out = run(watched, rebuilt, "--restores", "--speed-tolerance", "0.001")
        self.assertEqual(code, 1)
        self.assertIn("639 of 640", out)

    def test_self_compares_the_first_pass_with_the_rebuild(self):
        rows = dump_rows(1, "tick", 1640, self.samples, self.markers)
        rows += dump_rows(2, "tick", 1700, self.samples)  # a frame only watched once: not compared
        rows += dump_rows(3, "restore", 1640, self.samples[100:], self.markers)  # 99 of the window missing
        path = write(self.directory, "self.csv", rows)
        code, out = run("--self", "--restores", path)
        self.assertEqual(code, 1)
        self.assertIn("1 frames", out)
        self.assertIn("541 of 640 graph ticks bit for bit (0 differ, 99 missing", out)

    def test_shift_lines_up_fast_playback(self):
        later = [(t + 1, s, b) for t, s, b in self.samples]
        watched = write(self.directory, "w.csv", dump_rows(1, "tick", 1640, self.samples, self.markers,
                                                           (1500, 20.0, "accurate")))
        rebuilt = write(self.directory, "r.csv", dump_rows(1, "restore", 1641, later,
                                                           [(t + 1, s, v) for t, s, v in self.markers],
                                                           (1501, 20.0, "accurate")))
        code, out = run(watched, rebuilt, "--restores")  # no frame in common: nothing compared, not a pass
        self.assertEqual(code, 1)
        self.assertIn("nothing to compare", out)
        code, out = run(watched, rebuilt, "--restores", "--shift", "1")
        self.assertEqual(code, 0, out)


if __name__ == "__main__":
    unittest.main()
