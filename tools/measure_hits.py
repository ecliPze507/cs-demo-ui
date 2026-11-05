#!/usr/bin/env python3
"""Measures hits ("tagging") in demos, for the HUD's hit marks and "tagged" shot timing (docs/validation.md, finding 37).

  python -I tools/measure_hits.py <dir with <demo>.reference.csv, <demo>.shots.csv, <demo>.hurts.csv>...
                                  [--json validation/hits.json] [--examples hits-examples.csv]

The inputs are tools/reference outputs (-shots, -hurts). The HUD calls a tick a hit when the spectated pawn's
m_flVelocityModifier is lower than on the tick before (hud_hits.h). This checks that rule against what the HUD doesn't
read:

  1. Cause: every drop of the modifier has a player_hurt game event (the server's record of damage) for that player
     0 to 3 ticks before it, and how many ticks before.
  2. Effect: on the ground, with the modifier below 1, the speed is at most modifier x the weapon's max speed (measured
     from demos, validation/weapon_speeds.json; the reference's own, not the HUD's table): the hit cuts the speed on
     the drop's tick, so the mark goes there.
  3. The other way: which player_hurt events have no drop after them, by what hurt.
  4. Shots: of the accurate first shots of bursts (the shot row's), how many became accurate on a hit's tick, i.e. the
     shot row said "stopped N ms before" for a stop the player didn't make. By demo category.

2 and 4 leave out demos below protocol 14089 (validation/corpus.json): they don't network the velocity, the parser
works it out from positions, which overshoots a cut by a tick. 1 and 3 don't need the speed.

Every player is counted, not only one spectated. Standard library only; tools/compare_reference.py for the HUD's
accuracy rule, so the two can't drift apart.
"""

import argparse
import csv
import json
import sys
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import compare_reference as cr  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
HIT_MIN_DROP = 0.001  # kHudHitMinDrop
CAUSE_TICKS = 3       # a drop's player_hurt is at most this many ticks before it
CAP_SLACK = 0.05      # u/s, the networked speed's precision (finding 32)
MAX_CAP_OVER_SHARE = 1e-4  # of ground ticks over modifier x max speed: a hit within a tick, see main()
NOT_GUNS = {"hegrenade", "inferno", "molotov", "incgrenade", "decoy", "flashbang", "smokegrenade", "planted_c4",
            "taser", ""}


def hurt_kind(weapon):
    if weapon == "":
        return "world (fall)"
    if weapon.startswith("knife") or weapon == "bayonet":
        return "knife"
    if weapon in NOT_GUNS:
        return weapon
    return "gun"


def category_of(name):
    if name.startswith("MM_"):
        return "matchmaking"
    if name.startswith("faceit"):
        return "faceit"
    return "pro"


def max_speeds(limits):
    return {key: limit / cr.ACCURACY_FRACTION for key, limit in limits.items()}


# Before this protocol demos don't network the velocity (T2): demoinfocs derives it from positions.
NETWORKED_VELOCITY_PROTOCOL = 14089


def old_demos():
    """Corpus demo names (file stem) without networked velocity."""
    corpus = json.loads((ROOT / "validation" / "corpus.json").read_text(encoding="utf-8"))
    return {Path(d["file"]).stem for d in corpus["demos"] if d.get("protocol", 99999) < NETWORKED_VELOCITY_PROTOCOL}


