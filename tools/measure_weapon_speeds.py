#!/usr/bin/env python3
"""Measures each weapon's max speed from demos, without the game's weapon data (measurement spec, gap G1).

  python -I tools/measure_weapon_speeds.py demo1.reference.csv [demo2.reference.csv ...] \\
      [--json validation/weapon_speeds.json] [--table plugin/cs2-server-plugin/hud_weapon_speeds.generated.h]

The inputs are tools/reference CSVs: one row per player and server tick. A player running on the ground with a key held
settles at the weapon's max speed and stays there, so that speed is the most common one among such ticks; speeding up
and slowing down pass through each speed only once. The ticks counted: alive, on the ground, outside freeze time, a
movement key held, not crouching, not walking, faster than 50 u/s.

Grouped by item definition index, m_weaponMode and the scope flag. A group's max speed is its most common speed, in
steps of 0.1 u/s, once at least MIN_PLATEAU_TICKS ticks sit on it. Crouch-walking and walking speeds are measured the
same way, for their ratio to the max speed.

With --table, each group is compared with the HUD's table, picking its speed the way the HUD does
(SelectHudWeaponModeIndex in hud_weapon.cpp). The exit code is 1 if any measured group disagrees by more than
AGREE_UNITS. Standard library only.
"""

import argparse
import csv
import json
import re
import sys
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_TABLE = ROOT / "plugin" / "cs2-server-plugin" / "hud_weapon_speeds.generated.h"

MOVEMENT_BITS = (1 << 3) | (1 << 4) | (1 << 9) | (1 << 10)  # W, S, A, D
MIN_SPEED = 50.0
BIN = 0.1  # u/s
MIN_PLATEAU_TICKS = 200
AGREE_UNITS = 0.5  # u/s between the measured and the table's max speed
ABOVE_MARGIN = 1.0  # u/s: ticks this far above the plateau are counted, they should be rare


def gait(f, column):
    """'run', 'crouch' or 'walk' for a counted tick, None otherwise."""
    if (f[column["alive"]] != "1" or f[column["airborne"]] != "0" or f[column["freezetime"]] != "0"
            or not int(f[column["buttons"]]) & MOVEMENT_BITS):
        return None
    ducking, walking = f[column["ducking"]] == "1", f[column["walking"]] == "1"
    if ducking:
        return "crouch"
    return "walk" if walking else "run"


def histogram(path):
    """{(weapon_def, weapon_mode, scoped, gait): Counter of speed bins} and the class name of each weapon_def."""
    bins = defaultdict(Counter)
    classes = {}
    with open(path, newline="", encoding="utf-8") as handle:
        reader = csv.reader(handle)
        column = {name: i for i, name in enumerate(next(reader))}
        if "airborne" not in column:
            raise SystemExit(f"{path}: written before the airborne column existed; re-run tools/reference")
        c_speed, c_def, c_mode, c_scoped, c_class = (column[n] for n in
                                                     ("speed", "weapon_def", "weapon_mode", "is_scoped", "weapon_class"))
        for f in reader:
            if not f[c_def]:
                continue
            speed = float(f[c_speed])
            if speed < MIN_SPEED * (0.34 if f[column["ducking"]] == "1" else 1):
                continue
            kind = gait(f, column)
            if kind is None:
                continue
            bins[(int(f[c_def]), f[c_mode] or "", f[c_scoped] == "1", kind)][round(speed / BIN)] += 1
            classes.setdefault(int(f[c_def]), f[c_class])
    return bins, classes


def plateau(counter):
    """(speed, likely speed, ticks on it, ticks counted, ticks above it) for the most common bin. speed is None with
    fewer than MIN_PLATEAU_TICKS on it; the likely speed is that bin all the same, for the report."""
    total = sum(counter.values())
    if not counter:
        return None, None, 0, 0, 0
    top, ticks = counter.most_common(1)[0]
    speed = round(top * BIN, 1)
    above = sum(n for b, n in counter.items() if b * BIN > speed + ABOVE_MARGIN)
    return (speed if ticks >= MIN_PLATEAU_TICKS else None), speed, ticks, total, above


def load_table(path):
    """{item definition index: (class name, unscoped, scoped)} from the generated header."""
    pattern = re.compile(r'\{(\d+), "(\w+)", ([\d.]+)f, ([\d.]+)f,')
    return {int(m[1]): (m[2], float(m[3]), float(m[4])) for m in pattern.finditer(path.read_text(encoding="utf-8"))}


def table_speed(entry, weapon_mode, scoped):
    """The table's max speed for a group, chosen as the HUD chooses it (SelectHudWeaponModeIndex)."""
    _, unscoped, scoped_speed = entry
    if weapon_mode == "1":
        return scoped_speed
    if scoped_speed != unscoped and scoped:
        return scoped_speed
    return unscoped


