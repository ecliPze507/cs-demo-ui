"""Tests for compare_reference.py on small synthetic logs: python -I -m unittest discover -s tools"""

import csv
import io
import json
import tempfile
import unittest
from collections import defaultdict
from contextlib import redirect_stdout
from pathlib import Path

import compare_reference

STEAMID = "76561198000000001"
REFERENCE_HEADER = ["tick", "frame", "steamid", "name", "team", "alive", "x", "y", "z", "vx", "vy", "vz", "speed",
                    "velocity_prop", "weapon_def", "weapon_class", "weapon_mode", "is_scoped", "accuracy_penalty",
                    "buttons", "ducking", "walking", "freezetime", "airborne"]
GAME_HEADER = ["demo_tick", "paused", "timescale", "skipping", "steamid", "alive", "speed", "speed_source",
               "weapon_def", "is_scoped", "threshold", "shows_threshold", "above_threshold", "buttons",
               "buttons_valid", "on_ground", "shots", "shot_verdict"]
W, D = 1 << 3, 1 << 10
THRESHOLD = 73.1


def speed_at(tick):
    """Speeds that don't repeat within the offsets searched, so only the true offset matches. From 1100 to 1149 the
    player stands nearly still (accurate shots), from 1160 to 1179 crouch-walks; elsewhere the speed jumps by 37 u/s a
    tick."""
    if 1100 <= tick < 1150:
        return 10.0 + tick % 5
    if 1160 <= tick < 1180:  # crouch-walking: a hair over the threshold, which still counts as below it
        return THRESHOLD + 0.3
    return float(tick * 37 % 251)


def buttons_at(tick):
    return W if tick * 13 % 97 < 60 else D


def weapon_at(tick):
    return "7" if tick < 1300 else "9"


def airborne_at(tick):
    return 1200 <= tick < 1210


def verdict_at(tick):
    if airborne_at(tick):
        return "in_air"
    return "accurate" if not is_above(speed_at(tick)) else "moving"


def is_above(speed):
    return speed > THRESHOLD * compare_reference.THRESHOLD_SLACK


# Shots where the verdict doesn't change within a tick, so the verdict check counts them; some in the jump.
SHOT_TICKS = [t for t in range(1010, 1390, 5) if len({verdict_at(t + d) for d in (-1, 0, 1)}) == 1]


def write_shots(path, ticks=SHOT_TICKS):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        w = csv.writer(handle)
        w.writerow(["tick", "steamid", "source", "weapon"])
        for tick in ticks:
            w.writerow([tick, STEAMID, "game_event", "weapon_ak47"])
            w.writerow([tick, STEAMID, "last_shot_time", "AK-47"])


def write_reference(path, first=900, last=1500):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        w = csv.writer(handle)
        w.writerow(REFERENCE_HEADER)
        for tick in range(first, last):
            w.writerow([tick, tick + 30, STEAMID, "p", 2, 1, 0, 0, 0, speed_at(tick), 0, 0, f"{speed_at(tick):.3f}", 1,
                        weapon_at(tick), "CAK47", 0, 0, 0, buttons_at(tick), 0, 0, 0, int(airborne_at(tick))])


def write_limits(path, speeds=None):
    """Measured max speeds as measure_weapon_speeds.py writes them. By default both test weapons run at 215 u/s, so
    the threshold is THRESHOLD for both."""
    speeds = speeds if speeds is not None else {"7": 215.0, "9": 215.0}
    weapons = [{"weapon_def": int(d), "weapon_mode": "0", "scoped": False, "max_speed": v} for d, v in speeds.items()]
    Path(path).write_text(json.dumps({"weapons": weapons}), encoding="utf-8")


