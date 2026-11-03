#!/usr/bin/env python3
"""Checks the HUD's in-game log against the offline reference parser (M4 in the Implementation scope).

  out\\reference\\reference.exe -demo match.dem -out match.reference.csv      (tools/reference, demoinfocs-golang)
  python -I tools/compare_reference.py match.reference.csv run1.csv [run2.csv ...] [--json summary.json]

The in-game files are hud-ticks.csv logs (HUD_CSV=1, tools/testbench.ps1 -Csv): one row per demo tick the game showed,
for the player the camera follows. Each row is joined with the reference row of the same player at the same server
tick and checked against the pass criteria:

  speed      within 1 u/s or 1% (networked) / 3% (position deltas) on >= 99% of eligible ticks
  threshold  above/below the weapon's accuracy threshold agrees on >= 99.5%, ignoring 1 tick either side of a crossing
  weapon     100% match, ignoring 2 ticks either side of a switch
  buttons    >= 99% per bit for W/A/S/D, crouch, walk and jump where the HUD has input data; fire >= 95%
  key timing the keys the HUD shows belong to the same tick as the speed it shows, within 1 tick
  spikes     no tick above 400 u/s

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
import csv
import json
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
    "threshold": 0.995,
    "weapon": 1.0,
    **{f"button {name}": 0.99 for name in BUTTON_BITS},
    "button fire": 0.95,
}
SPIKE_SPEED = 400.0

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
    __slots__ = ("alive", "speed", "weapon_def", "buttons", "scoped")

    def __init__(self, f, column):
        self.alive = f[column["alive"]] == "1"
        self.speed = float(f[column["speed"]])
        self.weapon_def = f[column["weapon_def"]]
        self.buttons = int(f[column["buttons"]])
        self.scoped = f[column["is_scoped"]] == "1"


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


def compare(rows, reference, offset, key_offset):
    """Tallies every check for one log. key_offset None skips the keys."""
    tallies = {name: Tally() for name in CHECKS}
    scope = Tally()
    spikes = []
    mismatches = defaultdict(list)
    has_button_validity = bool(rows) and "buttons_valid" in rows[0]
    eligible = 0

    for r in rows:
        if r["paused"] != "0" or r["skipping"] != "0" or r["alive"] != "1" or not r["settled"]:
            continue
        steamid, tick = r["steamid"], r["tick"] + offset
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

        limit = number(r["threshold"])
        if r["shows_threshold"] == "1" and limit is not None:
            around = window(reference, steamid, tick, JITTER + 1)
            if all(x is not None for x in around):
                states = {x.speed > limit for x in around}
                if len(states) == 1:
                    game_above = r["above_threshold"] == "1"
                    tallies["threshold"].add(game_above in states, game_above == (ref.speed > limit))
                    if game_above not in states and len(mismatches["threshold"]) < 10:
                        mismatches["threshold"].append(
                            f"tick {r['tick']}: HUD {'above' if game_above else 'below'} {limit:.1f} at "
                            f"{game_speed:.1f}, reference {ref.speed:.1f}"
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

    return {"eligible": eligible, "tallies": tallies, "scope": scope, "spikes": spikes, "mismatches": mismatches}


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


def check_lines(tallies, leads, spikes, scope):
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

    failed |= bool(spikes)
    lines.append(f"  {'spikes':<13} {'PASS' if not spikes else 'FAIL':<7} {len(spikes)} ticks above "
                 f"{SPIKE_SPEED:.0f} u/s" + (f", first at tick {spikes[0]}" if spikes else ""))
    return ("FAIL" if failed else "PASS" if any_data else "no data"), lines


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("reference", type=Path, help="CSV written by tools/reference")
    parser.add_argument("game", type=Path, nargs="+", help="hud-ticks.csv files from the game")
    parser.add_argument("--offset", type=int, help="demo tick -> server tick offset, found per file when omitted")
    parser.add_argument("--json", type=Path, help="also write the results here")
    args = parser.parse_args(argv)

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

    totals = {name: Tally() for name in CHECKS}
    total_scope = Tally()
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
        result = compare(rows, reference, offset, key_offset)
        verdict, lines = check_lines(result["tallies"], [lead], result["spikes"], result["scope"])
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
        leads.append(lead)
        spikes += result["spikes"]
        summaries.append({
            "file": str(path), "rows": len(rows), "eligible": result["eligible"], "offset": offset,
            "key_lead_ticks": lead, "spikes": len(result["spikes"]), "verdict": verdict,
            "checks": {name: {"share": t.share(), "strict": t.strict_share(), "total": t.total}
                       for name, t in result["tallies"].items()},
        })

    verdict, lines = check_lines(totals, leads, spikes, total_scope)
    print(f"All files ({with_data} of {len(games)} with data): {verdict}")
    print("\n".join(lines))
    if args.json:
        args.json.write_text(json.dumps({
            "reference": str(args.reference), "verdict": verdict, "files": summaries,
            "totals": {name: {"share": t.share(), "strict": t.strict_share(), "total": t.total, "target": CHECKS[name]}
                       for name, t in totals.items()},
        }, indent=2) + "\n", encoding="utf-8")
    return 0 if verdict == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
