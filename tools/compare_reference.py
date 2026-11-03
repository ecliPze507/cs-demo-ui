#!/usr/bin/env python3
"""Checks the HUD's in-game log against the offline reference parser (M4 in the Implementation scope).

  out\\reference\\reference.exe -demo match.dem -out match.reference.csv -shots match.shots.csv
  python -I tools/compare_reference.py match.reference.csv run1.csv [run2.csv ...] [--shots match.shots.csv]
                                       [--json summary.json]

The in-game files are hud-ticks.csv logs (HUD_CSV=1, tools/testbench.ps1 -Csv): one row per demo tick the game showed,
for the player the camera follows. Each row is joined with the reference row of the same player at the same server
tick and checked against the pass criteria:

  speed      within 1 u/s or 1% (networked) / 3% (position deltas) on >= 99% of eligible ticks
  limit      the HUD's accuracy threshold is 0.34 of the weapon's measured max speed (within 0.01 u/s) on 100%
  threshold  above/below the weapon's accuracy threshold agrees on >= 99.5%, ignoring 1 tick either side of a crossing
  weapon     100% match, ignoring 2 ticks either side of a switch
  buttons    >= 99% per bit for W/A/S/D, crouch, walk and jump where the HUD has input data; fire >= 95%
  key timing the keys the HUD shows belong to the same tick as the speed it shows, within 1 tick
  spikes     no tick above 400 u/s
  ground     on the ground or not agrees on >= 99.5%, ignoring 1 tick either side of a jump or landing
  shots found    >= 99% of the reference's gun shots have a HUD shot within 2 ticks (one to one)
  shots real     >= 99% of the HUD's shots have a reference shot within 2 ticks
  shot verdict   accurate / moving / in air agrees on >= 99% of matched shots, ignoring shots 1 tick from a change
  shot timing    the shot row's ticks (how long the player had been accurate, or until they were) are within 1 tick
                 of the reference's, for >= 99% of bursts whose verdict agrees
  timing text    the shot row's text is what its ticks should read, on 100% of bursts
  panel text     the word and the line under it follow from the speed, limit and ground state shown, on 100% of ticks
  glide          in slow motion, every frame's speed lies between the reference's speeds of the tick before and the
                 tick shown, and the word agrees with it (hud-frames.csv, found next to each log as <log>.frames.csv)

The reference is judged with its own threshold: 0.34 of the max speed measured from demos for its weapon, mode and
scope state (validation/weapon_speeds.json, written by tools/measure_weapon_speeds.py), never the HUD's. Ticks with a
weapon that has no measured max speed are left out of the limit, threshold and verdict checks and counted on their own
line ("unmeasured"). 0.34 itself is still an assumption both share (docs/measurement-spec.md, G2).

The shots are checked only with --shots (tools/reference -shots) and on guns, where the HUD shows a threshold. The
reference's shots are the server's weapon_fire game events when the demo has them, else the weapon's
m_fLastShotTime changes; the HUD counts its magazine going down, so the two are independent.

Eligible ticks: not paused, not fast-forwarding, the player alive in both logs for 16 ticks, and 32 ticks clear of a
seek. The game's demo tick runs a fixed number of ticks ahead of the server tick (found per file, from ticks where the
player moves); on some frames the values it shows are one tick earlier or later than its tick counter says. Matches
within that one tick count, and the strict figure (same tick only) is reported beside it.

The keys are compared at their own offset, found the same way, so a timing shift between keys and speed shows up once,
as "key timing", instead of as wrong keys. The reference's keys are the user command the server executed on that tick
(GOTV demos carry each command in the tick it ran, see tools/reference).

A log with too little movement, or without key data, counts as "no data" for what it can't show. The last block adds
all files up; the exit code is 0 when that passes, 1 otherwise. Standard library only.
"""

import argparse
import bisect
import csv
import json
import math
import sys
from collections import defaultdict
from pathlib import Path

BUTTON_BITS = {
    "W": 1 << 3,
    "S": 1 << 4,
    "A": 1 << 9,
    "D": 1 << 10,
    "crouch": 1 << 2,
    "walk": 1 << 16,
    "jump": 1 << 1,
}
FIRE_BIT = 1 << 0
MOVEMENT_BITS = BUTTON_BITS["W"] | BUTTON_BITS["S"] | BUTTON_BITS["A"] | BUTTON_BITS["D"]