def measure(paths, jobs=None):
    bins = defaultdict(Counter)
    classes = {}
    with ProcessPoolExecutor(max_workers=jobs) as pool:
        for file_bins, file_classes in pool.map(histogram, paths):
            for key, counter in file_bins.items():
                bins[key].update(counter)
            classes.update(file_classes)

    groups = []
    for key in sorted({k[:3] for k in bins}):
        weapon_def, weapon_mode, scoped = key
        speed, likely, ticks, total, above = plateau(bins[(*key, "run")])
        crouch = plateau(bins[(*key, "crouch")])
        walk = plateau(bins[(*key, "walk")])
        groups.append({
            "weapon_def": weapon_def, "weapon_class": classes.get(weapon_def, ""), "weapon_mode": weapon_mode,
            "scoped": scoped, "max_speed": speed, "likely_max_speed": likely, "ticks_at_max": ticks,
            "running_ticks": total,
            "ticks_above": above,
            "crouch_speed": crouch[0], "crouch_ticks": crouch[2],
            "walk_speed": walk[0], "walk_ticks": walk[2],
        })
    return groups


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("reference", type=Path, nargs="+", help="CSVs written by tools/reference")
    parser.add_argument("--table", type=Path, default=DEFAULT_TABLE, help="the HUD's generated weapon table")
    parser.add_argument("--json", type=Path, help="write the measured speeds here")
    parser.add_argument("--jobs", type=int, help="files read in parallel")
    args = parser.parse_args(argv)

    groups = measure(args.reference, args.jobs)
    table = load_table(args.table) if args.table else {}

    disagree = 0
    print(f"{'def':>4} {'class':<22} {'mode':>4} {'scope':>5} {'measured':>9} {'table':>7} {'ratio':>6}  "
          f"{'at max':>7} {'of':>8} {'above':>6}  {'crouch':>7} {'walk':>7}")
    for g in groups:
        entry = table.get(g["weapon_def"])
        expected = table_speed(entry, g["weapon_mode"], g["scoped"]) if entry else None
        g["table_speed"] = expected
        if g["max_speed"] is None or expected is None:
            g["agrees"] = None
        else:
            g["agrees"] = abs(g["max_speed"] - expected) <= AGREE_UNITS
            disagree += not g["agrees"]

        def text(value):
            return "-" if value is None else f"{value:.1f}"

        ratio = f"{g['max_speed'] / expected:.3f}" if g["max_speed"] and expected else "-"
        measured = text(g["max_speed"]) if g["max_speed"] is not None else f"({text(g['likely_max_speed'])})"
        flag = "" if g["agrees"] in (True, None) else "  <-- differs"
        print(f"{g['weapon_def']:>4} {g['weapon_class']:<22} {g['weapon_mode'] or '-':>4} {int(g['scoped']):>5} "
              f"{measured:>9} {text(expected):>7} {ratio:>6}  {g['ticks_at_max']:>7} {g['running_ticks']:>8} "
              f"{g['ticks_above']:>6}  {text(g['crouch_speed']):>7} {text(g['walk_speed']):>7}{flag}")

    measured = [g for g in groups if g["max_speed"] is not None]
    print(f"\n{len(measured)} of {len(groups)} groups measured (at least {MIN_PLATEAU_TICKS} ticks at their max; "
          f"the others in brackets, not used), "
          f"{disagree} differ from the table by more than {AGREE_UNITS} u/s")
    crouch = [g["crouch_speed"] / g["max_speed"] for g in measured if g["crouch_speed"]]
    walk = [g["walk_speed"] / g["max_speed"] for g in measured if g["walk_speed"]]
    if crouch:
        print(f"Crouch-walking: {min(crouch):.4f} to {max(crouch):.4f} of the max speed ({len(crouch)} groups)")
    if walk:
        print(f"Walking: {min(walk):.4f} to {max(walk):.4f} of the max speed ({len(walk)} groups)")

    if args.json:
        args.json.write_text(json.dumps({
            "about": "Each weapon's max speed, measured from demos by tools/measure_weapon_speeds.py: the most common "
                     "speed of players running on the ground with it. Independent of the game's weapon data, so "
                     "tools/compare_reference.py judges the reference with these, not with the HUD's table. "
                     "See docs/measurement-spec.md (G1).",
            "sources": [p.name for p in args.reference],
            "bin_units": BIN, "min_plateau_ticks": MIN_PLATEAU_TICKS,
            "weapons": groups,
        }, indent=2) + "\n", encoding="utf-8", newline="\n")
    return 1 if disagree else 0


if __name__ == "__main__":
    sys.exit(main())
