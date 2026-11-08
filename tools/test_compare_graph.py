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
          "until_accurate", "tick_read", "hit", "by_hit", "hit_punch_ms"]
HEADER_BEFORE_HITS = [c for c in HEADER if c not in ("hit", "by_hit", "hit_punch_ms")]  # dumps before 5 Nov 2026


def dump_rows(number, reason, frame, samples, markers=(), summary=None, steamid="7", hits=(), by_hit=0, punch=None):
    """A dump's rows as HudCsvWriteGraphDump writes them; hits: the samples' ticks with a hit, by_hit: the summary's,
    punch: {tick: the hit's aim punch ms}."""
    punch = punch or {}
    base = {"dump": number, "reason": reason, "frame_tick": frame, "steamid": steamid}
    rows = [{**base, "kind": "sample", "tick": tick, "speed": speed, "fraction": f"{speed / 215:.9g}", "has_zone": 1,
             "has_buttons": 1, "on_ground": 1, "buttons": buttons, "accuracy": 0, "drawn": 1, "hit": int(tick in hits),
             "hit_punch_ms": punch.get(tick, "")}
            for tick, speed, buttons in samples]
    rows += [{**base, "kind": "marker", "tick": tick, "speed": speed, "verdict": verdict}
             for tick, speed, verdict in markers]
    if summary:
        tick, speed, verdict = summary
        rows.append({**base, "kind": "summary", "tick": tick, "speed": speed, "verdict": verdict,
                     "threshold": "73.0999985", "burst_shots": 1, "accurate_before": -1, "until_accurate": 3,
                     "tick_read": 1, "by_hit": by_hit})
    return rows


def write(directory, name, rows, header=HEADER):
    path = os.path.join(directory, name)
    with open(path, "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, header, extrasaction="ignore")
        writer.writeheader()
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

    def test_a_hit_and_a_tagged_stop_are_caught(self):
        summary = (1500, 20.0, "accurate")
        watched = write(self.directory, "w.csv", dump_rows(1, "tick", 1640, self.samples, self.markers, summary,
                                                           hits={1300}, by_hit=1))
        rebuilt = write(self.directory, "r.csv", dump_rows(1, "restore", 1640, self.samples, self.markers, summary,
                                                           hits={1301}, by_hit=0))
        code, out = run(watched, rebuilt, "--restores")
        self.assertEqual(code, 1)
        self.assertIn("638 of 640 graph ticks bit for bit", out)
        self.assertIn("differing fields: {'hit': 2}", out)
        self.assertIn("last burst: {'by_hit': ('1', '0')}", out)

    def test_a_hit_punch_time_is_caught(self):
        watched = write(self.directory, "w.csv", dump_rows(1, "tick", 1640, self.samples, hits={1300},
                                                           punch={1300: 25}))
        same = write(self.directory, "s.csv", dump_rows(1, "restore", 1640, self.samples, hits={1300},
                                                        punch={1300: 25}))
        unknown = write(self.directory, "u.csv", dump_rows(1, "restore", 1640, self.samples, hits={1300}))
        code, out = run(watched, same, "--restores")
        self.assertEqual(code, 0, out)
        code, out = run(watched, unknown, "--restores")
        self.assertEqual(code, 1)
        self.assertIn("differing fields: {'hit_punch_ms': 1}", out)

    def test_dumps_before_hits_leave_them_out_and_say_so(self):
        summary = (1500, 20.0, "accurate")
        watched = write(self.directory, "w.csv", dump_rows(1, "tick", 1640, self.samples, self.markers, summary),
                        HEADER_BEFORE_HITS)
        rebuilt = write(self.directory, "r.csv", dump_rows(1, "restore", 1640, self.samples, self.markers, summary,
                                                           hits={1300}, by_hit=1))
        code, out = run(watched, rebuilt, "--restores")
        self.assertEqual(code, 0, out)
        self.assertIn("not compared: by_hit, hit, hit_punch_ms", out)

    def test_a_missing_column_is_an_error(self):
        path = write(self.directory, "w.csv", dump_rows(1, "tick", 1640, self.samples),
                     [c for c in HEADER if c != "drawn"])
        with self.assertRaises(SystemExit) as raised, contextlib.redirect_stdout(io.StringIO()):
            compare_graph.main(["--self", path])
        self.assertIn("no column drawn", str(raised.exception.code))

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