# Every check and its target share, in report order.
CHECKS = {
    "speed": 0.99,
    "limit": 1.0,
    "threshold": 0.995,
    "weapon": 1.0,
    **{f"button {name}": 0.99 for name in BUTTON_BITS},
    "button fire": 0.95,
    "ground": 0.995,
    "shots found": 0.99,
    "shots real": 0.99,
    "shot verdict": 0.99,
    "shot timing": 0.99,
    "timing text": 1.0,
    "panel text": 1.0,
    "glide": 1.0,
}
SPIKE_SPEED = 400.0
# Speeds up to this factor of the threshold count as at or below it, as in the HUD (kHudThresholdSlackFraction in
# hud_weapon.h): crouch-walking moves at exactly the threshold, and the networked speed rounds either side of it.
THRESHOLD_SLACK = 1 + 0.002 / 0.34
# Below this fraction of the max speed, movement adds no inaccuracy (kHudAccuracyThresholdFraction): CS:GO's value.
ACCURACY_FRACTION = 0.34
LIMIT_TOLERANCE = 0.01  # u/s between the HUD's threshold and the reference's
DEFAULT_LIMITS = Path(__file__).resolve().parent.parent / "validation" / "weapon_speeds.json"
SHOT_TOLERANCE = 2  # ticks between a HUD shot and the reference's
# Shot timing, as in hud_shots.h: a burst is shots up to BURST_GAP_TICKS apart; a moving shot waits LATE_STOP_TICKS for
# the player to become accurate.
BURST_GAP_TICKS = 16
LATE_STOP_TICKS = 32
TIMING_PENDING, KEPT_MOVING = -1, -2
TICK_INTERVAL = 1 / 64
MAX_ACCURATE_WALK = 4096  # ticks walked back to find when an accurate stretch began
MAX_ROW_GAP = 8  # ticks between two rows of the game log within one covered stretch (it logs frames, not ticks)

MAX_OFFSET = 80  # ticks searched either way for the demo tick -> server tick offset
MAX_KEY_SHIFT = 16  # ticks searched either way for the keys' offset, around the speed's
MIN_SAMPLE = 50  # rows needed to find an offset
JITTER = 1  # ticks a shown value may be off its tick counter
SETTLE_TICKS = 32  # after a seek
ALIVE_TICKS = 16  # alive for this long before a tick counts (spawn teleports)
SEEK_TICKS = 64  # a jump in the game log larger than this is a seek


class Reference:
    """The reference rows needed for some players and a tick range, keyed by (steamid, tick)."""

    def __init__(self, rows):
        self.rows = rows

    @classmethod
    def load(cls, path, wanted):
        """wanted: {steamid: (first tick, last tick)}, already widened by the caller."""
        rows = {}
        with open(path, newline="", encoding="utf-8") as handle:
            reader = csv.reader(handle)
            column = {name: i for i, name in enumerate(next(reader))}
            c_tick, c_steamid = column["tick"], column["steamid"]
            for f in reader:
                span = wanted.get(f[c_steamid])
                if span is None:
                    continue
                tick = int(f[c_tick])
                if span[0] <= tick <= span[1]:
                    rows[(f[c_steamid], tick)] = ReferenceRow(f, column)
        return cls(rows)

    def get(self, steamid, tick):
        return self.rows.get((steamid, tick))


class ReferenceRow:
    __slots__ = ("alive", "speed", "weapon_def", "weapon_mode", "buttons", "scoped", "airborne")

    def __init__(self, f, column):
        self.alive = f[column["alive"]] == "1"
        self.speed = float(f[column["speed"]])
        self.weapon_def = f[column["weapon_def"]]
        self.weapon_mode = f[column["weapon_mode"]]
        self.buttons = int(f[column["buttons"]])
        self.scoped = f[column["is_scoped"]] == "1"
        # None in references written before the column existed.
        self.airborne = f[column["airborne"]] == "1" if "airborne" in column else None


def load_limits(path):
    """{(weapon_def, weapon_mode, scoped): accuracy threshold} for the groups measure_weapon_speeds.py measured."""
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    return {
        (str(g["weapon_def"]), g["weapon_mode"], bool(g["scoped"])): ACCURACY_FRACTION * g["max_speed"]
        for g in data["weapons"] if g["max_speed"] is not None
    }


def reference_limit(ref, limits):
    """The reference's own accuracy threshold at one tick, None when its weapon's max speed wasn't measured."""
    return None if ref is None else limits.get((ref.weapon_def, ref.weapon_mode, ref.scoped))


def load_shots(path, wanted):
    """The reference's gun shots: ({steamid: [server tick, ...]}, source name), from tools/reference -shots.

    The server's weapon_fire game events when the demo has any, else the m_fLastShotTime changes.
    """
    by_source = defaultdict(lambda: defaultdict(list))
    with open(path, newline="", encoding="utf-8") as handle:
        for r in csv.DictReader(handle):
            span = wanted.get(r["steamid"])
            tick = int(r["tick"])
            if span is not None and span[0] <= tick <= span[1]:
                by_source[r["source"]][r["steamid"]].append(tick)
    source = "game_event" if by_source.get("game_event") else "last_shot_time"
    return {steamid: sorted(ticks) for steamid, ticks in by_source[source].items()}, source


class Tally:
    def __init__(self):
        self.total = 0
        self.ok = 0
        self.strict = 0

    def add(self, ok, strict):
        self.total += 1
        self.ok += ok
        self.strict += strict

    def merge(self, other):
        self.total += other.total
        self.ok += other.ok
        self.strict += other.strict

    def share(self):
        return self.ok / self.total if self.total else None

    def strict_share(self):
        return self.strict / self.total if self.total else None


def number(value):
    try:
        return float(value)
    except (TypeError, ValueError):
        return None


def load_game(path):
    with open(path, newline="", encoding="utf-8") as handle:
        rows = [r for r in csv.DictReader(handle) if None not in r.values() and None not in r]
    for r in rows:
        r["tick"] = int(r["demo_tick"])
    return rows


