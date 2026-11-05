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
    if 1160 <= tick < 1180:  # crouch-walking: read a hair over the threshold, borderline
        return THRESHOLD + 0.02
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
    return compare_reference.speed_accuracy(speed_at(tick), THRESHOLD)


def is_above(speed):
    return speed > (THRESHOLD + compare_reference.THRESHOLD_SLACK)


# Shots where the verdict doesn't change within a tick, so the verdict check counts them; some in the jump.
SHOT_TICKS = [t for t in range(1010, 1390, 5) if len({verdict_at(t + d) for d in (-1, 0, 1)}) == 1]


def write_shots(path, ticks=SHOT_TICKS):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        w = csv.writer(handle)
        w.writerow(["tick", "steamid", "source", "weapon"])
        for tick in ticks:
            w.writerow([tick, STEAMID, "game_event", "weapon_ak47"])
            w.writerow([tick, STEAMID, "last_shot_time", "AK-47"])


# Hits: the velocity modifier drops to 0.3 on these server ticks and recovers 0.00625 a tick (hud_hits.h).
HIT_TICKS = [1050, 1250]


def modifier_at(tick):
    since = [tick - t for t in HIT_TICKS if t <= tick]
    if not since:
        return 1.0
    return min(1.0, 0.3 + 0.00625 * min(since))


def write_reference(path, first=900, last=1500, with_modifier=False):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        w = csv.writer(handle)
        w.writerow(REFERENCE_HEADER + (["velocity_modifier"] if with_modifier else []))
        for tick in range(first, last):
            w.writerow([tick, tick + 30, STEAMID, "p", 2, 1, 0, 0, 0, speed_at(tick), 0, 0, f"{speed_at(tick):.3f}", 1,
                        weapon_at(tick), "CAK47", 0, 0, 0, buttons_at(tick), 0, 0, 0, int(airborne_at(tick))]
                       + ([f"{modifier_at(tick):.6f}"] if with_modifier else []))


def write_hurts(path, ticks):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        w = csv.writer(handle)
        w.writerow(["tick", "steamid", "attacker", "weapon", "health_damage", "armor_damage", "health", "hitgroup"])
        for tick in ticks:
            w.writerow([tick, STEAMID, "76561198000000002", "ak47", 27, 4, 73, 2])


def write_limits(path, speeds=None):
    """Measured max speeds as measure_weapon_speeds.py writes them. By default both test weapons run at 215 u/s, so
    the threshold is THRESHOLD for both."""
    speeds = speeds if speeds is not None else {"7": 215.0, "9": 215.0}
    weapons = [{"weapon_def": int(d), "weapon_mode": "0", "scoped": False, "max_speed": v} for d, v in speeds.items()]
    Path(path).write_text(json.dumps({"weapons": weapons}), encoding="utf-8")


def write_game(path, offset=-2, key_lead=0, speed_error=None, spike_tick=None, weapon_error_tick=None,
               shot_ticks=SHOT_TICKS, verdict_errors=(), ground_error_ticks=(), threshold=THRESHOLD, hit_ticks=None):
    """Game rows for demo ticks 1000..1399: server tick = demo tick + offset; keys key_lead ticks ahead of it.
    hit_ticks: the server ticks the HUD marks a hit on (an is_hit column); None: a log from before the column."""
    with open(path, "w", newline="", encoding="utf-8") as handle:
        w = csv.writer(handle)
        w.writerow(GAME_HEADER + (["is_hit"] if hit_ticks is not None else []))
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
                        int(is_above(speed)), buttons_at(server_tick + key_lead), 1, int(on_ground), shots, verdict]
                       + ([int(server_tick in hit_ticks)] if hit_ticks is not None else []))


