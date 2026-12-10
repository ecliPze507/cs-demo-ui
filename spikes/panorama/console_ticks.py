"""Reads the panel's lines out of CS2's console log and says what Panorama's nTick did.

    python -I spikes/panorama/console_ticks.py console.log [hud-ticks.csv]

The panel prints one line per new nTick: csdemoui,frame,nTick,ms,timescale,paused,pawn,xuid,file player,speed.
With the plugin's hud-ticks.csv from the same run, it also says whether nTick is the plugin's demo_tick: the
ticks each saw while playing, and the ticks each was paused on.
"""

import collections
import csv
import re
import sys

LINE = re.compile(r"csdemoui,(\d+),(-?\d+),(\d+),([\d.]+),([01]),(-?\d+),(\d*),(-?\d+),([\d.]*)")


def panel_rows(text):
    rows = []
    for m in LINE.finditer(text):
        frame, tick, ms, scale, paused, pawn, xuid, player, speed = m.groups()
        rows.append({"frame": int(frame), "tick": int(tick), "ms": int(ms), "scale": round(float(scale), 3),
                     "paused": paused == "1", "pawn": int(pawn), "xuid": xuid, "player": int(player),
                     "speed": float(speed) if speed else None})
    return rows


def summary(rows):
    """-> {timescale: {"steps": Counter of tick steps, "frames": Counter of frames per tick, "ms": median ms per
    tick}} over runs of unpaused rows, a seek (a step under 0 or over 64) left out."""
    out = {}
    for a, b in zip(rows, rows[1:]):
        if a["paused"] or b["paused"] or a["scale"] != b["scale"]:
            continue
        step = b["tick"] - a["tick"]
        if step <= 0 or step > 64:
            continue
        group = out.setdefault(a["scale"], {"steps": collections.Counter(), "frames": collections.Counter(), "ms": []})
        group["steps"][step] += 1
        group["frames"][b["frame"] - a["frame"]] += 1
        group["ms"].append((b["ms"] - a["ms"]) / step)
    for group in out.values():
        group["ms"] = sorted(group["ms"])[len(group["ms"]) // 2]
    return out


def compare(rows, plugin_rows):
    """-> (ticks both saw playing, only the panel, only the plugin, paused ticks of the panel, of the plugin)"""
    panel = {r["tick"] for r in rows if not r["paused"]}
    plugin = {int(r["demo_tick"]) for r in plugin_rows if r["paused"] == "0" and r.get("skipping", "0") == "0"}
    low, high = max(min(panel), min(plugin)), min(max(panel), max(plugin))
    panel = {t for t in panel if low <= t <= high}
    plugin = {t for t in plugin if low <= t <= high}
    return (len(panel & plugin), len(panel - plugin), len(plugin - panel),
            sorted({r["tick"] for r in rows if r["paused"]}),
            sorted({int(r["demo_tick"]) for r in plugin_rows if r["paused"] == "1"}))


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    sys.stdout.reconfigure(encoding="utf-8")
    with open(argv[1], encoding="utf-8", errors="replace") as f:
        text = f.read()
    for line in re.findall(r"csdemoui(?: probe| error| failed)?:[^\n]*", text):
        print(line)
    rows = panel_rows(text)
    if not rows:
        print("no panel lines: the script didn't run, or $.Msg doesn't reach this log")
        return 1
    print(f"{len(rows)} ticks from {rows[0]['tick']} to {rows[-1]['tick']}, "
          f"{sum(r['player'] >= 0 for r in rows)} with a player from the file, "
          f"{sum(r['speed'] is not None for r in rows)} with a speed")
    for scale, group in sorted(summary(rows).items()):
        steps = ", ".join(f"+{k}: {n}" for k, n in sorted(group["steps"].items()))
        frames = ", ".join(f"{k}: {n}" for k, n in sorted(group["frames"].items())[:6])
        print(f"x{scale}: tick steps {steps}; frames per tick {frames}; {group['ms']:.1f} ms a tick "
              f"(expected {1000 / 64 / scale:.1f})")
    if len(argv) > 2:
        with open(argv[2], newline="", encoding="utf-8", errors="replace") as f:
            plugin_rows = list(csv.DictReader(f))
        both, only_panel, only_plugin, paused_panel, paused_plugin = compare(rows, plugin_rows)
        print(f"playing: {both} ticks seen by both, {only_panel} only by the panel, {only_plugin} only by the plugin")
        print(f"paused on: panel {paused_panel[:20]}, plugin {paused_plugin[:20]}")
        print("nTick is the plugin's demo_tick" if paused_panel == paused_plugin and both > 20 * (only_panel + only_plugin)
              else "nTick is NOT plainly the plugin's demo_tick: compare the lists above")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