def load_frames(path):
    """hud-frames.csv: one row per frame in slow motion."""
    with open(path, newline="", encoding="utf-8") as handle:
        return [r for r in csv.DictReader(handle) if None not in r.values() and None not in r]


def mark_settled(rows):
    """Marks rows within SETTLE_TICKS of a seek (the log jumping back, or ahead by more than SEEK_TICKS)."""
    last_seek = None
    previous = None
    for r in rows:
        tick = r["tick"]
        if previous is None or tick < previous or tick - previous > SEEK_TICKS or r["skipping"] == "1":
            last_seek = tick
        previous = tick
        r["settled"] = last_seek is None or tick - last_seek > SETTLE_TICKS


def speed_tolerance(reference_speed, source):
    share = 0.03 if source == "delta" else 0.01
    return max(1.0, share * reference_speed)


def speed_matches(game_speed, source, reference_rows):
    return any(
        ref is not None and abs(game_speed - ref.speed) <= speed_tolerance(ref.speed, source) for ref in reference_rows
    )


def find_offset(rows, reference):
    """The offset (server tick = demo tick + offset) that matches the most networked speeds exactly.

    Only rows where the player moves count: a player standing still (a paused match, freeze time) matches every
    offset. None when the log has too little movement to tell.
    """
    sample = [
        r for r in rows
        if r["speed_source"] == "networked" and r["paused"] == "0" and r["skipping"] == "0" and float(r["speed"]) > 1
    ]
    if len(sample) < MIN_SAMPLE:
        return None, 0.0
    sample = sample[:: max(1, len(sample) // 1500)]
    best = (None, 0)
    for offset in range(-MAX_OFFSET, MAX_OFFSET + 1):
        hits = 0
        for r in sample:
            ref = reference.get(r["steamid"], r["tick"] + offset)
            if ref is not None and speed_matches(float(r["speed"]), "networked", [ref]):
                hits += 1
        if hits > best[1]:
            best = (offset, hits)
    return best[0], best[1] / len(sample)


def find_key_offset(rows, reference, speed_offset):
    """The offset at which the movement keys (W/A/S/D) agree best, searched around the speed's.

    Only rows with input data and a movement key held count. None when there are too few.
    """
    sample = [
        r for r in rows
        if r["paused"] == "0" and r["skipping"] == "0" and r["settled"] and r.get("buttons_valid", "1") == "1"
        and int(r["buttons"]) & MOVEMENT_BITS
    ]
    if len(sample) < MIN_SAMPLE:
        return None
    sample = sample[:: max(1, len(sample) // 3000)]
    best = (None, None)
    for offset in range(speed_offset - MAX_KEY_SHIFT, speed_offset + MAX_KEY_SHIFT + 1):
        differing = 0  # movement bits that differ: fewer is better
        for r in sample:
            ref = reference.get(r["steamid"], r["tick"] + offset)
            if ref is not None:
                differing += bin((int(r["buttons"]) ^ ref.buttons) & MOVEMENT_BITS).count("1")
        if best[1] is None or differing < best[1]:
            best = (offset, differing)
    return best[0]


def window(reference, steamid, tick, radius):
    return [reference.get(steamid, tick + d) for d in range(-radius, radius + 1)]


def reference_verdict(ref, threshold):
    """The shot verdict the reference gives at one tick, as the HUD names it (hud_shots.cpp)."""
    if ref.airborne:
        return "in_air"
    return "accurate" if ref.speed <= threshold * THRESHOLD_SLACK else "moving"


def is_reference_accurate(ref, limits):
    """On the ground at or below its own limit; None when that can't be told (no row, or no measured limit)."""
    if ref is None or ref.airborne is None:
        return None
    limit = reference_limit(ref, limits)
    if limit is None:
        return None
    return not ref.airborne and ref.speed <= limit * THRESHOLD_SLACK


def reference_timing(reference, steamid, tick, verdict, limits):
    """The shot row's ticks for a burst whose first shot the reference has on this tick, worked out from the
    reference alone (hud_shots.cpp's rules): for an accurate shot, how long the player had been accurate; else ticks
    until accurate, or KEPT_MOVING. None when the reference can't tell."""
    if verdict == "accurate":
        t = tick
        while tick - t < MAX_ACCURATE_WALK:
            state = is_reference_accurate(reference.get(steamid, t - 1), limits)
            if state is None:
                return None
            if not state:
                return tick - t
            t -= 1
        return None
    for u in range(tick + 1, tick + LATE_STOP_TICKS + 1):
        state = is_reference_accurate(reference.get(steamid, u), limits)
        if state is None:
            return None
        if state:
            return u - tick
    return KEPT_MOVING


def timing_text(verdict, ticks, interval=TICK_INTERVAL):
    """What the shot row should say for its ticks: a port of HudFormatShotTiming (hud_shots.cpp)."""
    def milliseconds(t):
        return math.floor(t * interval * 1000 + 0.5)

    if verdict == "accurate":
        if ticks < 0:
            return ""
        if ticks == 0:
            return "stopped just before"
        if milliseconds(ticks) >= 1000:
            return f"stopped {ticks * interval:.1f} s before"
        return f"stopped {milliseconds(ticks)} ms before"
    if ticks == KEPT_MOVING:
        return "no stop within 0.5 s"
    return f"{milliseconds(ticks)} ms too early" if ticks > 0 else ""


def shown_units(value):
    """A speed or limit as the panel prints it (HudShownUnits)."""
    return math.floor(value + 0.5)


def near_rounding(value, logged_step=0.0005):
    """True when a value logged to 3 decimals is too close to x.5 to tell which way the HUD rounded it."""
    return abs((value + 0.5) - round(value + 0.5)) <= logged_step


def expected_panel_text(shows_threshold, on_ground, speed, threshold):
    """(word, line under it) for what the panel shows: ports of HudLiveStateFor and HudFormatLimitDistance. The line
    is the difference of the two numbers on screen."""
    if not shows_threshold:
        return "no_limit", "no accuracy limit"
    if not on_ground:
        return "in_air", "no accuracy in the air"
    if speed <= threshold * THRESHOLD_SLACK:
        under = shown_units(threshold) - shown_units(speed)
        return "accurate", f"{under} under limit" if under >= 1 else "at the limit"
    over = shown_units(speed) - shown_units(threshold)
    return "moving", f"{over} over limit" if over >= 1 else "just over limit"


def panel_text_matches(word, line, shows_threshold, on_ground, speed, threshold):
    """(ok, expected word, expected line). A speed logged right at a rounding boundary, or at the slack's edge,
    matches either way."""
    expected = expected_panel_text(shows_threshold, on_ground, speed, threshold)
    if (word, line) == expected:
        return True, *expected
    if near_rounding(speed) or abs(speed - threshold * THRESHOLD_SLACK) <= 0.0005:
        for nudge in (-0.001, 0.001):
            if (word, line) == expected_panel_text(shows_threshold, on_ground, speed + nudge, threshold):
                return True, *expected
    return False, *expected


def compare_timing(rows, reference, offset, shots, limits, tallies, mismatches):
    """The shot row's timing (hud-ticks.csv's burst_* and timing_* columns) against the reference's, per burst."""
    bursts = {}
    for r in rows:
        if r["burst_tick"] in ("", "-1"):
            continue
        key = (r["steamid"], int(r["burst_tick"]))
        if key not in bursts:
            # The burst counts only if its first shot was on a tick the log checks.
            bursts[key] = {"counted": r["paused"] == "0" and r["skipping"] == "0" and r["settled"]}
        bursts[key].update(verdict=r["burst_verdict"], ticks=int(r["timing_ticks"]), text=r["timing_text"])

    for (steamid, demo_tick), b in sorted(bursts.items()):
        if not b["counted"]:
            continue
        verdict, ticks = b["verdict"], b["ticks"]
        pending = verdict != "accurate" and ticks == TIMING_PENDING
        if not pending:
            expected = timing_text(verdict, ticks)
            ok = b["text"] == expected
            tallies["timing text"].add(ok, ok)
            if not ok and len(mismatches["timing text"]) < 10:
                mismatches["timing text"].append(f"demo tick {demo_tick}: '{b['text']}' for {verdict} {ticks} ticks, "
                                                 f"expected '{expected}'")
        if pending or (verdict == "accurate" and ticks < 0) or shots is None:
            continue

        tick = demo_tick + offset
        candidates = [t for t in shots.get(steamid, []) if abs(t - tick) <= SHOT_TOLERANCE]
        if not candidates:
            continue  # "shots real" counts it
        ref_tick = min(candidates, key=lambda t: (abs(t - tick), t))
        ref = reference.get(steamid, ref_tick)
        ref_accurate = is_reference_accurate(ref, limits)
        if ref_accurate is None:
            continue
        ref_verdict = "in_air" if ref.airborne else "accurate" if ref_accurate else "moving"
        if ref_verdict != verdict:
            continue  # "shot verdict" counts it
        expected = reference_timing(reference, steamid, ref_tick, verdict, limits)
        if expected is None:
            continue
        if KEPT_MOVING in (ticks, expected):
            other = expected if ticks == KEPT_MOVING else ticks
            strict = ticks == expected
            ok = strict or other >= LATE_STOP_TICKS - JITTER + 1
        else:
            strict = ticks == expected
            ok = abs(ticks - expected) <= JITTER
        tallies["shot timing"].add(ok, strict)
        if not ok and len(mismatches["shot timing"]) < 10:
            mismatches["shot timing"].append(f"server tick {tick}: HUD {verdict} {ticks} ticks ('{b['text']}'), "
                                             f"reference {expected} (its shot on {ref_tick})")


def compare_glide(frames, settled_ticks, reference, offset, limits, tallies, mismatches):
    """Slow motion: each frame's drawn speed against the reference's speeds of the tick before and the tick shown."""
    last = {}
    for f in frames:
        if f["paused"] != "0" or int(f["demo_tick"]) not in settled_ticks:
            continue
        steamid, demo_tick = f["steamid"], int(f["demo_tick"])
        tick = demo_tick + offset
        fraction = float(f["tick_fraction"])
        drawn = float(f["drawn_speed"])
        previous = reference.get(steamid, tick - 1)
        current = reference.get(steamid, tick)
        if previous is None or current is None or not current.alive or not previous.alive:
            continue
        low, high = sorted((previous.speed, current.speed))
        tolerance = speed_tolerance(high, "networked")
        problems = []
        if not 0 <= fraction <= 1:
            problems.append(f"fraction {fraction}")
        if (steamid, demo_tick) in last and fraction < last[(steamid, demo_tick)]:
            problems.append(f"fraction went back to {fraction} from {last[(steamid, demo_tick)]}")
        last[(steamid, demo_tick)] = fraction
        blend = float(f["previous_speed"]) + (float(f["speed"]) - float(f["previous_speed"])) * min(max(fraction, 0), 1)
        if abs(drawn - blend) > 0.01:
            problems.append(f"drawn {drawn:.3f} isn't the blend {blend:.3f}")
        if not low - tolerance <= drawn <= high + tolerance:
            problems.append(f"drawn {drawn:.1f} outside the reference's {low:.1f}-{high:.1f}")
        limit = reference_limit(current, limits)
        if f["shows_threshold"] == "1" and limit is not None and current.airborne is not None:
            word = "in_air" if current.airborne else "accurate" if drawn <= limit * THRESHOLD_SLACK else "moving"
            # A speed within the tolerance of the limit may read either way.
            near = abs(drawn - limit * THRESHOLD_SLACK) <= tolerance
            if word != f["live_state"] and not (near and f["live_state"] in ("accurate", "moving")):
                problems.append(f"word {f['live_state']} at {drawn:.1f}, reference {word} against {limit:.1f}")
        if "distance_text" in f and f["threshold"]:
            ok, word, line = panel_text_matches(f["live_state"], f["distance_text"], f["shows_threshold"] == "1",
                                                f["on_ground"] != "0", drawn, float(f["threshold"]))
            if not ok:
                problems.append(f"text {f['live_state']} '{f['distance_text']}', expected {word} '{line}'")
        tallies["glide"].add(not problems, not problems)
        if problems and len(mismatches["glide"]) < 10:
            mismatches["glide"].append(f"demo tick {demo_tick} at {fraction:.2f}: " + "; ".join(problems))


def match_shots(game_ticks, reference_ticks):
    """Pairs each HUD shot with the nearest unpaired reference shot within SHOT_TOLERANCE, in tick order.

    Both lists are sorted server ticks (a tick repeats for several shots). Returns [(game index, reference index)].
    """
    pairs = []
    used = set()
    for i, tick in enumerate(game_ticks):
        best = None
        for j in range(bisect.bisect_left(reference_ticks, tick - SHOT_TOLERANCE), len(reference_ticks)):
            ref_tick = reference_ticks[j]
            if ref_tick > tick + SHOT_TOLERANCE:
                break
            if j not in used and (best is None or abs(ref_tick - tick) < abs(reference_ticks[best] - tick)):
                best = j
        if best is not None:
            used.add(best)
            pairs.append((i, best))
    return pairs


def compare_shots(shot_rows, eligible_ticks, reference, shots, tallies, mismatches, limits=None, unmeasured=None):
    """The shot checks for one log. shot_rows: {steamid: [(server tick, verdict, threshold), ...]}, one per shot;
    eligible_ticks: {steamid: {server tick: threshold}} where the HUD showed a gun and the tick counts. limits: the
    reference's own thresholds (load_limits); None judges the reference with the HUD's threshold, as before G1."""
    for steamid, ticks in eligible_ticks.items():
        # Shots count only when their whole matching window lies in a stretch the log covers: at the edge of a log, a
        # seek or a knife-out stretch, the partner could be just outside. The log has a row per frame, not per tick,
        # so a stretch may skip a few ticks. The matching itself uses every shot, so such a partner still pairs.
        starts, ends = [], []
        for tick in sorted(ticks):
            if ends and tick - ends[-1] <= MAX_ROW_GAP:
                ends[-1] = tick
            else:
                starts.append(tick)
                ends.append(tick)

        def inside(tick):
            span = bisect.bisect_right(starts, tick - SHOT_TOLERANCE) - 1
            return span >= 0 and tick + SHOT_TOLERANCE <= ends[span]

        game = sorted(shot_rows.get(steamid, []))
        expected = shots.get(steamid, [])
        pairs = match_shots([g[0] for g in game], expected)
        paired_game = {i for i, _ in pairs}
        paired_reference = {j for _, j in pairs}
        same_tick = [(i, j) for i, j in pairs if game[i][0] == expected[j]]
        same_tick_game = {i for i, _ in same_tick}
        same_tick_reference = {j for _, j in same_tick}

        for j, tick in enumerate(expected):
            if not inside(tick):
                continue
            found = j in paired_reference
            tallies["shots found"].add(found, j in same_tick_reference)
            if not found and len(mismatches["shots found"]) < 10:
                mismatches["shots found"].append(f"server tick {tick}: reference shot, none in the HUD")
        for i, (tick, _, _) in enumerate(game):
            if not inside(tick):
                continue
            real = i in paired_game
            tallies["shots real"].add(real, i in same_tick_game)
            if not real and len(mismatches["shots real"]) < 10:
                mismatches["shots real"].append(f"server tick {tick}: HUD shot, none in the reference")

        for i, j in pairs:
            tick, verdict, threshold = game[i]
            if not inside(tick):
                continue
            ref_tick = expected[j]
            ref = reference.get(steamid, ref_tick)
            if ref is None or ref.airborne is None:
                continue
            around = [x for x in window(reference, steamid, ref_tick, JITTER) if x is not None]
            if limits is not None:
                if any(reference_limit(x, limits) is None for x in around):
                    unmeasured["shots"] += 1
                    continue
                verdicts = {reference_verdict(x, reference_limit(x, limits)) for x in around}
                threshold = reference_limit(ref, limits)
            else:
                verdicts = {reference_verdict(x, threshold) for x in around}
            if len(verdicts) != 1:
                continue
            tallies["shot verdict"].add(verdict in verdicts, verdict == reference_verdict(ref, threshold))
            if verdict not in verdicts and len(mismatches["shot verdict"]) < 10:
                mismatches["shot verdict"].append(
                    f"server tick {ref_tick}: HUD {verdict}, reference {reference_verdict(ref, threshold)} "
                    f"(speed {ref.speed:.1f}, threshold {threshold:.1f}, airborne {int(ref.airborne)})"
                )


def compare(rows, reference, offset, key_offset, shots=None, limits=None):
    """Tallies every check for one log. key_offset None skips the keys; shots None skips the shot checks. limits: the
    reference's own thresholds (load_limits); None judges the reference with the HUD's threshold and skips the limit
    check."""
    tallies = {name: Tally() for name in CHECKS}
    unmeasured = {"ticks": 0, "shots": 0}
    scope = Tally()
    spikes = []
    mismatches = defaultdict(list)
    has_button_validity = bool(rows) and "buttons_valid" in rows[0]
    has_shots = shots is not None and bool(rows) and "shots" in rows[0]
    shot_rows = defaultdict(list)
    eligible_ticks = defaultdict(dict)
    eligible = 0

    for r in rows:
        if r["paused"] != "0" or r["skipping"] != "0" or r["alive"] != "1" or not r["settled"]:
            continue
        steamid, tick = r["steamid"], r["tick"] + offset
        # Shots before the reference-row test: the parser now and then reads two ticks in one frame and has no row
        # for the first, and a shot the HUD shows on that tick still has its partner a tick away.
        limit = number(r["threshold"])
        if has_shots and r["shows_threshold"] == "1" and limit is not None:
            eligible_ticks[steamid][tick] = limit
            for _ in range(int(r["shots"] or 0)):
                shot_rows[steamid].append((tick, r["shot_verdict"], limit))

        if "live_state" in r and r["live_state"] and limit is not None:
            # At full speed the panel draws the tick's own speed; the per-frame blend is the glide check's.
            if float(r["timescale"] or 1) > 0.5:
                ok, word, line = panel_text_matches(r["live_state"], r["distance_text"], r["shows_threshold"] == "1",
                                                    r["on_ground"] != "0", float(r["speed"]), limit)
                tallies["panel text"].add(ok, ok)
                if not ok and len(mismatches["panel text"]) < 10:
                    mismatches["panel text"].append(f"tick {r['tick']}: HUD {r['live_state']} '{r['distance_text']}', "
                                                    f"expected {word} '{line}' at {float(r['speed']):.2f}")

        ref = reference.get(steamid, tick)
        if ref is None or not all(
            x is not None and x.alive for x in (reference.get(steamid, tick - d) for d in (0, 8, ALIVE_TICKS))
        ):
            continue
        eligible += 1

        near = window(reference, steamid, tick, JITTER)
        game_speed = float(r["speed"])
        source = r["speed_source"]
        if source in ("networked", "delta"):
            ok = speed_matches(game_speed, source, near)
            tallies["speed"].add(ok, speed_matches(game_speed, source, [ref]))
            if not ok and len(mismatches["speed"]) < 10:
                mismatches["speed"].append(f"tick {r['tick']}: HUD {game_speed:.1f} ({source}), reference {ref.speed:.1f}")
        if game_speed > SPIKE_SPEED:
            spikes.append(r["tick"])

        if r["shows_threshold"] == "1" and limit is not None and limits is not None:
            # The HUD's threshold against the reference's, away from weapon and scope switches.
            ref_limits = {reference_limit(x, limits) for x in window(reference, steamid, tick, JITTER + 2)}
            if None in ref_limits:
                unmeasured["ticks"] += 1
            elif len(ref_limits) == 1:
                ref_limit = ref_limits.pop()
                ok = abs(limit - ref_limit) <= LIMIT_TOLERANCE
                tallies["limit"].add(ok, ok)
                if not ok and len(mismatches["limit"]) < 10:
                    mismatches["limit"].append(f"tick {r['tick']}: HUD {limit:.2f}, reference {ref_limit:.2f} "
                                               f"(weapon {ref.weapon_def}, mode {ref.weapon_mode or '-'}, "
                                               f"scoped {int(ref.scoped)})")

        if r["shows_threshold"] == "1" and limit is not None:
            around = window(reference, steamid, tick, JITTER + 1)
            if limits is not None:
                ref_limits = [reference_limit(x, limits) for x in around]
            else:
                ref_limits = [limit] * len(around)
            if all(x is not None for x in around) and None not in ref_limits:
                states = {x.speed > x_limit * THRESHOLD_SLACK for x, x_limit in zip(around, ref_limits)}
                if len(states) == 1:
                    game_above = r["above_threshold"] == "1"
                    ref_limit = ref_limits[len(around) // 2]
                    tallies["threshold"].add(game_above in states,
                                             game_above == (ref.speed > ref_limit * THRESHOLD_SLACK))
                    if game_above not in states and len(mismatches["threshold"]) < 10:
                        mismatches["threshold"].append(
                            f"tick {r['tick']}: HUD {'above' if game_above else 'below'} {limit:.1f} at "
                            f"{game_speed:.1f}, reference {ref.speed:.1f} against {ref_limit:.1f}"
                        )

        around = window(reference, steamid, tick, JITTER + 2)
        definitions = {x.weapon_def for x in around if x is not None}
        if len(definitions) == 1 and ref.weapon_def and int(r["weapon_def"] or 0) > 0:
            ok = r["weapon_def"] == ref.weapon_def
            tallies["weapon"].add(ok, ok)
            if not ok and len(mismatches["weapon"]) < 10:
                mismatches["weapon"].append(f"tick {r['tick']}: HUD {r['weapon_def']}, reference {ref.weapon_def}")
            if r["is_scoped"] in ("0", "1"):
                game_scoped = r["is_scoped"] == "1"
                scope.add(any(x is not None and x.scoped == game_scoped for x in near), game_scoped == ref.scoped)

        if r.get("on_ground") in ("0", "1") and ref.airborne is not None:
            around = window(reference, steamid, tick, JITTER + 1)
            if all(x is not None for x in around):
                states = {not x.airborne for x in around}
                if len(states) == 1:
                    game_on_ground = r["on_ground"] == "1"
                    tallies["ground"].add(game_on_ground in states, game_on_ground == (not ref.airborne))
                    if game_on_ground not in states and len(mismatches["ground"]) < 10:
                        mismatches["ground"].append(
                            f"tick {r['tick']}: HUD {'on the ground' if game_on_ground else 'in the air'}, "
                            f"reference {'in the air' if ref.airborne else 'on the ground'}"
                        )

        if key_offset is None or (has_button_validity and r["buttons_valid"] != "1"):
            continue
        key_tick = r["tick"] + key_offset
        key_ref = reference.get(steamid, key_tick)
        if key_ref is None:
            continue
        key_near = window(reference, steamid, key_tick, JITTER)
        game_buttons = int(r["buttons"])
        for name, bit in {**BUTTON_BITS, "fire": FIRE_BIT}.items():
            game_bit = bool(game_buttons & bit)
            tallies[f"button {name}"].add(
                any(x is not None and bool(x.buttons & bit) == game_bit for x in key_near),
                bool(key_ref.buttons & bit) == game_bit,
            )

    if has_shots:
        compare_shots(shot_rows, eligible_ticks, reference, shots, tallies, mismatches, limits, unmeasured)
    if rows and "burst_tick" in rows[0] and limits is not None:
        compare_timing(rows, reference, offset, shots, limits, tallies, mismatches)
    return {"eligible": eligible, "tallies": tallies, "scope": scope, "spikes": spikes, "mismatches": mismatches,
            "unmeasured": unmeasured}


def percent(value):
    return "    n/a" if value is None else f"{100 * value:6.2f}%"


def key_timing(lead):
    """(verdict, text) for the keys' offset minus the speed's; None when there was no key data."""
    if lead is None:
        return "no data", "no key data with a movement key held"
    if lead == 0:
        text = "keys and speed from the same tick"
    else:
        ticks = f"{abs(lead)} tick{'s' if abs(lead) != 1 else ''}"
        text = f"keys shown {ticks} {'ahead of' if lead > 0 else 'behind'} the speed"
    return ("PASS" if abs(lead) <= JITTER else "FAIL"), text


def check_lines(tallies, leads, spikes, scope, unmeasured=None):
    """The verdict and report lines for a set of tallies: "no data" when nothing could be checked."""
    lines = []
    failed = False
    any_data = False
    for name, target in CHECKS.items():
        tally = tallies[name]
        share = tally.share()
        if share is None:
            verdict = "no data"
        else:
            any_data = True
            verdict = "PASS" if share >= target else "FAIL"
            failed |= verdict == "FAIL"
        lines.append(f"  {name:<13} {verdict:<7} {percent(share)} of {tally.total:>6} (same tick only "
                     f"{percent(tally.strict_share())}), target {100 * target:.1f}%")

    distinct = sorted({lead for lead in leads if lead is not None})
    verdict, text = key_timing(max(distinct, key=abs) if distinct else None)
    if len(distinct) > 1:
        text += f" (leads seen: {', '.join(str(lead) for lead in distinct)})"
    failed |= verdict == "FAIL"
    lines.append(f"  {'key timing':<13} {verdict:<7} {text} (target within {JITTER})")
    lines.append(f"  {'scope':<13} {'info':<7} {percent(scope.share())} of {scope.total:>6}")
    if unmeasured is not None:
        lines.append(f"  {'unmeasured':<13} {'info':<7} {unmeasured['ticks']} ticks and {unmeasured['shots']} shots "
                     "not checked: no measured max speed for the weapon")

    failed |= bool(spikes)
    lines.append(f"  {'spikes':<13} {'PASS' if not spikes else 'FAIL':<7} {len(spikes)} ticks above "
                 f"{SPIKE_SPEED:.0f} u/s" + (f", first at tick {spikes[0]}" if spikes else ""))
    return ("FAIL" if failed else "PASS" if any_data else "no data"), lines


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("reference", type=Path, help="CSV written by tools/reference")
    parser.add_argument("game", type=Path, nargs="+", help="hud-ticks.csv files from the game")
    parser.add_argument("--offset", type=int, help="demo tick -> server tick offset, found per file when omitted")
    parser.add_argument("--shots", type=Path, help="the reference's shots (tools/reference -shots)")
    parser.add_argument("--json", type=Path, help="also write the results here")
    parser.add_argument("--limits", type=Path, default=DEFAULT_LIMITS,
                        help="measured max speeds (tools/measure_weapon_speeds.py --json)")
    args = parser.parse_args(argv)
    limits = load_limits(args.limits)

    games = [(path, load_game(path)) for path in args.game]
    wanted = {}
    for _, rows in games:
        mark_settled(rows)
        for r in rows:
            low, high = wanted.get(r["steamid"], (r["tick"], r["tick"]))
            wanted[r["steamid"]] = (min(low, r["tick"]), max(high, r["tick"]))
    margin = MAX_OFFSET + MAX_KEY_SHIFT + ALIVE_TICKS + JITTER + 3
    wanted = {steamid: (low - margin, high + margin) for steamid, (low, high) in wanted.items()}
    reference = Reference.load(args.reference, wanted)
    shots = None
    if args.shots:
        shots, source = load_shots(args.shots, wanted)
        print(f"Reference shots: {sum(len(t) for t in shots.values())} in range, from "
              f"{'weapon_fire game events' if source == 'game_event' else 'm_fLastShotTime changes'}")

    totals = {name: Tally() for name in CHECKS}
    total_scope = Tally()
    total_unmeasured = {"ticks": 0, "shots": 0}
    leads, spikes, summaries, with_data = [], [], [], 0
    for path, rows in games:
        if args.offset is not None:
            offset, share = args.offset, 1.0
        else:
            offset, share = find_offset(rows, reference)
        if offset is None:
            print(f"{path}: {len(rows)} rows, too little movement to line up with the reference: no data")
            summaries.append({"file": str(path), "rows": len(rows), "verdict": "no data"})
            continue

        key_offset = find_key_offset(rows, reference, offset)
        lead = None if key_offset is None else key_offset - offset
        result = compare(rows, reference, offset, key_offset, shots, limits)
        frames_path = path.with_name(path.stem + ".frames.csv")
        if frames_path.exists():
            settled = {r["tick"] for r in rows if r["settled"]}
            compare_glide(load_frames(frames_path), settled, reference, offset, limits, result["tallies"],
                          result["mismatches"])
        verdict, lines = check_lines(result["tallies"], [lead], result["spikes"], result["scope"],
                                     result["unmeasured"])
        print(f"{path}: {len(rows)} rows, {result['eligible']} eligible, server tick = demo tick {offset:+d} "
              f"({100 * share:.1f}% exact): {verdict}")
        print("\n".join(lines))
        for kind, examples in result["mismatches"].items():
            print(f"  {kind} mismatches, first {len(examples)}:")
            print("\n".join(f"    {e}" for e in examples))

        with_data += verdict != "no data"
        for name in CHECKS:
            totals[name].merge(result["tallies"][name])
        total_scope.merge(result["scope"])
        for kind, count in result["unmeasured"].items():
            total_unmeasured[kind] += count
        leads.append(lead)
        spikes += result["spikes"]
        summaries.append({
            "file": str(path), "rows": len(rows), "eligible": result["eligible"], "offset": offset,
            "key_lead_ticks": lead, "spikes": len(result["spikes"]), "verdict": verdict,
            "unmeasured": result["unmeasured"],
            "checks": {name: {"share": t.share(), "strict": t.strict_share(), "total": t.total}
                       for name, t in result["tallies"].items()},
        })

    verdict, lines = check_lines(totals, leads, spikes, total_scope, total_unmeasured)
    print(f"All files ({with_data} of {len(games)} with data): {verdict}")
    print("\n".join(lines))
    if args.json:
        args.json.write_text(json.dumps({
            "reference": str(args.reference), "limits": str(args.limits), "verdict": verdict, "files": summaries,
            "unmeasured": total_unmeasured,
            "totals": {name: {"share": t.share(), "strict": t.strict_share(), "total": t.total, "target": CHECKS[name]}
                       for name, t in totals.items()},
        }, indent=2) + "\n", encoding="utf-8")
    return 0 if verdict == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