def run(reference, game, shots=None, limits=None, hurts=None):
    output = io.StringIO()
    arguments = [str(reference), str(game)] + (["--shots", str(shots)] if shots else [])
    arguments += ["--hurts", str(hurts)] if hurts else []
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

    def drift(self, with_keys):
        """A log as at 4x: some rows' demo tick runs 1 or 2 ticks off the state they show, their keys_tick doesn't
        (keys_tick = server tick + 5000)."""
        write_game(self.game, offset=-2)
        rows = list(csv.reader(open(self.game, newline="", encoding="utf-8")))
        header = rows[0] + ["keys_tick", "shot_ticks"]
        shots_column = header.index("shots")
        out = []
        for i, row in enumerate(rows[1:]):
            demo_tick = int(row[0])
            shift = (0, 0, 1, 2, -1)[i % 5]
            row[0] = str(demo_tick + shift)
            # A shot is logged on the frame's demo tick minus its ticks before the tick shown: the shift carries over.
            shot_ticks = " ".join(f"{demo_tick + shift}:x" for _ in range(int(row[shots_column])))
            out.append(row + [str(demo_tick - 2 + 5000) if with_keys else "", shot_ticks])
        out.sort(key=lambda r: int(r[0]))
        with open(self.game, "w", newline="", encoding="utf-8") as handle:
            csv.writer(handle).writerows([header] + out)
        write_shots(self.folder / "shots.csv")
        return run(self.reference, self.game, self.folder / "shots.csv")

    def strict(self, output, name):
        line = next(line for line in output.splitlines() if line.strip().startswith(name))
        return float(line.split("same tick only")[1].split("%")[0])

    def test_fast_playback_rows_line_up_by_the_tick_they_show(self):
        code, output = self.drift(with_keys=True)
        for name in ("speed", "button W", "shots found", "shots real"):
            self.assertEqual(self.check(output, name), "PASS", f"{name}\n{output}")
            self.assertEqual(self.strict(output, name), 100.0, f"{name}\n{output}")
        self.assertIn("shown tick", output)
        # By the demo tick alone (a log without keys_tick), the same rows miss their tick.
        code, output = self.drift(with_keys=False)
        self.assertLess(self.strict(output, "speed"), 90.0, output)
        self.assertLess(self.strict(output, "shots found"), 90.0, output)

    def test_a_spike_fails(self):
        write_game(self.game, offset=-2, spike_tick=1200)
        code, output = run(self.reference, self.game)
        self.assertEqual(code, 1)
        self.assertEqual(self.check(output, "spikes"), "FAIL", output)

    def test_a_speed_over_400_that_the_reference_has_is_no_spike(self):
        # Landing from a fall: 410 u/s on both sides (MM_1, 4 Nov 2026).
        write_game(self.game, offset=-2, spike_tick=1200)
        with open(self.reference, newline="", encoding="utf-8") as handle:
            rows = list(csv.reader(handle))
        speed_column = REFERENCE_HEADER.index("speed")
        for row in rows[1:]:
            if row[0] == "1198":
                row[speed_column] = "450.000"
        with open(self.reference, "w", newline="", encoding="utf-8") as handle:
            csv.writer(handle).writerows(rows)
        code, output = run(self.reference, self.game)
        self.assertEqual(self.check(output, "spikes"), "PASS", output)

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

    def test_a_jump_two_ticks_early_is_a_ground_mismatch(self):
        # TrueView put jumps and landings 2 ticks early (finding 21): the ticks next to them count too.
        write_game(self.game, offset=-2, ground_error_ticks=(1198, 1199, 1208, 1209))
        code, output = run(self.reference, self.game)
        self.assertIn("ground mismatches", output)
        write_game(self.game, offset=-2, ground_error_ticks=(1199,))
        code, output = run(self.reference, self.game)
        self.assertNotIn("ground mismatches", output)

    def test_a_wrong_hud_limit_fails_the_limit_check(self):
        write_game(self.game, offset=-2, threshold=THRESHOLD + 1)
        code, output = run(self.reference, self.game)
        self.assertEqual(code, 1)
        self.assertEqual(self.check(output, "limit"), "FAIL", output)
        self.assertIn("HUD 74.10, reference 73.10", output)

    def test_the_reference_is_judged_with_its_own_limit_not_the_huds(self):
        # The HUD's table says 215 u/s, the demos 200: the HUD's limit (73.1) is too high by 5.1 u/s. Judged with the
        # HUD's own limit, as before G1, the crouch-walk at 73.12 u/s and the shots would all pass.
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