def measure(job):
    folder, name, limits_path, is_old = job
    limits = cr.load_limits(limits_path)
    speeds = max_speeds(limits)
    folder = Path(folder)
    result = {"demo": name, "category": category_of(name), "networked_velocity": not is_old}

    hurts = defaultdict(list)
    with open(folder / f"{name}.hurts.csv", newline="", encoding="utf-8") as handle:
        for r in csv.DictReader(handle):
            hurts[r["steamid"]].append((int(r["tick"]), r["weapon"], int(r["health"])))

    shots = defaultdict(list)
    with open(folder / f"{name}.shots.csv", newline="", encoding="utf-8") as handle:
        by_source = defaultdict(lambda: defaultdict(list))
        for r in csv.DictReader(handle):
            if r.get("dry") != "1":
                by_source[r["source"]][r["steamid"]].append(int(r["tick"]))
        source = "game_event" if by_source.get("game_event") else "last_shot_time"
        for steamid, ticks in by_source[source].items():
            shots[steamid] = sorted(set(ticks))

    previous = {}
    hits = defaultdict(set)              # steamid -> drop ticks
    hit_rows = []                        # (steamid, tick, speed before, speed, modifier before, modifier)
    modifier_at = defaultdict(dict)      # steamid -> tick -> modifier, below 1 or the tick after
    accurate = defaultdict(dict)         # steamid -> tick -> True/False/None (HUD rule, own limit)
    alive_at = defaultdict(dict)
    ducking_at = defaultdict(dict)       # steamid -> tick -> FL_DUCKING, for the burst rule
    gun_at = defaultdict(dict)           # steamid -> tick -> (weapon_def, weapon_mode)
    cap = Counter()
    cap_worst = []
    cut = Counter()
    with open(folder / f"{name}.reference.csv", newline="", encoding="utf-8") as handle:
        reader = csv.reader(handle)
        column = {n: i for i, n in enumerate(next(reader))}
        if "velocity_modifier" not in column:
            raise SystemExit(f"{name}.reference.csv: written before the velocity_modifier column; re-run tools/reference")
        c = {n: column[n] for n in ("tick", "steamid", "alive", "speed", "weapon_def", "weapon_mode", "is_scoped",
                                     "airborne", "velocity_modifier", "velocity_prop", "ducking")}
        for f in reader:
            tick = int(f[c["tick"]])
            steamid = f[c["steamid"]]
            alive = f[c["alive"]] == "1"
            airborne = f[c["airborne"]] == "1"
            speed = float(f[c["speed"]])
            modifier = float(f[c["velocity_modifier"]]) if f[c["velocity_modifier"]] else None
            key = (f[c["weapon_def"]], f[c["weapon_mode"]], f[c["is_scoped"]] == "1")
            is_networked = f[c["velocity_prop"]] == "1" and not is_old
            limit = limits.get(key)
            alive_at[steamid][tick] = alive
            ducking_at[steamid][tick] = f[c["ducking"]] == "1"
            gun_at[steamid][tick] = (f[c["weapon_def"]], f[c["weapon_mode"]])
            accurate[steamid][tick] = (None if limit is None else
                                       alive and not airborne and cr.speed_accuracy(speed, limit) == "accurate")
            p = previous.get(steamid)
            if modifier is not None and modifier < 1:
                modifier_at[steamid][tick] = modifier
            is_drop = (p is not None and p[0] == tick - 1 and alive and p[1] and modifier is not None
                       and p[2] is not None and modifier < p[2] - HIT_MIN_DROP)
            if is_drop:
                hits[steamid].add(tick)
                hit_rows.append((steamid, tick, p[3], speed, p[2], modifier))
            # The cap: on the ground this tick and the one before (a landing carries air speed), from the networked
            # velocity (older demos only have position deltas, which overshoot). On a tick the weapon or scope changed,
            # the tick's movement may have run with either one's max speed: the larger.
            if (alive and modifier is not None and modifier < 1 and not airborne and p is not None
                    and p[0] == tick - 1 and not p[4]):
                top = speeds.get(key)
                if top is not None and p[5] != key:
                    other = speeds.get(p[5])
                    top = None if other is None else max(top, other)
                if not is_networked:
                    cap["no networked velocity"] += 1
                elif top is None:
                    cap["no measured max speed"] += 1
                else:
                    # Where the hit's new cap is under the speed before it, the speed is cut on the drop's tick.
                    if is_drop and p[5] == key and p[3] > modifier * top + 1:
                        cut["cut on the drop tick" if speed <= modifier * top + CAP_SLACK else "not yet"] += 1
                    cap["ticks"] += 1
                    if speed <= modifier * top + CAP_SLACK:
                        cap["at or under"] += 1
                    else:
                        cap["over"] += 1
                        if len(cap_worst) < 20:
                            cap_worst.append([tick, steamid, round(speed, 3), round(modifier * top, 3)])
            previous[steamid] = (tick, alive, modifier, speed, airborne, key)

    # 1. Cause
    lag = Counter()
    unexplained = []
    caused_by = Counter()
    for steamid, ticks in hits.items():
        for tick in ticks:
            before = [h for h in hurts[steamid] if tick - CAUSE_TICKS <= h[0] <= tick]
            if before:
                h = max(before)
                lag[tick - h[0]] += 1
                caused_by[hurt_kind(h[1])] += 1
            else:
                unexplained.append([tick, steamid])

    # 3. Hurts without a drop
    no_drop = Counter()
    for steamid, events in hurts.items():
        for tick, weapon, health in events:
            if health == 0:
                no_drop[(hurt_kind(weapon), "fatal")] += 1
                continue
            dropped = any(tick <= t <= tick + CAUSE_TICKS for t in hits[steamid])
            if dropped:
                no_drop[(hurt_kind(weapon), "drop")] += 1
                continue
            died = any(alive_at[steamid].get(tick + k) is False for k in range(1, CAUSE_TICKS + 1))
            slowed = tick in modifier_at[steamid]
            reason = "died within 3 ticks" if died else "already slowed" if slowed else "no drop"
            no_drop[(hurt_kind(weapon), reason)] += 1

    # 4. Accurate first shots
    first = Counter()
    examples = []
    weapons = cr.load_weapon_recovery()
    for steamid, ticks in shots.items():
        clock = cr.RecoveryClock()
        for tick in ticks:
            # The burst rule (cr.RecoveryClock), by the gun of the tick before.
            gun = gun_at[steamid].get(tick - 1) or gun_at[steamid].get(tick) or ("", "")
            weapon = weapons.get(int(gun[0])) if gun[0].isdigit() else None
            start = clock.shot(tick, weapon, 1 if gun[1] == "1" else 0,
                               lambda t, s=steamid: ducking_at[s].get(t, False))
            is_first = start != "continues"
            if not is_first:
                continue
            state = accurate[steamid]
            # The shot's verdict: its tick's speed and ground, by the limit of the tick before (HudShotLimit). Here
            # the tick's own accurate flag, with the shot's tick judged as the tick's: close enough for a count, and
            # the in-game comparison checks the HUD's own rule exactly.
            if state.get(tick) is not True:
                continue
            start = tick
            while state.get(start - 1) is True and tick - start < cr.MAX_ACCURATE_WALK:
                start -= 1
            if state.get(start - 1) is None:
                continue  # began before a tick without a limit: unknown, as the HUD's -1
            if is_old:
                continue
            first["accurate first shots"] += 1
            if start in hits[steamid]:
                first["tagged"] += 1
                examples.append([name, tick, steamid, tick - start, start])

    result.update({
        "drops": sum(len(t) for t in hits.values()),
        "drops_with_hurt": sum(lag.values()),
        "drops_without_hurt": unexplained[:20],
        "lag": {str(k): v for k, v in sorted(lag.items())},
        "drops_by_cause": dict(caused_by),
        "cap": dict(cap),
        "cut": dict(cut),
        "cap_over_examples": cap_worst,
        "hurts": {f"{k[0]}: {k[1]}": v for k, v in sorted(no_drop.items())},
        "accurate_first_shots": first["accurate first shots"],
        "tagged_first_shots": first["tagged"],
    })
    return result, examples


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("folders", nargs="+")
    parser.add_argument("--limits", default=str(cr.DEFAULT_LIMITS))
    parser.add_argument("--json")
    parser.add_argument("--examples")
    args = parser.parse_args()

    old = old_demos()
    jobs = []
    for folder in args.folders:
        for path in sorted(Path(folder).glob("*.reference.csv")):
            name = path.name[: -len(".reference.csv")]
            if (path.parent / f"{name}.hurts.csv").exists() and (path.parent / f"{name}.shots.csv").exists():
                jobs.append((str(path.parent), name, args.limits, name in old))
    if not jobs:
        raise SystemExit("no <demo>.reference.csv with .shots.csv and .hurts.csv next to it")

    with ProcessPoolExecutor(max_workers=4) as pool:
        outcomes = list(pool.map(measure, jobs))
    results = [r for r, _ in outcomes]
    examples = [e for _, ex in outcomes for e in ex]

    total = Counter()
    lag = Counter()
    causes = Counter()
    hurts = Counter()
    by_category = defaultdict(Counter)
    for r in results:
        total["drops"] += r["drops"]
        total["drops_with_hurt"] += r["drops_with_hurt"]
        total["drops_without_hurt"] += len(r["drops_without_hurt"])
        for k, v in r["lag"].items():
            lag[k] += v
        causes.update(r["drops_by_cause"])
        for k, v in r["cap"].items():
            total["cap " + k] += v
        for k, v in r["cut"].items():
            total["cut " + k] += v
        hurts.update(r["hurts"])
        by_category[r["category"]]["accurate first shots"] += r["accurate_first_shots"]
        by_category[r["category"]]["tagged"] += r["tagged_first_shots"]

    print(f"{len(results)} demos, {sum(1 for r in results if not r['networked_velocity'])} of them without networked "
          f"velocity (left out of 2 and 4)")
    print(f"1. drops of the velocity modifier: {total['drops']}, with a player_hurt 0-{CAUSE_TICKS} ticks before: "
          f"{total['drops_with_hurt']}, without: {total['drops_without_hurt']}")
    print(f"   ticks from the player_hurt to the drop: {dict(sorted(lag.items()))}")
    print(f"   what hurt: {dict(causes.most_common())}")
    print(f"2. ground ticks with the modifier below 1: {total['cap ticks']}, speed at or under modifier x max speed: "
          f"{total['cap at or under']}, over: {total['cap over']} (left out: no measured max speed "
          f"{total['cap no measured max speed']}, no networked velocity {total['cap no networked velocity']})")
    print(f"   hits whose new cap is under the speed before: cut on the drop's tick {total['cut cut on the drop tick']}, "
          f"not yet {total['cut not yet']}")
    print("3. player_hurt events, by what hurt and what followed:")
    for k, v in sorted(hurts.items()):
        print(f"   {k}: {v}")
    print("4. accurate first shots of bursts, and those whose stop was a hit's (\"tagged\"):")
    for category, counts in sorted(by_category.items()):
        n, tagged = counts["accurate first shots"], counts["tagged"]
        print(f"   {category}: {tagged} of {n} ({100 * tagged / n:.1f}%)" if n else f"   {category}: none")
    all_n = sum(c["accurate first shots"] for c in by_category.values())
    all_tagged = sum(c["tagged"] for c in by_category.values())
    print(f"   all: {all_tagged} of {all_n} ({100 * all_tagged / all_n:.1f}%)")

    if args.json:
        Path(args.json).write_text(json.dumps({
            "about": "Hits (tagging) measured from demos by tools/measure_hits.py: what drops the velocity modifier, "
                     "what it does to the speed, and how often an accurate first shot's stop was a hit's. See "
                     "docs/validation.md, finding 37.",
            "demos": results,
        }, indent=2) + "\n", encoding="utf-8", newline="\n")
    if args.examples:
        with open(args.examples, "w", newline="", encoding="utf-8") as handle:
            w = csv.writer(handle)
            w.writerow(["demo", "shot_tick", "steamid", "ticks_accurate_before", "hit_tick"])
            w.writerows(sorted(examples))
    # A hit within a tick cuts only the movement after it: on 2 of 232,732 ticks (MM_2 24542, faceit4 2229) the speed
    # fell most of the way on the drop's tick, 1.7 and 22 u/s short of the cap, and the rest on the next.
    ok = total["drops_without_hurt"] == 0 and total["cap over"] <= total["cap ticks"] * MAX_CAP_OVER_SHARE
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
