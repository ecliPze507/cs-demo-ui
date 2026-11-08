"""Checks the panel on the player's clock (hud_player_clock.h) against the demo, from an in-game run with TrueView and
a history file (tools/validate.ps1 -GameArgs +cl_demo_predict,2 -HistoryFile ... -DrawnLog).

  following   rows where the panel follows the history file (panel_tick set), of the rows alive and playing
  lead        the panel's tick is the player's: panel_tick = player_tick less the steady lead of the tick shown over
              the demo tick, but where the file has the life over first: then the life's last tick until the death
              shows. That tick (the player's, or the life's last) is the one the checks below read.
  values      the panel's speed, keys, ground state and TAGGED's modifier ("slowed") are the reference's on that tick,
              lined up as the live columns line up with the reference (the offset at which the live speed matches it
              best)
  picture     that tick against the tick of the player's predicted position at the frame's start (hud-drawn.csv, by
              position on the reference's path): equal, or one past it where TrueView drew a tick behind
  bursts      the shot row's burst starts on a reference shot of the player (shots.csv's FireBullets records)
  glide       in slow motion (hud-frames.csv), the drawn speed glides on the panel's own ticks

With --off, a run of the same segment with TrueView off (cl_demo_predict 0), the same against the game's own readings,
no demo parser in the loop:
  off values  the panel's speed, keys, ground state and slowdown = what the game read for that tick
              without TrueView, where the readings are the server's snapshot
  off bursts  the shot row's bursts and verdicts = those without TrueView, over the same ticks
  off picture the drawn position's tick, by position on the TrueView-off run's path

Usage: check_player_clock.py reference.csv run-ticks.csv [run.drawn.csv [shots.csv [run.frames.csv]]] [--off off.csv]
"""
import collections
import csv
import math
import sys