class HitTest(unittest.TestCase):
    """The hits real, hits found and hit cause checks (hud_hits.h) on a log and reference with two hits."""

    def setUp(self):
        self.folder = Path(tempfile.mkdtemp())
        self.reference = self.folder / "ref.csv"
        self.game = self.folder / "game.csv"
        self.hurts = self.folder / "hurts.csv"
        write_reference(self.reference, with_modifier=True)
        write_limits(self.folder / "limits.json")
        write_hurts(self.hurts, [t - 2 for t in HIT_TICKS])

    def check(self, output, name):
        line = next(line for line in output.splitlines() if line.strip().startswith(name))
        return line.split()[len(name.split())]

    def test_hits_on_the_drops_with_their_damage_pass(self):
        write_game(self.game, hit_ticks=HIT_TICKS)
        code, output = run(self.reference, self.game, hurts=self.hurts)
        self.assertEqual(code, 0, output)
        for name in ("hits real", "hits found", "hit cause"):
            self.assertEqual(self.check(output, name), "PASS", f"{name}\n{output}")
        self.assertIn("hits found    PASS    100.00% of      2", output)

    def test_a_missed_hit_or_one_without_a_drop_fails(self):
        write_game(self.game, hit_ticks=[1050])
        code, output = run(self.reference, self.game, hurts=self.hurts)
        self.assertEqual(code, 1)
        self.assertEqual(self.check(output, "hits found"), "FAIL", output)
        self.assertIn("server tick 1250: the reference's modifier drops", output)

        write_game(self.game, hit_ticks=HIT_TICKS + [1100])
        code, output = run(self.reference, self.game, hurts=self.hurts)
        self.assertEqual(self.check(output, "hits real"), "FAIL", output)
        self.assertEqual(self.check(output, "hits found"), "PASS", output)

    def test_a_hit_a_tick_off_passes_but_isnt_strict(self):
        write_game(self.game, hit_ticks=[t + 1 for t in HIT_TICKS])
        code, output = run(self.reference, self.game, hurts=self.hurts)
        self.assertEqual(self.check(output, "hits real"), "PASS", output)
        self.assertIn("(same tick only   0.00%)", next(line for line in output.splitlines() if "hits real" in line))

    def test_a_hit_without_damage_before_it_fails_the_cause(self):
        write_hurts(self.hurts, [1050 - 2])
        write_game(self.game, hit_ticks=HIT_TICKS)
        code, output = run(self.reference, self.game, hurts=self.hurts)
        self.assertEqual(self.check(output, "hit cause"), "FAIL", output)
        self.assertEqual(self.check(output, "hits real"), "PASS", output)

    def test_logs_and_references_from_before_hits_have_no_data(self):
        write_game(self.game)
        code, output = run(self.reference, self.game, hurts=self.hurts)
        self.assertEqual(code, 0, output)
        self.assertEqual(self.check(output, "hits found"), "no", output)


