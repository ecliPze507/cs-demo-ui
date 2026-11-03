#!/usr/bin/env python3
"""Summarises the CSV files written by the plugin (hud_csv / HUD_CSV=1) for tests T1 and T4.

  hud-ticks.csv    the spectated player as the HUD sees it
  hud-players.csv  every alive player, every tick

T1: is the networked m_vecServerVelocity filled on every pawn and consistent with position deltas?
T4: does m_weaponMode follow scoping, or is the pawn's m_bIsScoped needed?

Usage: python -I tools/analyze_hud_csv.py file.csv [more.csv ...]
"""

import csv
import math
import statistics
import sys
from collections import Counter, defaultdict

SCOPED_WEAPONS = {"weapon_awp", "weapon_ssg08", "weapon_aug", "weapon_sg556", "weapon_scar20", "weapon_g3sg1"}
TICK = 1 / 64
WINDOW = 5  # position changes, same as kHudDeltaWindow


def number(value):
    try:
        return float(value)
    except (TypeError, ValueError):
        return None


def load(path):
    with open(path, newline="", encoding="utf-8") as handle:
        reader = csv.DictReader(handle)
        rows = [r for r in reader if None not in r.values() and None not in r]  # drop a row cut by the game closing
    return reader.fieldnames or [], rows


def ratio_stats(pairs):
    ratios = [v / d for v, d in pairs if d > 0]
    if not ratios:
        return "no data"
    within = sum(1 for r in ratios if abs(r - 1) <= 0.05) / len(ratios)
    within10 = sum(1 for r in ratios if abs(r - 1) <= 0.10) / len(ratios)
    return f"median ratio {statistics.median(ratios):.3f}, within 5%: {within:.0%}, within 10%: {within10:.0%}"


def scope_report(rows):
    """T4 over rows holding a weapon with a scoped speed: combinations and how fast weapon_mode follows is_scoped."""
    scoped_rows = [r for r in rows if r["weapon_class"] in SCOPED_WEAPONS]
    print(f"T4: {len(scoped_rows)} rows holding a scoped weapon")
    if not scoped_rows:
        return
    combos = Counter((r["weapon_class"], r["weapon_mode"], r["is_scoped"]) for r in scoped_rows)
    for (weapon, mode, scoped), count in sorted(combos.items()):
        print(f"  {weapon}: weapon_mode={mode} is_scoped={scoped}: {count}")

    by_player = defaultdict(list)
    for r in scoped_rows:
        by_player[r["steamid"]].append(r)
    flips, lags, unmatched = 0, [], 0
    for player_rows in by_player.values():
        player_rows.sort(key=lambda r: int(r["demo_tick"]))
        for i in range(1, len(player_rows)):
            previous, current = player_rows[i - 1], player_rows[i]
            if current["weapon_class"] != previous["weapon_class"] or current["is_scoped"] == previous["is_scoped"]:
                continue
            flips += 1
            want = "1" if current["is_scoped"] == "1" else "0"
            start = int(current["demo_tick"])
            for later in player_rows[i:i + 64]:
                if later["weapon_mode"] == want:
                    lags.append(int(later["demo_tick"]) - start)
                    break
            else:
                unmatched += 1
    print(f"  is_scoped flips: {flips}, followed by weapon_mode: {len(lags)}, never followed: {unmatched}")
    if lags:
        print(f"  lag ticks: max {max(lags)}, median {statistics.median(lags)}, "
              f"within 1 tick: {sum(1 for lag in lags if lag <= 1) / len(lags):.0%}")


def summarise_ticks(path, rows):
    print(f"== {path}: {len(rows)} rows (spectated player)")
    if not rows:
        return
    ticks = [int(r["demo_tick"]) for r in rows]
    print(f"ticks {min(ticks)}..{max(ticks)}, players {len({r['steamid'] for r in rows})}")
    print("speed source:", dict(Counter(r["speed_source"] for r in rows)))
    alive = [r for r in rows if r["alive"] == "1"]
    pairs = [(number(r["speed_networked"]), number(r["speed_delta"])) for r in alive]
    moving = [(v, d) for v, d in pairs if v is not None and d is not None and d > 50]
    filled = [(v, d) for v, d in moving if v > 1]
    if moving:
        print(f"T1 spectated: networked filled {len(filled)}/{len(moving)} moving rows; {ratio_stats(filled)}")
    speeds = [number(r["speed"]) or 0 for r in alive]
    print(f"max shown speed {max(speeds, default=0):.1f}, rows above 400 u/s: {sum(1 for s in speeds if s > 400)}")
    scope_report(alive)
    unknown = Counter(r["weapon_class"] for r in rows if r["weapon_known"] == "0" and r["weapon_class"])
    if unknown:
        print("weapons not in the table:", dict(unknown))


def summarise_players(path, rows):
    print(f"== {path}: {len(rows)} rows (every player)")
    if not rows:
        return
    by_player = defaultdict(list)
    for r in rows:
        by_player[r["steamid"]].append(r)
    print(f"players {len(by_player)}")

    # Other players update in snapshots (every few ticks), and m_vecServerVelocity is the velocity at each snapshot.
    # Under constant acceleration, the move between two snapshots divided by their tick gap equals the average of the
    # velocities at both ends, so that is the comparison.
    all_pairs, per_player, snapshot_gaps = [], {}, Counter()
    for steamid, player_rows in by_player.items():
        player_rows.sort(key=lambda r: int(r["demo_tick"]))
        snapshots = []
        for r in player_rows:
            point = (float(r["x"]), float(r["y"]), float(r["z"]))
            if not snapshots or point != snapshots[-1][1]:
                snapshots.append((int(r["demo_tick"]), point, r))
        pairs, moving_with_empty = [], 0
        for (tick0, p0, r0), (tick1, p1, r1) in zip(snapshots, snapshots[1:]):
            gap = tick1 - tick0
            snapshot_gaps[gap] += 1
            if gap > 16 or r0["interp_frame"] != r1["interp_frame"] or not r0["server_vx"] or not r1["server_vx"]:
                continue
            delta = math.hypot(p1[0] - p0[0], p1[1] - p0[1]) / (gap * TICK)
            vx = (float(r0["server_vx"]) + float(r1["server_vx"])) / 2
            vy = (float(r0["server_vy"]) + float(r1["server_vy"])) / 2
            if delta > 50:
                average = math.hypot(vx, vy)
                pairs.append((average, delta))
                if average <= 1:
                    moving_with_empty += 1
        per_player[steamid] = (len(pairs), moving_with_empty)
        all_pairs.extend(pairs)
    print("snapshot gaps (ticks):", dict(sorted(snapshot_gaps.most_common(6))))
    total = sum(n for n, _ in per_player.values())
    empty = sum(e for _, e in per_player.values())
    print(f"T1 every pawn: {total} snapshot pairs moving > 50 u/s, networked 0 at both ends: {empty}; "
          f"{ratio_stats(all_pairs)}")
    print(f"  players moving in the sample: {sum(1 for n, _ in per_player.values() if n)}, "
          f"with the field never filled while moving: {sum(1 for n, e in per_player.values() if n and e == n)}")
    scope_report(rows)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    for path in sys.argv[1:]:
        fields, rows = load(path)
        if "speed_source" in fields:
            summarise_ticks(path, rows)
        else:
            summarise_players(path, rows)
    return 0


if __name__ == "__main__":
    sys.exit(main())
