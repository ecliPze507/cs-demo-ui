"""Can the panel's lead under TrueView be worked out without the pawn's simulation time?

Panorama has the demo tick, pause and speed; a history file could carry each tick's latency (measurement-spec
item 19). This scores rules built from only those against what the plugin's panel showed, from an existing run's
hud-ticks.csv (columns demo_tick, timescale, panel_tick, latency_ticks; `tools/testbench.ps1 -Csv` with TrueView on
and a history file). No game run is needed for logs that have the columns.

    python -I spikes/panorama/lead_rule.py hud-ticks.csv [commands.csv]

With the reference's commands CSV (`tools/reference -usercmds`) the latency is looked up per tick, as a file
would give it, and the "solve" rule is scored too. Without, the row's own latency_ticks stands in.
"""

import collections
import csv
import math
import sys

SEARCH = 32


def rows_of(path):
    with open(path, newline="", encoding="utf-8", errors="replace") as f:
        rows = list(csv.DictReader(f))
    need = {"demo_tick", "timescale", "panel_tick", "latency_ticks"}
    if rows and not need <= set(rows[0]):
        raise SystemExit(f"missing columns: {sorted(need - set(rows[0]))}")
    out = []
    for r in rows:
        if r["paused"] != "0" or r.get("skipping", "0") != "0" or r["panel_tick"] in ("", "-1"):
            continue
        if r["latency_ticks"] == "":
            continue
        out.append({"steamid": r["steamid"], "demo": int(r["demo_tick"]), "panel": int(r["panel_tick"]),
                    "latency": float(r["latency_ticks"]), "timescale": round(float(r["timescale"]), 3)})
    return out


def latency_table(path):
    """{(steamid, demo tick): latency in ticks} from `tools/reference -usercmds`. A command is filed on the tick the
    server ran it; the server's count is moved onto the demo's by the commonest difference (an assumption to check
    against the plugin's `keys_tick`)."""
    with open(path, newline="", encoding="utf-8") as f:
        rows = [r for r in csv.DictReader(f) if r["prediction_offset_x256"] != ""]
    if not rows:
        return {}
    shift = collections.Counter(int(r["tick"]) - int(r["server_tick_executed"]) for r in rows).most_common(1)[0][0]
    return {(r["steamid"], int(r["server_tick_executed"]) + shift): int(r["prediction_offset_x256"]) / 256
            for r in rows}


def rounders():
    return {"floor": math.floor, "round": lambda x: math.floor(x + 0.5), "ceil": math.ceil}


def solve(table, steamid, demo, constant):
    """The newest tick whose command was made by the client time on screen: T - latency(T) <= demo + constant."""
    best = None
    for tick in range(demo - SEARCH, demo + SEARCH + 1):
        latency = table.get((steamid, tick))
        if latency is not None and tick - latency <= demo + constant:
            best = tick
    return best


def best_constant(rows, predict, constants):
    """-> (exact, within one, constant) for the constant with the most exact rows."""
    scores = []
    for c in constants:
        exact = near = 0
        for r in rows:
            p = predict(r, c)
            if p is None:
                continue
            exact += p == r["panel"]
            near += abs(p - r["panel"]) <= 1
        scores.append((exact, near, c))
    return max(scores)


def score(rows, table=None):
    """-> {timescale: [(rule name, exact, within one, constant, rows)]}, best rule first."""
    by_speed = collections.defaultdict(list)
    for r in rows:
        by_speed[r["timescale"]].append(r)
    result = {}
    for speed, group in sorted(by_speed.items()):
        rules = [("constant lead", lambda r, c: r["demo"] + c, range(-4, 13))]
        for name, fn in rounders().items():
            rules.append((f"demo tick + {name}(latency) + c", lambda r, c, fn=fn: r["demo"] + fn(r["latency"]) + c,
                          range(-6, 7)))
        if table:
            for half in range(-12, 13):
                rules.append((f"solve, c = {half / 2:+.1f}",
                              lambda r, c, h=half / 2: solve(table, r["steamid"], r["demo"], h), [0]))
        lines = []
        for name, predict, constants in rules:
            exact, near, c = best_constant(group, predict, constants)
            lines.append((name, exact, near, c, len(group)))
        result[speed] = sorted(lines, key=lambda line: -line[1])
    return result


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    rows = rows_of(argv[1])
    if not rows:
        print("no rows where the panel followed the player's clock with a latency")
        return 1
    table = latency_table(argv[2]) if len(argv) > 2 else None
    for speed, lines in score(rows, table).items():
        print(f"timescale {speed}: {lines[0][4]} rows")
        for name, exact, near, c, total in lines[:6]:
            print(f"  {100 * exact / total:5.1f}% exact, {100 * near / total:5.1f}% within a tick  {name}"
                  + ("" if name.startswith("solve") else f"  (c = {c:+d})"))
    print("The plugin's own panel tick is the drawn position's on 92.4% of moving rows at 1x (finding 55): "
          "a rule at or above that is as good as the simulation time.")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