class TimingAndGlideTest(unittest.TestCase):
    """The shot timing, timing text, panel text and glide checks, on hand-made rows."""

    LIMITS = {("7", "0", False): 73.1}

    def reference(self, speeds, steamid=STEAMID, airborne=(), modifiers=None):
        from types import SimpleNamespace
        modifiers = modifiers or {}
        rows = {(steamid, t): SimpleNamespace(alive=True, speed=v, weapon_def="7", weapon_mode="0", scoped=False,
                                              airborne=t in airborne, buttons=0, modifier=modifiers.get(t, 1.0),
                                              ducking=False)
                for t, v in speeds.items()}
        return compare_reference.Reference(rows)

    def burst_rows(self, burst_tick, verdict, ticks, text=None, by_hit=None):
        text = compare_reference.timing_text(verdict, ticks, tagged=bool(by_hit)) if text is None else text
        row = {"steamid": STEAMID, "burst_tick": str(burst_tick), "burst_verdict": verdict,
               "timing_ticks": str(ticks), "timing_text": text, "paused": "0", "skipping": "0", "settled": True}
        if by_hit is not None:
            row["burst_by_hit"] = "1" if by_hit else "0"
        return [row]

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
        self.assertEqual(text("borderline", -3), "")
        # A stop that was a hit's (test_hits.cpp).
        self.assertEqual(text("accurate", 14, tagged=True), "tagged 219 ms before")
        self.assertEqual(text("accurate", 0, tagged=True), "tagged just before")
        self.assertEqual(text("accurate", 96, tagged=True), "tagged 1.5 s before")

    def test_a_stop_is_the_hits_exactly_when_the_reference_stretch_starts_on_a_drop(self):
        # Running until 150, where a hit cuts the speed to 60 (under 73.1): the stretch from 150 is the hit's.
        speeds = {t: (200.0 if t < 150 else 60.0) for t in range(0, 300)}
        modifiers = {t: (1.0 if t < 150 else 0.3 + 0.00625 * (t - 150)) for t in range(0, 300)}
        reference = self.reference(speeds, modifiers=modifiers)
        tallies, _ = self.run_timing(reference, self.burst_rows(164, "accurate", 14, by_hit=True), [164])
        self.assertEqual((tallies["hit stop"].total, tallies["hit stop"].ok), (1, 1))
        self.assertEqual(tallies["timing text"].ok, 1)
        tallies, mismatches = self.run_timing(reference, self.burst_rows(164, "accurate", 14, by_hit=False), [164])
        self.assertEqual((tallies["hit stop"].total, tallies["hit stop"].ok), (1, 0))
        self.assertIn("starts on a hit", mismatches["hit stop"][0])
        # The text must say "tagged" when the log says the stop was a hit's.
        tallies, _ = self.run_timing(reference, self.burst_rows(164, "accurate", 14, text="stopped 219 ms before",
                                                                by_hit=True), [164])
        self.assertEqual(tallies["timing text"].ok, 0)
        # No hit: the player's own stop, and "tagged" would be wrong.
        reference = self.reference(speeds)
        tallies, _ = self.run_timing(reference, self.burst_rows(164, "accurate", 14, by_hit=True), [164])
        self.assertEqual((tallies["hit stop"].total, tallies["hit stop"].ok), (1, 0))

    def test_the_panel_text_port_matches_the_huds(self):
        # The cases of test_panel_model.cpp's "Distance to the limit agrees with the word".
        text = compare_reference.expected_panel_text
        self.assertEqual(text(True, True, 10.0, 76.5), ("accurate", "67 under limit"))
        self.assertEqual(text(True, True, 75.4, 76.5), ("accurate", "2 under limit"))
        self.assertEqual(text(True, True, 76.44, 76.5), ("accurate", "1 under limit"))
        self.assertEqual(text(True, True, 73.0, 73.1), ("accurate", "just under limit"))
        # Within the slack of the threshold either way: borderline (finding 33).
        self.assertEqual(text(True, True, 76.46, 76.5), ("borderline", "may be inaccurate"))
        self.assertEqual(text(True, True, 76.5, 76.5), ("borderline", "may be inaccurate"))
        self.assertEqual(text(True, True, 76.54, 76.5), ("borderline", "may be inaccurate"))
        self.assertEqual(text(True, True, 76.6, 76.5), ("moving", "just over limit"))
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
        word = word or compare_reference.speed_accuracy(drawn, 73.1)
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

    def test_crouch_walking_at_the_threshold_must_read_borderline(self):
        # Finding 33: at the threshold the HUD can't tell, so "accurate" or "moving" there is wrong.
        speeds = {100: 73.1, 101: 73.1}
        tally, problems = self.glide([self.frame(101, 1.0, 73.1, 73.1)], speeds)
        self.assertEqual((tally.total, tally.ok), (1, 1), problems)
        for word in ("accurate", "moving"):
            tally, problems = self.glide([self.frame(101, 1.0, 73.1, 73.1, word=word)], speeds)
            self.assertEqual((tally.total, tally.ok), (1, 0), problems)
            self.assertIn(f"word {word}", problems[0])


