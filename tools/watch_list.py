#!/usr/bin/env python3
"""Turns the shot report's duels into a watch list the HUD plugin plays: for each chosen duel, jump to a few seconds
before it, spectate the player, slow down around their first shot, then go on to the next duel.

  python -I tools/watch_list.py ../reports/video1.json --player Me --first over --result lost

The manifest is the shot report's (tools/shot_report.py, which this runs first if its tables are missing). --player is
a name from the manifest's "players" or a Steam ID. Filters on that player's duels:

  --first over|accurate|at_limit|borderline|any   their first shot of the duel (default any)
  --result won|lost|any                  who got the kill (default any; "won"/"lost" drop duels without a kill)
  --opened yes|no|any                    whether they fired first (default any)
  --weapons rifle|pistol|smg|sniper|...  their first shot's weapon category (default any)
  --demo NAME                            only these demos (file names without .dem; repeatable)

Output, in <out>/watch/<name>/: each demo with a chosen duel as a hard link to the original (a copy where a link
can't be made), the <demo>.dem.json playback file the plugin reads next to it (CS Demo Manager's sequence format,
sequences.cpp), list.csv (the duels in playing order, for an edit list) and README.txt. Drag a demo from that folder
onto hud-launcher.exe. The original demos never get a .json next to them, so watching them normally isn't affected.

Ticks are the server's (the shot report's). The demo's own tick count runs a few ticks ahead of them; the lead-in
before each duel covers that.

Only the standard library is used.
"""

import argparse
import csv
import json
import os
import re
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import shot_report  # noqa: E402

# Slow motion starts this long before the player's first shot of the duel and ends this long after it.
SLOW_LEAD_SECONDS = 0.4
SLOW_TAIL_SECONDS = 0.25

# Order of actions on one tick: leave slow motion before jumping, spectate after landing.
ORDER = {"reset": 0, "goto": 1, "spec_mode": 2, "spec_player": 3, "slow": 4, "pause": 5, "unslow": 6, "end": 7}


def build_actions(clips, tick_rate, before=3.0, after=2.0, slowmo=0.25, pause=False):
    """The playback actions for clips, [{"tick", "cmd"}] in playing order.

    clips: [{"start", "end", "shot", "slot"}], server ticks: the duel's first and last tick, the tick to slow down
    around, and whom to spectate. Clips whose windows overlap play through without a jump; slow-motion stretches that
    overlap merge, so one clip's return to normal speed never cuts into the next one's.
    """
    lead, tail = round(before * tick_rate), round(after * tick_rate)
    slow_lead, slow_tail = round(SLOW_LEAD_SECONDS * tick_rate), round(SLOW_TAIL_SECONDS * tick_rate)
    actions = []
    windows = []  # [first tick, last tick] of each stretch played without a jump
    slow = []
    previous = None
    for clip in sorted(clips, key=lambda c: c["start"]):
        w0, w1 = max(1, clip["start"] - lead), clip["end"] + tail
        if windows and w0 <= windows[-1][1]:
            windows[-1][1] = max(windows[-1][1], w1)
            # Play on; switch to this clip's player once the previous duel is over.
            spec_tick = max(w0, previous["end"])
        else:
            windows.append([w0, w1])
            spec_tick = w0
        if previous is None or previous["slot"] != clip["slot"] or spec_tick == w0:
            actions.append((spec_tick, ORDER["spec_mode"], "spec_mode 1"))
            actions.append((spec_tick, ORDER["spec_player"], f"spec_player {clip['slot']}"))
        if slowmo and slowmo != 1:
            a, b = max(w0, clip["shot"] - slow_lead), clip["shot"] + slow_tail
            if slow and a <= slow[-1][1]:
                slow[-1][1] = max(slow[-1][1], b)
            else:
                slow.append([a, b])
        if pause:
            actions.append((clip["shot"] + 1, ORDER["pause"], "demo_pause"))
        previous = clip

    for a, b in slow:
        actions.append((a, ORDER["slow"], f"demo_timescale {slowmo:g}"))
        actions.append((b, ORDER["unslow"], "demo_timescale 1"))
    for k, (w0, _) in enumerate(windows):
        jump_from = 1 if k == 0 else windows[k - 1][1]
        if k > 0:
            actions.append((jump_from, ORDER["reset"], "demo_timescale 1"))
        actions.append((jump_from, ORDER["goto"], f"demo_gototick {w0}"))
    if windows:
        actions.append((windows[-1][1], ORDER["reset"], "demo_timescale 1"))
        actions.append((windows[-1][1], ORDER["end"], "demo_pause"))

    actions.sort(key=lambda a: (a[0], a[1]))
    return [{"tick": tick, "cmd": cmd} for tick, _, cmd in actions]


def side_of(duel, steamids):
    if duel["a_steamid"] in steamids:
        return "a"
    if duel["b_steamid"] in steamids:
        return "b"
    return None


def state_class(state):
    if state is None:
        return None
    return "over" if state in shot_report.OVER else state


def select(duels, steamids, first="any", result="any", opened="any", weapons="any", demos=None):
    """The duels of the player matching the filters, each with "side" (theirs) set."""
    chosen = []
    for duel in duels:
        side = side_of(duel, steamids)
        if side is None or (demos and duel["demo"] not in demos):
            continue
        p = side + "_first_"
        state = state_class(shot_report.shot_state(duel[p + "verdict"], duel[p + "borderline"], duel[p + "band"]))
        if first != "any" and state != first:
            continue
        if weapons != "any" and duel[p + "category"] != weapons:
            continue
        if opened != "any" and (side == "a") != (opened == "yes"):
            continue
        won = duel["winner"] == side
        lost = duel["winner"] not in ("", side)
        if (result == "won" and not won) or (result == "lost" and not lost):
            continue
        chosen.append(dict(duel, side=side))
    return chosen