def write_game(path, offset=-2, key_lead=0, speed_error=None, spike_tick=None, weapon_error_tick=None,
               shot_ticks=SHOT_TICKS, verdict_errors=(), ground_error_ticks=(), threshold=THRESHOLD):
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
            shots = shot_ticks.count(server_tick)
            verdict = verdict_at(server_tick) if shots else ""
            if server_tick in verdict_errors:
                verdict = "moving" if verdict == "accurate" else "accurate"
            on_ground = not airborne_at(server_tick)
            if server_tick in ground_error_ticks:
                on_ground = not on_ground
            w.writerow([demo_tick, 0, "1.000", 0, STEAMID, 1, f"{speed:.3f}", "networked", weapon, 0, threshold, 1,
                        int(is_above(speed)), buttons_at(server_tick + key_lead), 1, int(on_ground), shots, verdict])


def run(reference, game, shots=None, limits=None):
    output = io.StringIO()
    arguments = [str(reference), str(game)] + (["--shots", str(shots)] if shots else [])
    arguments += ["--limits", str(limits if limits else Path(reference).parent / "limits.json")]
    with redirect_stdout(output):
        code = compare_reference.main(arguments)
    return code, output.getvalue()


class CompareReferenceTest(unittest.TestCase):
    def setUp(self):
        self.folder = Path(tempfile.mkdtemp())
        self.reference = self.folder / "ref.csv"
        self.game = self.folder / "game.csv"
        write_reference(self.reference)
        write_limits(self.folder / "limits.json")

    def check(self, output, name):
        line = next(line for line in output.splitlines() if line.strip().startswith(name))
        return line.split()[len(name.split())]

    def test_matching_logs_pass_and_the_offset_is_found(self):
        write_game(self.game, offset=-2)
        code, output = run(self.reference, self.game)
        self.assertEqual(code, 0, output)
        self.assertIn("server tick = demo tick -2", output)
        for name in ("speed", "limit", "threshold", "weapon", "button W", "button D", "key timing", "spikes"):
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


    def test_shots_and_ground_pass_when_they_match(self):
        write_game(self.game, offset=-2)
        write_shots(self.folder / "shots.csv")
        code, output = run(self.reference, self.game, self.folder / "shots.csv")
        self.assertEqual(code, 0, output)
        self.assertIn("from weapon_fire game events", output)
        for name in ("ground", "shots found", "shots real", "shot verdict"):
            self.assertEqual(self.check(output, name), "PASS", f"{name}\n{output}")
        # All but the shots in the first ticks of the log, before it counts (a seek settling).
        counted = int(next(l for l in output.splitlines() if "shots found" in l).split(" of ")[1].split()[0])
        self.assertGreaterEqual(counted, 20)
        self.assertGreater(len(SHOT_TICKS), counted)
        self.assertTrue(any(verdict_at(t) == "accurate" for t in SHOT_TICKS))
        self.assertTrue(any(verdict_at(t) == "in_air" for t in SHOT_TICKS))

    def test_a_shot_two_ticks_late_still_matches(self):
        late = SHOT_TICKS[10:15]
        write_game(self.game, offset=-2, shot_ticks=[t + 2 if t in late else t for t in SHOT_TICKS])
        write_shots(self.folder / "shots.csv")
        code, output = run(self.reference, self.game, self.folder / "shots.csv")
        self.assertEqual(self.check(output, "shots found"), "PASS", output)
        self.assertEqual(self.check(output, "shots real"), "PASS", output)

    def test_shots_are_checked_on_a_log_that_skips_ticks(self):
        # The game logs one row per frame: at ~35 fps, every other tick. A skipped tick's shots go into the next row.
        write_game(self.game, offset=-2)
        rows = list(csv.reader(open(self.game, newline="", encoding="utf-8")))
        header, kept, carried = rows[0], [], (0, "")
        shots_column, verdict_column = header.index("shots"), header.index("shot_verdict")
        for row in rows[1:]:
            shots = int(row[shots_column]) + carried[0]
            verdict = row[verdict_column] or carried[1]
            if int(row[0]) % 2:
                carried = (shots, verdict)
                continue
            row[shots_column], row[verdict_column] = str(shots), verdict if shots else ""
            carried = (0, "")
            kept.append(row)
        with open(self.game, "w", newline="", encoding="utf-8") as handle:
            csv.writer(handle).writerows([header] + kept)
        write_shots(self.folder / "shots.csv")
        code, output = run(self.reference, self.game, self.folder / "shots.csv")
        for name in ("shots found", "shots real"):
            self.assertEqual(self.check(output, name), "PASS", f"{name}\n{output}")
        counted = int(next(l for l in output.splitlines() if "shots found" in l).split(" of ")[1].split()[0])
        self.assertGreaterEqual(counted, 20)

    def test_missed_and_extra_shots_fail(self):
        missed = SHOT_TICKS[12]
        extra = next(t for t in range(1100, 1300) if all(abs(t - s) > 4 for s in SHOT_TICKS))
        write_game(self.game, offset=-2, shot_ticks=[t for t in SHOT_TICKS if t != missed] + [extra])
        write_shots(self.folder / "shots.csv")
        code, output = run(self.reference, self.game, self.folder / "shots.csv")
        self.assertEqual(code, 1)
        self.assertEqual(self.check(output, "shots found"), "FAIL", output)
        self.assertEqual(self.check(output, "shots real"), "FAIL", output)

    def test_a_wrong_verdict_fails(self):
        accurate = next(t for t in SHOT_TICKS if verdict_at(t) == "accurate")
        write_game(self.game, offset=-2, verdict_errors=(accurate,))
        write_shots(self.folder / "shots.csv")
        code, output = run(self.reference, self.game, self.folder / "shots.csv")
        self.assertEqual(code, 1)
        self.assertEqual(self.check(output, "shot verdict"), "FAIL", output)

    def test_a_wrong_ground_state_fails_but_not_next_to_a_landing(self):
        write_game(self.game, offset=-2, ground_error_ticks=(1209, 1210))
        code, output = run(self.reference, self.game)
        self.assertEqual(self.check(output, "ground"), "PASS", output)
        write_game(self.game, offset=-2, ground_error_ticks=range(1100, 1110))
        code, output = run(self.reference, self.game)
        self.assertEqual(self.check(output, "ground"), "FAIL", output)

    def test_a_wrong_hud_limit_fails_the_limit_check(self):
        write_game(self.game, offset=-2, threshold=THRESHOLD + 1)
        code, output = run(self.reference, self.game)
        self.assertEqual(code, 1)
        self.assertEqual(self.check(output, "limit"), "FAIL", output)
        self.assertIn("HUD 74.10, reference 73.10", output)

    def test_the_reference_is_judged_with_its_own_limit_not_the_huds(self):
        # The HUD's table says 215 u/s, the demos 200: the HUD's limit (73.1) is too high by 5.1 u/s. Judged with the
        # HUD's own limit, as before G1, the crouch-walk at 73.4 u/s and the shots would all pass.
        write_game(self.game, offset=-2)
        write_shots(self.folder / "shots.csv")
        write_limits(self.folder / "limits.json", {"7": 200.0, "9": 200.0})
        code, output = run(self.reference, self.game, self.folder / "shots.csv")
        self.assertEqual(code, 1)
        for name in ("limit", "threshold", "shot verdict"):
            self.assertEqual(self.check(output, name), "FAIL", f"{name}\n{output}")
        self.assertEqual(self.check(output, "speed"), "PASS", output)

    def test_a_weapon_without_a_measured_speed_is_counted_not_checked(self):
        write_game(self.game, offset=-2)
        write_shots(self.folder / "shots.csv")
        write_limits(self.folder / "limits.json", {"7": 215.0})
        code, output = run(self.reference, self.game, self.folder / "shots.csv")
        self.assertEqual(code, 0, output)
        line = next(l for l in output.splitlines() if l.strip().startswith("unmeasured") and "All" not in l)
        ticks = int(line.split("info")[1].split()[0])
        self.assertGreater(ticks, 50, line)
        self.assertEqual(self.check(output, "limit"), "PASS", output)

    def test_without_a_shots_file_the_shot_checks_are_no_data(self):
        write_game(self.game, offset=-2)
        code, output = run(self.reference, self.game)
        self.assertEqual(code, 0, output)
        self.assertEqual(self.check(output, "shots found"), "no")
        self.assertEqual(self.check(output, "ground"), "PASS")