class TallyAndRoundTest(unittest.TestCase):
    """G5, G12 and G13 on hand-made rows: unknown ground, filled keys, rounds, the tally and the first-shot count."""

    LIMITS = {("7", "0", False): 73.1}

    def reference(self, speeds, airborne=(), buttons=None, steamid=STEAMID, freezetime=(), ducking=(), weapon="7"):
        from types import SimpleNamespace
        return compare_reference.Reference({
            (steamid, t): SimpleNamespace(alive=True, speed=v, weapon_def=weapon, weapon_mode="0", scoped=False,
                                          airborne=t in airborne, buttons=(buttons or {}).get(t, 0),
                                          freezetime=t in freezetime, ducking=t in ducking)
            for t, v in speeds.items()})

    def tallies(self):
        return {name: compare_reference.Tally() for name in compare_reference.CHECKS}, defaultdict(list)

    def rows(self, ticks, rounds=None, counts=None, steamid=STEAMID):
        rows = []
        for t in ticks:
            r = {"tick": t, "shown": t, "steamid": steamid, "paused": "0", "skipping": "0", "alive": "1",
                 "shows_threshold": "1", "round": str((rounds or {}).get(t, 5))}
            ra, rt, da, dt, partial = (counts or (lambda t: (0, 0, 0, 0, 1)))(t)
            r.update(round_accurate=str(ra), round_total=str(rt), demo_accurate=str(da), demo_total=str(dt),
                     partial_round=str(partial))
            rows.append(r)
        return rows

    def test_an_unknown_ground_state_reads_unknown(self):
        self.assertIsNone(compare_reference.ground_state("-1"))
        self.assertFalse(compare_reference.ground_state("0"))
        self.assertEqual(compare_reference.expected_panel_text(True, None, 10.0, 73.1),
                         ("unknown", "ground state unknown"))
        self.assertEqual(compare_reference.expected_panel_text(False, None, 10.0, 73.1),
                         ("no_limit", "no accuracy limit"))
        self.assertEqual(compare_reference.timing_text("unknown", compare_reference.TIMING_UNKNOWN), "")

    def test_watched_stretches_follow_the_tallys_rule(self):
        rows = [{"tick": t, "skipping": "0"} for t in [10, 11, 40, 80, 81]]
        rows += [{"tick": 90, "skipping": "1"}, {"tick": 95, "skipping": "0"}]
        stretches = compare_reference.watched_stretches(rows)
        self.assertEqual(stretches, [(10, 40), (80, 81), (95, 95)])
        self.assertTrue(compare_reference.is_watched(stretches, 12, 40))
        self.assertFalse(compare_reference.is_watched(stretches, 12, 80))

    def test_filled_keys_are_checked_at_the_keys_offset(self):
        reference = self.reference({t: 0.0 for t in range(95, 106)}, buttons={100: W, 101: W, 99: W})
        tallies, mismatches = self.tallies()
        undrawn = [{"tick": 99, "steamid": STEAMID, "buttons_valid": "1", "buttons": str(W)},
                   {"tick": 103, "steamid": STEAMID, "buttons_valid": "1", "buttons": str(D)},
                   {"tick": 104, "steamid": STEAMID, "buttons_valid": "0", "buttons": "0"}]
        missing = compare_reference.compare_undrawn(undrawn, reference, 1, tallies, mismatches)
        self.assertEqual(missing, 1)
        self.assertEqual((tallies["filled keys"].total, tallies["filled keys"].ok), (2, 1))

    def test_round_changes_must_meet_reference_round_starts(self):
        rows = self.rows(range(100, 300, 2), rounds={t: 5 if t < 150 else 6 for t in range(100, 300, 2)})
        tallies, mismatches = self.tallies()
        compare_reference.compare_rounds(rows, [149, 260], 0, tallies, mismatches)
        # 149: the HUD changed between 148 and 150; 260: watched, but no change.
        self.assertEqual((tallies["round"].total, tallies["round"].ok), (3, 2), mismatches["round"])

    def test_the_tally_keeps_one_reading_per_shot(self):
        shot_rows = [
            {"tick": 100, "steamid": "1", "record": "added", "source": "background"},
            {"tick": 101, "steamid": "1", "record": "replaced", "source": "watched"},
            {"tick": 101, "steamid": "1", "record": "duplicate", "source": "watched"},
            {"tick": 200, "steamid": "1", "record": "added", "source": "background"},
        ]
        kept = compare_reference.tally_records(shot_rows)
        self.assertEqual([(r["tick"], r["source"]) for r in kept["1"]], [(101, "watched"), (200, "background")])

    def test_tally_shots_against_every_players_reference_shots(self):
        speeds = {t: (10.0 if t < 150 else 200.0) for t in range(90, 260)}
        reference = self.reference(speeds)
        shot_rows = [
            {"tick": 100, "steamid": STEAMID, "record": "added", "source": "background", "shots": "1",
             "speed": "10.000", "verdict": "accurate"},
            {"tick": 200, "steamid": STEAMID, "record": "added", "source": "background", "shots": "1",
             "speed": "150.000", "verdict": "accurate"},
            {"tick": 230, "steamid": STEAMID, "record": "added", "source": "background", "shots": "1",
             "speed": "", "verdict": "unknown"},
        ]
        tallies, mismatches = self.tallies()
        unmeasured = {"shots": 0}
        compare_reference.compare_tally_shots(shot_rows, [(90, 259)], reference, {STEAMID: [100, 201, 230, 240]}, 0,
                                              self.LIMITS, tallies, mismatches, unmeasured)
        self.assertEqual((tallies["tally found"].total, tallies["tally found"].ok), (4, 3))
        self.assertEqual((tallies["tally real"].total, tallies["tally real"].ok), (3, 3))
        # 200: accurate at 200 u/s is wrong, and so is the speed.
        self.assertEqual((tallies["tally verdict"].total, tallies["tally verdict"].ok), (2, 1))
        self.assertEqual((tallies["tally speed"].total, tallies["tally speed"].ok), (2, 1))
        self.assertEqual(unmeasured["tally unknown"], 1)

    def test_the_tallys_offset_comes_from_its_own_shots(self):
        # The tally keeps the demo's tick counter: its shots sit at server tick - 1 although the speed's offset is -2.
        expected = {STEAMID: list(range(100, 1600, 37)), "2": list(range(130, 1600, 41))}
        shot_rows = [{"tick": t + 1, "steamid": s, "record": "added"} for s, ticks in expected.items() for t in ticks]
        self.assertEqual(compare_reference.find_demo_offset(shot_rows, expected, -2), -1)
        # Too few to tell: the speed's.
        self.assertEqual(compare_reference.find_demo_offset(shot_rows[:5], expected, -2), -2)

    def test_the_first_shot_count_follows_the_reference(self):
        # Round 5 from 0, round 6 from 1000; watched from 900 on. Bursts: 950 (accurate, round 5), 1100 (moving),
        # 1105 (same burst), 1200 (accurate).
        speeds = {t: 200.0 if 1090 <= t <= 1110 else 10.0 for t in range(800, 1400)}
        reference = self.reference(speeds)
        shots = {STEAMID: [950, 1100, 1105, 1200]}

        def counts(t):
            in_round = [(950, True)] if t < 1000 else [(1100, False), (1200, True)]
            round_bursts = [b for b in in_round if b[0] <= t]
            demo = [b for b in [(950, True), (1100, False), (1200, True)] if b[0] <= t]
            return (sum(a for _, a in round_bursts), len(round_bursts), sum(a for _, a in demo), len(demo),
                    0 if t >= 1000 else 1)

        rounds = {t: 5 if t < 1000 else 6 for t in range(900, 1300)}
        rows = self.rows(range(900, 1300), rounds=rounds, counts=counts)
        tallies, mismatches = self.tallies()
        compare_reference.compare_first_shots(rows, reference, shots, [0, 1000], 0, self.LIMITS, tallies, mismatches)
        self.assertGreater(tallies["first shots"].total, 350)
        self.assertEqual(tallies["first shots"].ok, tallies["first shots"].total, mismatches["first shots"])

        # A count one off is caught.
        def wrong(t):
            c = counts(t)
            return c[0], c[1] + 1, c[2], c[3], c[4]

        rows = self.rows(range(900, 1300), rounds=rounds, counts=wrong)
        tallies, mismatches = self.tallies()
        compare_reference.compare_first_shots(rows, reference, shots, [0, 1000], 0, self.LIMITS, tallies, mismatches)
        self.assertLess(tallies["first shots"].ok, tallies["first shots"].total)

    def test_bursts_go_by_the_guns_recovery(self):
        # AK-47 taps 20 ticks apart: one burst standing (it needs 24), two crouched (20). Watched from 900 on.
        reference = self.reference({t: 10.0 for t in range(800, 1400)})
        stretches = [(900, 1400)]
        taps = [1000, 1020, 1100]
        bursts = compare_reference.expected_bursts(reference, STEAMID, taps, [0], stretches, 0, self.LIMITS)
        self.assertEqual([b[0] for b in bursts], [1000, 1100])
        crouched = self.reference({t: 10.0 for t in range(800, 1400)}, ducking=range(800, 1400))
        bursts = compare_reference.expected_bursts(crouched, STEAMID, taps, [0], stretches, 0, self.LIMITS)
        self.assertEqual([b[0] for b in bursts], [1000, 1020, 1100])
        # A tick from recovering either way: a tap 24 after, or 23, may be the HUD's next burst or not.
        bursts = compare_reference.expected_bursts(reference, STEAMID, [1000, 1024], [0], stretches, 0, self.LIMITS)
        self.assertEqual([(b[0], b[3]) for b in bursts], [(1000, {True}), (1024, {True, False})])
        bursts = compare_reference.expected_bursts(reference, STEAMID, [1000, 1023], [0], stretches, 0, self.LIMITS)
        self.assertEqual([(b[0], b[3]) for b in bursts], [(1000, {True}), (1023, {True, False})])
        bursts = compare_reference.expected_bursts(reference, STEAMID, [1000, 1022], [0], stretches, 0, self.LIMITS)
        self.assertEqual([b[0] for b in bursts], [1000])
        # Counted once the gun's whole window (33 ticks for the AK-47) before it was watched.
        bursts = compare_reference.expected_bursts(reference, STEAMID, [920, 1000], [0], stretches, 0, self.LIMITS)
        self.assertEqual([(b[0], b[3]) for b in bursts], [(920, {False}), (1000, {True})])

    def test_the_recovery_clock_matches_the_huds(self):
        # The ticks of tests/test_recovery.cpp.
        weapons = compare_reference.load_weapon_recovery()
        ak, deagle = weapons[7], weapons[1]
        standing, crouched = (lambda t: False), (lambda t: True)

        def starts(ticks, crouched_at=standing, guns=None):
            clock = compare_reference.RecoveryClock()
            return [clock.shot(t, (guns or [ak] * len(ticks))[i], 0, crouched_at) for i, t in enumerate(ticks)]

        self.assertEqual(starts([100, 123, 147]), ["unknown", "continues", "starts"])
        self.assertEqual(starts([10, 29, 49], crouched), ["unknown", "continues", "starts"])
        self.assertEqual(starts([10, 61, 113], guns=[deagle] * 3), ["unknown", "continues", "starts"])
        spray = [300, 306, 313, 319, 326, 332, 338, 345, 351, 358]
        self.assertEqual(starts(spray + [387])[-1], "continues")
        self.assertEqual(starts(spray + [388])[-1], "starts")
        self.assertEqual(starts([100, 105], guns=[ak, deagle])[-1], "starts")
        self.assertEqual(starts([10, 26, 43], guns=[None] * 3), ["unknown", "continues", "starts"])
        self.assertEqual(compare_reference.recovery_window_ticks(ak), 33)
        self.assertEqual(compare_reference.recovery_window_ticks(deagle), 52)

    def test_the_first_shot_count_is_read_at_the_tick_shown(self):
        # A burst at 1100; at 4x a stall leaves the state on screen 5 ticks behind the demo's counter, from 1101 to
        # 1104: those frames show the state before the burst, so 0 bursts there is right (Nuke, 4 Nov 2026).
        reference = self.reference({t: 10.0 for t in range(800, 1400)})
        shots = {STEAMID: [1100]}
        stall = range(1101, 1105)
        rows = self.rows(range(900, 1300), rounds={t: 5 for t in range(900, 1300)},
                         counts=lambda t: (1, 1, 1, 1, 1) if t >= 1100 and t not in stall else (0, 0, 0, 0, 1))
        for r in rows:
            if r["tick"] in stall:
                r["shown"] = r["tick"] - 5
        tallies, mismatches = self.tallies()
        compare_reference.compare_first_shots(rows, reference, shots, [0], 0, self.LIMITS, tallies, mismatches)
        self.assertEqual(tallies["first shots"].ok, tallies["first shots"].total, mismatches["first shots"])
        # By the demo tick, those frames would read a burst short.
        for r in rows:
            r["shown"] = r["tick"]
        tallies, mismatches = self.tallies()
        compare_reference.compare_first_shots(rows, reference, shots, [0], 0, self.LIMITS, tallies, mismatches)
        self.assertLess(tallies["first shots"].ok, tallies["first shots"].total)

    def test_a_round_watched_from_its_freeze_time_is_complete(self):
        # Round 6 starts at 1000, freeze time to 1100; the log starts at 1020 (a seek to the round start).
        reference = self.reference({t: 10.0 for t in range(990, 1300)}, freezetime=range(1000, 1100))
        rows = self.rows(range(1020, 1300), rounds={t: 6 for t in range(1020, 1300)},
                         counts=lambda t: (0, 0, 0, 0, 0))
        tallies, mismatches = self.tallies()
        compare_reference.compare_first_shots(rows, reference, {}, [0, 1000], 0, self.LIMITS, tallies, mismatches)
        self.assertEqual(tallies["first shots"].ok, tallies["first shots"].total, mismatches["first shots"])
        # Joined after the freeze time: the HUD must say partial.
        rows = self.rows(range(1150, 1300), rounds={t: 6 for t in range(1150, 1300)},
                         counts=lambda t: (0, 0, 0, 0, 0))
        tallies, mismatches = self.tallies()
        compare_reference.compare_first_shots(rows, reference, {}, [0, 1000], 0, self.LIMITS, tallies, mismatches)
        self.assertEqual(tallies["first shots"].ok, 0)


if __name__ == "__main__":
    unittest.main()