def clip_for(duel, pov):
    """The clip of a selected duel: spectate the player (or the opponent), slow down around the player's first shot
    (or the duel's first when they didn't fire)."""
    mine, theirs = duel["side"], "b" if duel["side"] == "a" else "a"
    shot = duel[mine + "_first_shot_tick"] or duel["a_first_shot_tick"]
    watched = mine if pov == "player" else theirs
    return {"start": int(duel["start_tick"]), "end": int(duel["end_tick"]), "shot": int(shot),
            "slot": int(duel[watched + "_slot"])}


def link_demo(source, target):
    """A hard link to the demo (no extra disk space), else a copy. Returns how it was made."""
    if target.exists():
        if target.stat().st_size == source.stat().st_size:
            return "kept"
        target.unlink()
    try:
        os.link(source, target)
        return "linked"
    except OSError:
        shutil.copy2(source, target)
        return "copied"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("manifest")
    parser.add_argument("--player", required=True, help="a name from the manifest's players, or a Steam ID")
    parser.add_argument("--first", choices=["over", "accurate", "at_limit", "borderline", "in_air", "any"], default="any")
    parser.add_argument("--result", choices=["won", "lost", "any"], default="any")
    parser.add_argument("--opened", choices=["yes", "no", "any"], default="any")
    parser.add_argument("--weapons", default="any", help="rifle, pistol, smg, sniper, shotgun, machinegun or any")
    parser.add_argument("--demo", action="append", help="only this demo (file name without .dem); repeatable")
    parser.add_argument("--pov", choices=["player", "opponent"], default="player", help="whom to spectate")
    parser.add_argument("--before", type=float, default=3.0, help="seconds before each duel (default 3)")
    parser.add_argument("--after", type=float, default=2.0, help="seconds after it (default 2)")
    parser.add_argument("--slowmo", type=float, default=0.25, help="speed around the shot, 1 for none (default 0.25)")
    parser.add_argument("--pause", action="store_true", help="pause right after the player's first shot")
    parser.add_argument("--name", help="folder name under <out>/watch (default from the filters)")
    args = parser.parse_args(argv)

    manifest = shot_report.load_manifest(args.manifest)
    out = manifest["out"]
    shot_report.build_tool()
    shot_report.ensure_tables(manifest["groups"], out, 3, False)
    _, duels, metas = shot_report.load_tables(manifest["groups"], out)

    named = {p["label"].lower(): p["steamids"] for p in manifest["players"]}
    steamids = set(named.get(args.player.lower(), [args.player]))
    chosen = select(duels, steamids, args.first, args.result, args.opened, args.weapons,
                    set(args.demo) if args.demo else None)
    if not chosen:
        print("No duel matches.")
        return 1

    paths = {d.stem: d for g in manifest["groups"] for d in g["demos"]}
    rates = {Path(m["demo"]).stem: m["tick_rate"] for m in metas}
    name = args.name or re.sub(r"[^a-z0-9]+", "-", "-".join(
        [args.player, args.first, args.result] + ([args.weapons] if args.weapons != "any" else [])).lower()).strip("-")
    folder = out / "watch" / name
    folder.mkdir(parents=True, exist_ok=True)

    by_demo = {}
    for duel in chosen:
        by_demo.setdefault(duel["demo"], []).append(duel)

    listing = []
    for demo, items in sorted(by_demo.items()):
        source = paths[demo]
        how = link_demo(source, folder / source.name)
        items.sort(key=lambda d: int(d["start_tick"]))
        actions = build_actions([clip_for(d, args.pov) for d in items], rates.get(demo, 64), args.before, args.after,
                                args.slowmo, args.pause)
        (folder / (source.name + ".json")).write_text(json.dumps([{"actions": actions}], indent=2) + "\n",
                                                      encoding="utf-8")
        print(f"{demo}: {len(items)} duel(s), demo {how}")
        for d in items:
            side = d["side"]
            other = "b" if side == "a" else "a"
            p = side + "_first_"
            listing.append({
                "demo": demo, "round": d["round"], "start_tick": d["start_tick"], "end_tick": d["end_tick"],
                "player": d[side + "_name"], "opponent": d[other + "_name"],
                "fired_first": "yes" if side == "a" else "no",
                "first_shot": state_class(shot_report.shot_state(d[p + "verdict"], d[p + "borderline"], d[p + "band"]))
                or "didn't fire",
                "weapon": d[p + "weapon"], "ms_too_early": d[p + "ms_too_early"], "kept_moving": d[p + "kept_moving"],
                "result": "won" if d["winner"] == side else ("lost" if d["winner"] else d["ended"]),
                "distance_m": d["distance_m"],
            })
    shot_report.write_rows(folder / "list.csv", listing)
    (folder / "README.txt").write_text(
        f"Watch list: {args.player}, first shot {args.first}, result {args.result}, opened {args.opened}, "
        f"weapons {args.weapons}. {len(chosen)} duel(s), in list.csv.\n\n"
        "Drag a .dem from this folder onto hud-launcher.exe. The plugin follows the .dem.json next to it: it jumps\n"
        f"to {args.before:g} s before each duel, spectates the {args.pov}, plays the first shot at {args.slowmo:g}x"
        + (", pauses after it (resume with the demo controls, Shift+F2)" if args.pause else "")
        + ", and pauses at the end of the last duel.\n"
        "The .dem files here are hard links (or copies) of the originals; deleting this folder doesn't touch them.\n",
        encoding="utf-8")
    print(f"{len(chosen)} duel(s) in {len(by_demo)} demo(s) -> {folder}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