class TimingAndGlideTest(unittest.TestCase):
    """The shot timing, timing text, panel text and glide checks, on hand-made rows."""

    LIMITS = {("7", "0", False): 73.1}

    def reference(self, speeds, steamid=STEAMID, airborne=()):
        from types import SimpleNamespace
        rows = {(steamid, t): SimpleNamespace(alive=True, speed=v, weapon_def="7", weapon_mode="0", scoped=False,
                                              airborne=t in airborne, buttons=0)
                for t, v in speeds.items()}
        return compare_reference.Reference(rows)

    def burst_rows(self, burst_tick, verdict, ticks, text=None):
        text = compare_reference.timing_text(verdict, ticks) if text is None else text
        return [{"steamid": STEAMID, "burst_tick": str(burst_tick), "burst_verdict": verdict,
                 "timing_ticks": str(ticks), "timing_text": text, "paused": "0", "skipping": "0", "settled": True}]

    def run_timing(self, reference, rows, shots, offset=0):
        tallies = {name: compare_reference.Tally() for name in compare_reference.CHECKS}
        mismatches = defaultdict(list)
        compare_reference.compare_timing(rows, reference, offset, {STEAMID: shots}, self.LIMITS, tallies, mismatches)
        return tallies, mismatches

    def test_the_timing_text_port_matches_the_huds(self):
        # The cases of test_shots.cpp's "Timing text".
        text = compare_reference.timing_text
        self.assertEqual(text("accurate", 3), "stopped 47 ms before")
        self.assertEqual(text("accurate", 0), "stopped just before")
        self.assertEqual(text("accurate", 96), "stopped 1.5 s before")
        self.assertEqual(text("accurate", -1), "")
        self.assertEqual(text("moving", -1), "")
        self.assertEqual(text("moving", 2), "31 ms too early")
        self.assertEqual(text("in_air", -2), "no stop within 0.5 s")

    def test_the_panel_text_port_matches_the_huds(self):
        # The cases of test_panel_model.cpp's "Distance to the limit agrees with the word".
        text = compare_reference.expected_panel_text
        self.assertEqual(text(True, True, 10.0, 76.5), ("accurate", "67 under limit"))
        self.assertEqual(text(True, True, 75.4, 76.5), ("accurate", "2 under limit"))
        self.assertEqual(text(True, True, 76.9, 76.5), ("accurate", "at the limit"))
        self.assertEqual(text(True, True, 77.0, 76.5), ("moving", "just over limit"))
        self.assertEqual(text(True, True, 77.6, 76.5), ("moving", "1 over limit"))
        self.assertEqual(text(True, True, 156.1, 73.1), ("moving", "83 over limit"))
        # Logged at a rounding boundary: either reading passes.
        self.assertTrue(compare_reference.panel_text_matches("moving", "82 over limit", True, True, 155.5, 73.1)[0])
        self.assertFalse(compare_reference.panel_text_matches("moving", "81 over limit", True, True, 155.5, 73.1)[0])
        self.assertEqual(text(True, False, 225.0, 76.5), ("in_air", "no accuracy in the air"))
        self.assertEqual(text(False, True, 225.0, 76.5), ("no_limit", "no accuracy limit"))

    def test_accurate_and_moving_timings_are_checked_to_a_tick(self):
        # Running until tick 150, stopped from 150 on: a shot at 160 was 10 ticks after stopping, one at 140 came 10
        # ticks too early.
        reference = self.reference({t: (200.0 if t < 150 else 10.0) for t in range(0, 300)})
        tallies, _ = self.run_timing(reference, self.burst_rows(160, "accurate", 10) +
                                     self.burst_rows(140, "moving", 10), [140, 160])
        self.assertEqual((tallies["shot timing"].total, tallies["shot timing"].ok, tallies["shot timing"].strict),
                         (2, 2, 2))
        self.assertEqual(tallies["timing text"].ok, 2)

        # A tick off passes but isn't strict; three ticks off fails.
        tallies, _ = self.run_timing(reference, self.burst_rows(160, "accurate", 11), [160])
        self.assertEqual((tallies["shot timing"].ok, tallies["shot timing"].strict), (1, 0))
        tallies, mismatches = self.run_timing(reference, self.burst_rows(160, "accurate", 13), [160])
        self.assertEqual(tallies["shot timing"].ok, 0)
        self.assertIn("reference 10", mismatches["shot timing"][0])

    def test_the_timing_follows_the_reference_shot_not_the_huds_tick(self):
        # The HUD logged the shot a tick late (no frame on 160): its 11 ticks are one off the reference's 10.
        reference = self.reference({t: (200.0 if t < 150 else 10.0) for t in range(0, 300)})
        tallies, _ = self.run_timing(reference, self.burst_rows(161, "accurate", 11), [160])
        self.assertEqual((tallies["shot timing"].ok, tallies["shot timing"].strict), (1, 0))

    def test_kept_moving_and_wrong_text(self):
        reference = self.reference({t: 200.0 for t in range(0, 300)})
        rows = self.burst_rows(100, "moving", -2) + self.burst_rows(200, "moving", -2, text="31 ms too early")
        tallies, mismatches = self.run_timing(reference, rows, [100, 200])
        self.assertEqual((tallies["shot timing"].total, tallies["shot timing"].ok), (2, 2))
        self.assertEqual((tallies["timing text"].total, tallies["timing text"].ok), (2, 1))
        self.assertIn("expected 'no stop within 0.5 s'", mismatches["timing text"][0])

    def test_a_shot_whose_verdict_differs_or_still_pending_isnt_timed(self):
        reference = self.reference({t: (200.0 if t < 150 else 10.0) for t in range(0, 300)})
        rows = self.burst_rows(160, "moving", 3) + self.burst_rows(140, "moving", -1)
        tallies, _ = self.run_timing(reference, rows, [140, 160])
        self.assertEqual(tallies["shot timing"].total, 0)
        self.assertEqual(tallies["timing text"].total, 1)  # the pending one has no text yet

    def glide(self, frames, speeds):
        reference = self.reference(speeds)
        tallies = {name: compare_reference.Tally() for name in compare_reference.CHECKS}
        mismatches = defaultdict(list)
        compare_reference.compare_glide(frames, {int(f["demo_tick"]) for f in frames}, reference, 0, self.LIMITS,
                                        tallies, mismatches)
        return tallies["glide"], mismatches["glide"]

    def frame(self, tick, fraction, previous, speed, drawn=None, word=None):
        drawn = previous + (speed - previous) * fraction if drawn is None else drawn
        word = word or ("accurate" if drawn <= 73.1 * compare_reference.THRESHOLD_SLACK else "moving")
        return {"demo_tick": str(tick), "paused": "0", "steamid": STEAMID, "tick_fraction": str(fraction),
                "previous_speed": str(previous), "speed": str(speed), "drawn_speed": f"{drawn:.3f}",
                "shows_threshold": "1", "live_state": word}

    def test_a_glide_between_the_two_ticks_passes(self):
        frames = [self.frame(101, f, 60.0, 90.0) for f in (0.0, 0.3, 0.6, 1.0)]
        tally, problems = self.glide(frames, {100: 60.0, 101: 90.0})
        self.assertEqual((tally.total, tally.ok), (4, 4), problems)

    def test_a_glide_outside_the_ticks_or_backwards_fails(self):
        frames = [self.frame(101, 0.5, 60.0, 90.0, drawn=120.0), self.frame(101, 0.2, 60.0, 90.0),
                  self.frame(101, 0.9, 60.0, 90.0, word="accurate")]
        tally, problems = self.glide(frames, {100: 60.0, 101: 90.0})
        self.assertEqual((tally.total, tally.ok), (3, 0), problems)
        self.assertIn("outside the reference", problems[0])
        self.assertIn("went back", problems[1])
        self.assertIn("word accurate", problems[2])


if __name__ == "__main__":
    unittest.main()
