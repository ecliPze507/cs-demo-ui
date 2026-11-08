"""Checks graphs rebuilt after a seek against the graph watching left at the same tick (hud_history_store.h).

    python -I tools/compare_graph.py watched-graph.csv seeks-graph.csv [--reference demo.reference.csv]
                                     [--json out.json]
    python -I tools/compare_graph.py --self seeks-graph.csv [...]

Both files are hud-graph.csv logs (HUD_CSV=1): each dump is the whole graph and shot tracker as the panel drew them on
one frame (HudCsvWriteGraphDump). The first comes from a run that watched the stretch without a seek, with dumps at
chosen ticks (HUD_DEV_GRAPH_DUMPS); the second from a run that seeked to those ticks, where the plugin rebuilt the
graph from what it kept and from the history file. For every frame tick and player both dumped, the watched run's
first dump and the other run's last are compared. With --self, one run against itself: for every frame tick it dumped
more than once (watched, then rebuilt after a seek back), the first dump against the last. With --restores, only what
each seek or switch of player rebuilt is compared: the plugin writes it ("restore") before the frame's own tick goes
in, as the graph up to the tick before.

- every tick of the graph's window (kHudHistoryTicks back from its newest): speed and colour fraction bit for bit,
  limit shown, keys, ground state, accuracy band, drawn or not, hit or not;
- the shot markers in that window: tick, speed bit for bit, verdict;
- the last burst the shot row describes: tick, speed, limit, verdict, shots, timing, whether its stop was a hit's.

With --reference (tools/reference's CSV for the same demo, an independent parser), every rebuilt sample's speed is
checked against it at the offset that matches best, so ticks the watched run never showed (after a switch of player)
are checked too; and each tick where the two graphs differ is shown with the reference's value on that tick and the
ticks either side, to tell which graph has the demo's value.
"""

import argparse
import csv
import json
import struct
import sys
from collections import Counter, defaultdict

HISTORY_TICKS = 640  # kHudHistoryTicks (tools/test_rules_in_sync.py checks it)
DUMP_COLUMNS = ["dump", "reason", "frame_tick", "steamid", "kind", "tick"]
SAMPLE_FIELDS = ["speed", "fraction", "has_zone", "has_buttons", "on_ground", "buttons", "accuracy", "drawn", "hit",
                 "hit_punch_ms"]
FLOAT_FIELDS = {"speed", "fraction", "threshold"}
SUMMARY_FIELDS = ["tick", "speed", "verdict", "threshold", "burst_shots", "accurate_before", "until_accurate",
                  "tick_read", "by_hit"]
# In dumps since 5 Nov 2026 (hud_hits.h; hit_punch_ms since 8 Nov): left out of the comparison, and said so, when a
# file lacks them.
NEWER_FIELDS = {"hit", "by_hit", "hit_punch_ms"}
REFERENCE_STEP = 0.0015  # u/s: the reference writes speeds with 3 decimals, so a speed this close is its value
MAX_OFFSET = 8  # ticks searched either way for the reference's offset


def float_bits(text):
    """The float32 the plugin wrote with %.9g, as its bits: equal bits, equal value."""
    return struct.unpack("<I", struct.pack("<f", float(text)))[0]