def load_reference(path):
    ref = {}
    with open(path, newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            ref[(r["steamid"], int(r["tick"]))] = r
    return ref


def speed_of(r):
    return math.hypot(float(r["vx"]), float(r["vy"]))


def best_offset(pairs, ref, tolerance=0.01):
    """The d for which speed matches ref at tick + d most often, over (steamid, tick, speed) moving pairs."""
    counts = collections.Counter()
    total = 0
    for steamid, tick, speed in pairs:
        if speed < 5:
            continue
        total += 1
        for d in range(-12, 13):
            r = ref.get((steamid, tick + d))
            if r is not None and abs(speed_of(r) - speed) <= tolerance:
                counts[d] += 1
    if not counts:
        return None, 0, total
    d, n = counts.most_common(1)[0]
    return d, n, total


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    off_path = None
    if "--off" in sys.argv:
        i = sys.argv.index("--off")
        off_path = sys.argv[i + 1]
        del sys.argv[i:i + 2]
    ref = load_reference(sys.argv[1])
    with open(sys.argv[2], newline="", encoding="utf-8", errors="replace") as f:
        all_rows = list(csv.DictReader(f))
    # Each playing row's pass over its tick: 0, or more where a seek back played the tick again.
    seen = collections.Counter()
    for r in all_rows:
        r["pass"] = 0
        if r["paused"] == "0" and r["skipping"] == "0":
            key = (r["steamid"], r["demo_tick"])
            r["pass"] = seen[key]
            seen[key] += 1
    rows = [r for r in all_rows
            if r["paused"] == "0" and r["skipping"] == "0" and r["alive"] == "1" and r["keys_tick"] not in ("", "-1")]
    # Each death's first dead demo tick and the life's last alive one (a tick without a frame has no row), per player,
    # for the hold on a life's last tick.
    deaths = collections.defaultdict(list)
    before = {}
    for r in all_rows:
        if r["paused"] != "0" or r["skipping"] != "0":
            continue
        last = before.get(r["steamid"])
        if last is not None and last["alive"] == "1" and r["alive"] == "0":
            deaths[r["steamid"]].append((int(r["demo_tick"]), int(last["demo_tick"])))
        before[r["steamid"]] = r
    if not rows or "panel_tick" not in rows[0]:
        print("no rows with the player clock's columns")
        return 1
    following = [r for r in rows if r["panel_tick"] not in ("", "-1")]
    print(f"following   {len(following)} of {len(rows)} rows ({100 * len(following) / len(rows):.1f}%)")
    if not following:
        return 1

    live_d, live_n, live_total = best_offset(
        ((r["steamid"], int(r["demo_tick"]), float(r["speed"])) for r in rows if r["speed"] != ""), ref)
    print(f"live        speed matches the reference at demo tick {live_d:+d} on {live_n} of {live_total} moving rows")

    # The panel's numbering is the demo tick's: the player's tick less the steady lead of the tick shown over it.
    steady = collections.Counter(int(r["keys_tick"]) - int(r["demo_tick"]) for r in rows).most_common(1)[0][0]
    # The tick the panel should show, in that numbering ("shown"): the player's, or the life's last where it holds it.
    # Above 1x the tick on screen can trail the demo tick by one more on some frames; the plugin's lead and file offset
    # then move together, so the file tick shown stays the player's while the panel's own number moves by one.
    leads = collections.Counter()
    off = held = 0
    for r in following:
        leads[int(r["player_tick"]) - int(r["keys_tick"])] += 1
        r["shown"] = int(r["player_tick"]) - steady
        if int(r["panel_tick"]) == r["shown"]:
            continue
        # The file has the death before the picture shows it: the panel holds the life's last tick until then.
        panel, demo = int(r["panel_tick"]), int(r["demo_tick"])
        death = next((d for d in deaths[r["steamid"]] if d[0] > demo), None)
        if death is not None and panel == death[1] and death[0] - demo <= 32:
            held += 1
            r["shown"] = panel
        else:
            off += 1
    print(f"lead        panel tick = player tick - {steady} on {len(following) - off - held} of {len(following)} rows, "
          f"held on the life's last tick before the death shows on {held}, numbered otherwise {off}; "
          f"player tick less the tick shown " + ", ".join(f"{k:+d}: {n}" for k, n in sorted(leads.items())))

    checks = collections.Counter()
    misses = collections.defaultdict(list)
    for r in following:
        at = ref.get((r["steamid"], r["shown"] + live_d))
        if at is None:
            checks["no reference"] += 1
            continue
        moving = speed_of(at) >= 5
        speed_ok = abs(speed_of(at) - float(r["panel_speed"])) <= 0.01
        keys_ok = int(r["panel_buttons"] or 0) == int(at["buttons"] or 0)
        ground = 0 if at["airborne"] == "1" else 1
        ground_ok = r["panel_on_ground"] == "-1" or int(r["panel_on_ground"]) == ground
        # TAGGED's modifier, while it's under 1 on either side, as compare_reference.py's "slowed" (within 0.0002).
        checked = [("speed", speed_ok), ("keys", keys_ok), ("ground", ground_ok)]
        if r.get("panel_modifier") not in (None, "") and at.get("velocity_modifier") not in (None, ""):
            shown, real = float(r["panel_modifier"]), float(at["velocity_modifier"])
            if shown < 1 or real < 1:
                checked.append(("slowed", abs(shown - real) <= 0.0002))
        for name, ok in checked:
            checks[f"{name} ok" if ok else f"{name} off"] += 1
            if not ok and len(misses[name]) < 5:
                misses[name].append(f"{r['demo_tick']}->{r['shown']}")
        if moving:
            checks["moving speed ok" if speed_ok else "moving speed off"] += 1
    for name in ("speed", "moving speed", "keys", "ground", "slowed"):
        good, bad = checks[f"{name} ok"], checks[f"{name} off"]
        if good + bad:
            print(f"values      {name}: {good} of {good + bad}" + (f", off at {' '.join(misses[name])}" if bad and
                                                                    name in misses else ""))
    if checks["no reference"]:
        print(f"values      {checks['no reference']} rows without a reference tick")

    if len(sys.argv) > 3:
        check_picture(ref, following, sys.argv[3], live_d)
    if len(sys.argv) > 4:
        check_bursts(following, sys.argv[4], live_d)
    if len(sys.argv) > 5:
        check_glide(sys.argv[5])
    if off_path:
        check_off(following, off_path, sys.argv[3] if len(sys.argv) > 3 else None)
    return 0


def check_off(following, off_path, drawn_path):
    """The panel's values on its tick against the TrueView-off run's readings of that demo tick, and the picture's tick
    by position on that run's path."""
    off = {}
    with open(off_path, newline="", encoding="utf-8", errors="replace") as f:
        for r in csv.DictReader(f):
            if (r["paused"] == "0" and r["skipping"] == "0" and r["alive"] == "1" and
                    r["keys_tick"] not in ("", "-1")):
                off.setdefault((r["steamid"], int(r["demo_tick"])), r)
    checks = collections.Counter()
    misses = collections.defaultdict(list)
    for r in following:
        p = r["shown"]
        o = off.get((r["steamid"], p))
        if o is None:
            checks["missing"] += 1
            continue
        tests = [("speed", abs(float(o["speed"]) - float(r["panel_speed"])) <= 0.01)]
        if o["buttons_valid"] == "1":
            tests.append(("keys", int(o["buttons"] or 0) == int(r["panel_buttons"] or 0)))
        if o["on_ground"] in ("0", "1") and r["panel_on_ground"] in ("0", "1"):
            tests.append(("ground", o["on_ground"] == r["panel_on_ground"]))
        if o["velocity_modifier"] not in ("", "-1") and r.get("panel_modifier") not in (None, ""):
            shown, real = float(r["panel_modifier"]), float(o["velocity_modifier"])
            if shown < 1 or real < 1:
                tests.append(("slowed", abs(shown - real) <= 0.0002))
        for name, ok in tests:
            checks[(name, ok)] += 1
            if not ok and len(misses[name]) < 5:
                misses[name].append(f"{r['demo_tick']}->{p}")
    print(f"off values  {len(following) - checks['missing']} rows on ticks the TrueView-off run has")
    for name in ("speed", "keys", "ground", "slowed"):
        good, bad = checks[(name, True)], checks[(name, False)]
        if good + bad:
            print(f"off values  {name}: {good} of {good + bad}" + (f", off at {' '.join(misses[name])}" if bad else ""))

    ticks = {(r["steamid"], r["shown"]) for r in following}
    on_bursts = {(r["steamid"], int(r["panel_burst_tick"])): r["panel_burst_verdict"] for r in following
                 if r["panel_burst_tick"] not in ("", "-1")}
    off_bursts = {(k[0], int(o["burst_tick"])): o["burst_verdict"] for k, o in off.items()
                  if k in ticks and o["burst_tick"] not in ("", "-1")}
    both = set(on_bursts) & set(off_bursts)
    same = sum(on_bursts[k] == off_bursts[k] for k in both)
    print(f"off bursts  {len(on_bursts)} with TrueView, {len(off_bursts)} without; {len(both)} in both, {same} with the "
          f"same verdict")

    if not drawn_path:
        return
    path = collections.defaultdict(dict)
    for (steamid, tick), o in off.items():
        path[steamid][tick] = (float(o["x"]), float(o["y"]))
    passes = drawn_passes(drawn_path)
    pictured = collections.Counter()
    for r in following:
        d = frame_of(passes, r)
        if d is None:
            continue
        p = r["shown"]
        o = off.get((r["steamid"], p))
        if o is None or float(o["speed"]) < 50:
            continue
        x, y = float(d["start_x"]), float(d["start_y"])
        hit = [k for k in range(-12, 13) if (q := path[r["steamid"]].get(p + k)) and abs(q[0] - x) < .01 and
               abs(q[1] - y) < .01]
        pictured[-hit[0] if len(hit) == 1 else "unmatched"] += 1
    total = sum(pictured.values())
    if total:
        print(f"off picture {total} moving rows, panel tick less the drawn position's: " +
              ", ".join(f"{k}: {100 * n / total:.1f}%" for k, n in pictured.most_common(6)))


def check_glide(frames_path):
    """Slow motion: within one of the panel's ticks the fraction only grows, and the next tick comes once it is near
    the end, so the drawn speed carries on rather than stepping back."""
    with open(frames_path, newline="", encoding="utf-8", errors="replace") as f:
        rows = [r for r in csv.DictReader(f) if r["paused"] == "0" and r.get("panel_tick") not in (None, "", "-1")]
    within = steps = late = 0
    for a, b in zip(rows, rows[1:]):
        if a["steamid"] != b["steamid"]:
            continue
        ta, tb = int(a["panel_tick"]), int(b["panel_tick"])
        if tb == ta:
            within += float(b["panel_fraction"]) < float(a["panel_fraction"]) - 1e-6
        elif tb == ta + 1:
            steps += 1
            late += float(a["panel_fraction"]) >= 0.75
    print(f"glide       {len(rows)} slow-motion frames following: the fraction fell within a tick {within} times; "
          f"{late} of {steps} steps to the next tick came at 0.75 or later")


def check_bursts(following, shots_path, live_d):
    """The shot row's burst starts on a tick the reference has a shot of the player on (FireBullets records)."""
    shots = set()
    with open(shots_path, newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            if r["source"] == "fire_bullets":
                shots.add((r["steamid"], int(r["tick"])))
    bursts = {(r["steamid"], int(r["panel_burst_tick"])) for r in following if r["panel_burst_tick"] not in ("", "-1")}
    on_shot = sum((steamid, tick + live_d) in shots for steamid, tick in bursts)
    print(f"bursts      {on_shot} of {len(bursts)} shot-row bursts start on a reference shot of the player")


def drawn_passes(drawn_path):
    """(steamid, tick) -> the first frame of each pass over the tick with a predicted position. A tick played again
    after a seek back is another pass."""
    passes = collections.defaultdict(list)
    last_frame = {}
    with open(drawn_path, newline="", encoding="utf-8", errors="replace") as f:
        for r in csv.DictReader(f):
            if r["paused"] != "0" or r["skipping"] != "0":
                continue
            key, frame = (r["steamid"], int(r["demo_tick"])), int(r["frame"])
            if key not in last_frame or frame - last_frame[key] > 30:
                passes[key].append(None)
            last_frame[key] = frame
            if passes[key][-1] is None and r["start_shown_tick"] not in ("", "-1"):
                passes[key][-1] = r
    return passes


def frame_of(passes, row):
    """The drawn frame for a run row: the first of the row's own pass over its tick."""
    frames = passes.get((row["steamid"], int(row["demo_tick"])), [])
    return frames[row["pass"]] if row["pass"] < len(frames) else None


def check_picture(ref, following, drawn_path, live_d):
    """The predicted position's tick at the frame's start, on the reference's path, against the panel's."""
    passes = drawn_passes(drawn_path)
    pictured = collections.Counter()
    for row in following:
        d = frame_of(passes, row)
        if d is None:
            continue
        panel_ref = row["shown"] + live_d
        here = ref.get((row["steamid"], panel_ref))
        if here is None or speed_of(here) < 50:
            continue
        x, y = float(d["start_x"]), float(d["start_y"])
        hit = [k for k in range(-12, 13)
               if (p := ref.get((row["steamid"], panel_ref + k))) and abs(float(p["x"]) - x) < .01
               and abs(float(p["y"]) - y) < .01]
        pictured[hit[0] if len(hit) == 1 else "unmatched"] += 1
    total = sum(pictured.values())
    if total:
        print(f"picture     {total} moving rows, panel tick less the predicted position's: " +
              ", ".join(f"{-k if isinstance(k, int) else k}: {100 * n / total:.1f}%" for k, n in pictured.most_common(6)))


if __name__ == "__main__":
    sys.exit(main())