def load_dumps(path):
    """({(frame_tick, steamid): [dumps in the order written]}, each with its samples, markers and summary; the
    NEWER_FIELDS the file lacks). Exits when it lacks any other column."""
    by_number = {}
    with open(path, newline="", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        header = reader.fieldnames or []
        missing = {c for c in DUMP_COLUMNS + SAMPLE_FIELDS + SUMMARY_FIELDS if c not in header}
        if missing - NEWER_FIELDS:
            sys.exit(f"{path}: not a hud-graph.csv of this format, it has no column {', '.join(sorted(missing))}")
        for row in reader:
            number = int(row["dump"])
            dump = by_number.get(number)
            if dump is None:
                dump = {"number": number, "reason": row["reason"], "frame_tick": int(row["frame_tick"]),
                        "steamid": row["steamid"], "samples": {}, "markers": [], "summary": None}
                by_number[number] = dump
            kind = row["kind"]
            if kind == "sample":
                dump["samples"][int(row["tick"])] = row
            elif kind == "marker":
                dump["markers"].append(row)
            elif kind == "summary":
                dump["summary"] = row
    dumps = defaultdict(list)
    for number in sorted(by_number):
        dump = by_number[number]
        dumps[(dump["frame_tick"], dump["steamid"])].append(dump)
    return dumps, missing


def window(dump):
    if not dump["samples"]:
        return None, None
    newest = max(dump["samples"])
    return newest - HISTORY_TICKS + 1, newest


class Fields:
    """Compares the fields of two dumps. Speeds (and what's worked out from them) within `tolerance` u/s count as the
    same; 0: bit for bit. The game decodes the networked velocity about a millionth larger than the parser the history
    file comes from (docs/history.md). Keeps the largest speed difference it saw. left_out: fields not compared."""

    def __init__(self, tolerance, left_out=frozenset()):
        self.tolerance = tolerance
        self.left_out = left_out
        self.largest_speed_difference = 0.0

    def compared(self, names):
        return [name for name in names if name not in self.left_out]

    def same(self, field, a, b):
        if field in FLOAT_FIELDS:
            if float_bits(a) == float_bits(b):
                return True
            difference = abs(float(a) - float(b))
            if field != "fraction":
                self.largest_speed_difference = max(self.largest_speed_difference, difference)
            return difference <= (self.tolerance / 100 if field == "fraction" else self.tolerance)
        return a == b

    def same_markers(self, a, b):
        """Markers in tick order, each with the same tick, verdict and (within the tolerance) speed."""
        a = sorted(a, key=lambda m: (int(m["tick"]), m["verdict"], float(m["speed"])))
        b = sorted(b, key=lambda m: (int(m["tick"]), m["verdict"], float(m["speed"])))
        return len(a) == len(b) and all(marker_key(x) == marker_key(y) and self.same("speed", x["speed"], y["speed"])
                                        for x, y in zip(a, b))


def marker_key(row):
    return int(row["tick"]), row["verdict"]


def compare_dump(watched, rebuilt, fields, shift):
    """One frame's dumps. shift: rebuilt tick = watched tick + shift (--shift: at 4x the game shows each state a demo
    tick later than at 1x)."""
    result = {"frame_tick": watched["frame_tick"], "steamid": watched["steamid"], "reason": rebuilt["reason"],
              "ticks": 0, "identical": 0, "missing": 0, "extra": 0, "fields": Counter(), "differences": [],
              "markers": 0, "markers_identical": True, "summary_identical": True, "newest": None}
    first, last = window(watched)
    if first is None:
        return result
    result["newest"] = last
    _, rebuilt_last = window(rebuilt)
    for tick in range(first, last + 1):
        w = watched["samples"].get(tick)
        r = rebuilt["samples"].get(tick + shift)
        if w is None and r is None:
            continue
        if w is None:
            result["extra"] += 1
            continue
        result["ticks"] += 1
        if r is None:
            result["missing"] += 1
            continue
        differing = [field for field in fields.compared(SAMPLE_FIELDS) if not fields.same(field, w[field], r[field])]
        if differing:
            result["fields"].update(differing)
            result["differences"].append({"tick": tick, "fields": {f: (w[f], r[f]) for f in differing}})
        else:
            result["identical"] += 1
    if rebuilt_last != last + shift:
        result["newest_differs"] = (last, rebuilt_last)

    in_window = lambda rows, s: [{**m, "tick": str(int(m["tick"]) - s)} for m in rows
                                 if first <= int(m["tick"]) - s <= last]
    w_markers, r_markers = in_window(watched["markers"], 0), in_window(rebuilt["markers"], shift)
    result["markers"] = len(w_markers)
    result["markers_identical"] = fields.same_markers(w_markers, r_markers)
    if not result["markers_identical"]:
        w_keys = {(int(m["tick"]), m["verdict"], m["speed"]) for m in w_markers}
        r_keys = {(int(m["tick"]), m["verdict"], m["speed"]) for m in r_markers}
        result["marker_difference"] = {"watched only": sorted(w_keys - r_keys)[:10],
                                       "rebuilt only": sorted(r_keys - w_keys)[:10]}

    w_summary, r_summary = watched["summary"], rebuilt["summary"]
    if (w_summary is None) != (r_summary is None):
        result["summary_identical"] = False
        result["summary_difference"] = {"watched": w_summary is not None, "rebuilt": r_summary is not None}
    elif w_summary is not None:
        r_summary = {**r_summary, "tick": str(int(r_summary["tick"]) - shift)}
        differing = [f for f in fields.compared(SUMMARY_FIELDS) if not fields.same(f, w_summary[f], r_summary[f])]
        result["summary_identical"] = not differing
        if differing:
            result["summary_difference"] = {f: (w_summary[f], r_summary[f]) for f in differing}
    result["summary"] = None if w_summary is None else {f: w_summary.get(f) for f in SUMMARY_FIELDS}
    return result


def load_reference(path, steamids, first, last):
    """{steamid: {tick: row}} from tools/reference's CSV, for the ticks the dumps hold."""
    rows = defaultdict(dict)
    with open(path, newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            tick = int(row["tick"])
            if first <= tick <= last and row["steamid"] in steamids:
                rows[row["steamid"]][tick] = row
    return rows


def find_offset(dumps, reference):
    """Reference tick = demo tick + offset, matching the most moving speeds within REFERENCE_STEP."""
    moving = [(d["steamid"], t, float(s["speed"])) for d in dumps for t, s in d["samples"].items()
              if s["drawn"] == "1" and float(s["speed"]) > 5]
    best = None
    for offset in range(-MAX_OFFSET, MAX_OFFSET + 1):
        hits = 0
        for player, tick, speed in moving:
            ref = reference[player].get(tick + offset)
            hits += ref is not None and abs(float(ref["speed"]) - speed) <= REFERENCE_STEP
        if best is None or hits > best[1]:
            best = (offset, hits)
    return best[0]


def reference_value(ref, field):
    """The sample field as the reference has it: speed, keys, or ground state (1 on the ground, 0 in the air)."""
    if ref is None:
        return None
    if field == "speed":
        return f"{float(ref['speed']):.3f}"
    if field == "buttons":
        return ref["buttons"]
    if field == "on_ground":
        return "0" if ref["airborne"] == "1" else "1"
    return None


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="+")
    parser.add_argument("--self", dest="is_self", action="store_true")
    parser.add_argument("--restores", action="store_true",
                        help="only the frames the graph was rebuilt on: after them the game plays on live, and right "
                             "after a seek it drops frames, so the ticks it shows then differ from a smooth watch")
    parser.add_argument("--speed-tolerance", type=float, default=0.0,
                        help="u/s within which speeds count as the same (default 0: bit for bit)")
    parser.add_argument("--shift", type=int, default=0,
                        help="the rebuilt run's ticks are the watched run's plus this (4x against 1x: 1)")
    parser.add_argument("--reference")
    parser.add_argument("--json")
    args = parser.parse_args(argv)
    shift = args.shift

    if args.is_self:
        rebuilt_path = args.files[0]
        dumps, left_out = load_dumps(rebuilt_path)
        pairs = [(key, runs[0], runs[-1]) for key, runs in sorted(dumps.items()) if len(runs) > 1]
        if args.restores:
            pairs = [(key, runs[0], next(d for d in runs if d["reason"] == "restore"))
                     for key, runs in sorted(dumps.items())
                     if len(runs) > 1 and runs[0]["reason"] != "restore" and any(d["reason"] == "restore" for d in runs)]
        title = f"{rebuilt_path}, first dump of each frame against its last"
        rebuilt_dumps = [runs[-1] for runs in dumps.values()]
        only_rebuilt = []
    else:
        (watched, watched_lacks), (rebuilt, rebuilt_lacks) = load_dumps(args.files[0]), load_dumps(args.files[1])
        left_out = watched_lacks | rebuilt_lacks
        moved = lambda key: (key[0] + shift, key[1])
        pairs = [(key, watched[key][0], rebuilt[moved(key)][-1]) for key in sorted(watched) if moved(key) in rebuilt]
        if args.restores:
            pairs = [(key, watched[key][0], next(d for d in rebuilt[moved(key)] if d["reason"] == "restore"))
                     for key in sorted(watched)
                     if moved(key) in rebuilt and any(d["reason"] == "restore" for d in rebuilt[moved(key)])]
        title = f"{args.files[1]} against {args.files[0]}"
        rebuilt_dumps = [runs[-1] for runs in rebuilt.values()]
        only_rebuilt = sorted(key for key in rebuilt if (key[0] - shift, key[1]) not in watched)
    fields = Fields(args.speed_tolerance, left_out)
    results = [compare_dump(w, r, fields, shift) for _, w, r in pairs]
    if args.restores:
        rebuilt_dumps = [r for _, _, r in pairs] + [runs[-1] for key, runs in (rebuilt.items() if not args.is_self else [])
                                                     if key in only_rebuilt and runs[-1]["reason"] == "restore"]

    reference = None
    offset = None
    if args.reference:
        ticks = [t for d in rebuilt_dumps for t in d["samples"]]
        reference = load_reference(args.reference, {d["steamid"] for d in rebuilt_dumps}, min(ticks) - 20,
                                   max(ticks) + 20)
        offset = find_offset(rebuilt_dumps, reference)

    totals = Counter()
    passed = True
    explained = Counter()
    print(f"{title}: {len(results)} frames")
    if left_out:
        print(f"not compared: {', '.join(sorted(left_out))} (an older dump has no such column)")
    print(f"{'frame':>7} {'how':8} {'ticks':>5} {'same':>5} {'differ':>6} {'missing':>7} {'extra':>5}  markers  last burst")
    for r in results:
        differ = len(r["differences"])
        ok = differ == 0 and r["missing"] == 0 and r["markers_identical"] and r["summary_identical"]
        passed = passed and ok
        burst = "none" if r["summary"] is None else f"{r['summary']['verdict']} at {r['summary']['tick']}"
        print(f"{r['frame_tick']:>7} {r['reason']:8} {r['ticks']:>5} {r['identical']:>5} {differ:>6} {r['missing']:>7} "
              f"{r['extra']:>5}  {r['markers']:>3} {'same' if r['markers_identical'] else 'DIFFER'}   "
              f"{burst}, {'same' if r['summary_identical'] else 'DIFFERS'}")
        for d in r["differences"]:
            line = f"          tick {d['tick']}:"
            if reference is not None and set(d["fields"]) <= {"fraction", "has_zone", "accuracy"}:
                # The weapon's max speed and limit: the active weapon the reference has around the tick.
                weapons = [(reference[r["steamid"]].get(d["tick"] + shift + offset + k) or {}).get("weapon_def", "?")
                           for k in range(-2, 3)]
                is_switch = len(set(weapons)) > 1
                verdict = "within 2 ticks of a weapon switch" if is_switch else "no weapon switch near"
                explained[verdict] += 1
                print(f"{line} {', '.join(f'{k} watched {w} rebuilt {b}' for k, (w, b) in d['fields'].items())} "
                      f"(reference weapon, ticks -2..+2: {' '.join(weapons)}): {verdict}")
                continue
            for field, (w, b) in d["fields"].items():
                line += f" {field} watched {w} rebuilt {b}"
                if reference is not None:
                    refs = [reference_value(reference[r["steamid"]].get(d["tick"] + shift + offset + k), field)
                            for k in (-1, 0, 1)]
                    if refs[1] is not None:
                        line += f" (reference: tick before {refs[0]}, tick {refs[1]}, tick after {refs[2]})"
                        rebuilt_right = refs[1] == b or (field == "speed" and
                                                         abs(float(refs[1]) - float(b)) < REFERENCE_STEP)
                        watched_right = refs[1] == w or (field == "speed" and
                                                         abs(float(refs[1]) - float(w)) < REFERENCE_STEP)
                        neighbour = w in (refs[0], refs[2])
                        verdict = ("rebuilt has the demo's value, watched the next or previous tick's"
                                   if rebuilt_right and not watched_right and neighbour else
                                   "rebuilt has the demo's value" if rebuilt_right and not watched_right else
                                   "watched has the demo's value" if watched_right and not rebuilt_right else
                                   "neither")
                        explained[verdict] += 1
                        line += f": {verdict}"
            print(line)
        if "newest_differs" in r:
            print(f"          newest tick: watched {r['newest_differs'][0]}, rebuilt {r['newest_differs'][1]}")
        if not r["markers_identical"]:
            print(f"          markers: {r['marker_difference']}")
        if not r["summary_identical"]:
            print(f"          last burst: {r.get('summary_difference')}")
        totals["frames"] += 1
        totals["frames identical"] += ok
        totals["ticks"] += r["ticks"]
        totals["identical"] += r["identical"]
        totals["different"] += differ
        totals["missing"] += r["missing"]
        totals["extra"] += r["extra"]
        totals["markers"] += r["markers"]
        totals["frames with markers identical"] += r["markers_identical"]
        totals["frames with last burst identical"] += r["summary_identical"]
        for field, count in r["fields"].items():
            totals[f"different {field}"] += count
    print(f"total: {totals['frames identical']} of {totals['frames']} frames identical in everything; "
          f"{totals['identical']} of {totals['ticks']} graph ticks bit for bit ({totals['different']} differ, "
          f"{totals['missing']} missing, {totals['extra']} more in the rebuilt graph); shot markers identical on "
          f"{totals['frames with markers identical']} frames, last burst on {totals['frames with last burst identical']}")
    print(f"  speeds: largest difference {fields.largest_speed_difference:.7f} u/s"
          + (f" (counted as the same within {fields.tolerance} u/s)" if fields.tolerance else " (bit for bit asked)"))
    fields = {k[len('different '):]: v for k, v in totals.items() if k.startswith("different ")}
    if fields:
        print(f"  differing fields: {fields}")
    if explained:
        print(f"  each difference against the reference parser: {dict(explained)}")
    if only_rebuilt:
        print(f"{len(only_rebuilt)} frames only the rebuilt run logged (no watched graph to compare): "
              + ", ".join(f"{t} ({p})" for t, p in only_rebuilt[:20]))

    reference_summary = None
    if reference is not None:
        per_player = defaultdict(lambda: [0, 0, 0.0])
        for dump in rebuilt_dumps:
            for tick, sample in dump["samples"].items():
                ref = reference[dump["steamid"]].get(tick + offset)
                if sample["drawn"] != "1" or ref is None or ref["alive"] != "1":
                    continue
                delta = abs(float(ref["speed"]) - float(sample["speed"]))
                stats = per_player[dump["steamid"]]
                stats[0] += 1
                stats[1] += delta <= REFERENCE_STEP
                stats[2] = max(stats[2], delta)
        reference_summary = {"offset": offset, "players": {p: {"ticks": s[0], "within": s[1], "max_delta": s[2]}
                                                           for p, s in per_player.items()},
                             "differences": dict(explained)}
        print(f"rebuilt graphs' speeds against the reference parser, at demo tick {offset:+d}:")
        for player, (count, within, worst) in sorted(per_player.items()):
            print(f"  {player}: {within} of {count} drawn samples within {REFERENCE_STEP} u/s (largest difference "
                  f"{worst:.4f})")

    if args.json:
        with open(args.json, "w", encoding="utf-8", newline="\n") as f:
            json.dump({"passed": passed, "totals": dict(totals), "frames": [
                {**{k: v for k, v in r.items() if k != "fields"}, "fields": dict(r["fields"])} for r in results],
                "only_rebuilt": [list(k) for k in only_rebuilt], "reference": reference_summary}, f, indent=1,
                default=str)
    if not results:
        print("nothing to compare: no frame both logged")
        return 1
    print("IDENTICAL" if passed else "NOT IDENTICAL")
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
