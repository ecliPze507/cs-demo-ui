#!/usr/bin/env python3
"""Builds the shot report: reads the demos a manifest lists with tools/shotreport (Go), then combines their tables
into summary CSVs and one HTML page of charts.

  python -I tools/shot_report.py path/to/manifest.json [--jobs 3] [--rebuild]

The manifest is JSON; relative paths in it resolve against the manifest's folder:

  {
    "title": "Can you run & gun in CS2?",
    "out": "../reports/video1",
    "groups": [
      {"label": "FACEIT 2700", "demos": ["../demos/shadow_1/faceit*.dem"]},
      {"label": "Pro (HLTV)", "demos": ["../demos/hltv_furia_navi/*.dem"]}
    ],
    "players": [
      {"label": "Me", "steamids": ["76561198000000000"]}
    ]
  }

"groups" are the skill levels the charts compare: every player in a group's demos counts for it. "players" (optional)
adds rows for named players across all demos they appear in, and highlights them in the player table.

Output, in "out": tables/<group>/<demo>.* (the Go tool's per-demo tables, rebuilt only when a demo or the tool
changes), first_shots.csv and duels.csv (every group's rows in one file, with a group column), summary_rows.csv and
summary_players.csv (the numbers behind the charts, per weapon filter), and report.html.

Only the standard library is used. docs/shot-report.md explains every number.
"""

import argparse
import csv
import glob
import json
import os
import re
import statistics
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import third_party  # noqa: E402  (the pinned Go toolchain)

ROOT = Path(__file__).resolve().parent.parent
GO_SOURCE = ROOT / "tools" / "shotreport"
GO_BINARY = ROOT / "out" / "shotreport" / ("shotreport.exe" if os.name == "nt" else "shotreport")
TEMPLATE = Path(__file__).resolve().parent / "shot_report_template.html"

# Weapon filters, in the order the page offers them, by the Go tool's categories. Rifles first: they're what the AD-AD
# debate is about.
FILTERS = [
    ("rifle", "Rifles", {"rifle"}),
    ("all", "All guns", {"rifle", "pistol", "smg", "sniper", "shotgun", "machinegun"}),
    ("pistol", "Pistols", {"pistol"}),
    ("smg", "SMGs", {"smg"}),
    ("sniper", "Snipers", {"sniper"}),
]

# Where a shot sits, and the page's name for it: accurate (the game's record shows no movement term), recovering (no
# movement term, but a fresh landing, re-draw or scope penalty still on the gun: not accurate), or over the line by
# speed. Shots the record can't judge (a landing tick without matchmaking's Extra, a demo without records) fall back on
# speed: at the limit (within 0.05 u/s of the line, where the demo can't show the side: the HUD's AT LIMIT) or
# borderline (the line was crossed during the shot's tick). The keys are the Go tool's verdicts and speed bands.
STATES = {
    "accurate": "Under the line",
    "recovering": "Under, still recovering",
    "at_limit": "At the limit",
    "borderline": "Borderline",
    "to_walk": "Over, up to walking speed",
    "fast": "Over, faster",
    "full": "Over, full speed",
    "in_air": "In the air",
}
OVER = {"to_walk", "fast", "full", "in_air"}
# Left out of the accuracy share: the shots the demo can't call.
UNCALLED = {"at_limit", "borderline"}
# The Go tool's words for a shot the game's record judged (verdict_source) and a demo with those records (the meta's
# shot_source).
RECORD_SOURCE = "fb"
RECORD_SHOTS = "fire_bullets"

# "How early": milliseconds until the player got under the line, for clear over-the-line shots.
EARLY_BINS = [(16, "1 tick"), (32, "2 ticks"), (47, "3 ticks"), (94, "4-6 ticks"), (188, "7-12 ticks"),
              (500, "13-32 ticks")]
EARLY_LABELS = [label for _, label in EARLY_BINS] + ["kept moving"]

# How long the enemy had been on the crosshair before the shot (on_target_ms), and how fast the second player fired
# back (response_ms).
ON_TARGET_BINS = [(0, "flick"), (47, "16-47 ms"), (125, "48-125 ms"), (250, "126-250 ms"), (500, "251-500 ms"),
                  (None, "over 500 ms")]
RESPONSE_BINS = [(125, "up to 125 ms"), (250, "126-250 ms"), (500, "251-500 ms"), (1000, "0.5-1 s"),
                 (None, "over 1 s")]


def shot_state(verdict, borderline, band, source):
    """The STATES entry for a shot (or a duel's first shot), None without a verdict. source is verdict_source: a shot
    the game's record judged ("fb") isn't borderline, since the record settles the side."""
    if not verdict:
        return None
    if verdict == "at_limit":
        return "at_limit"
    if verdict == "recovering":
        return "recovering"
    if borderline == "1" and source != RECORD_SOURCE:
        return "borderline"
    if verdict == "accurate":
        return "accurate"
    if verdict == "in_air":
        return "in_air"
    return band if band in OVER else "fast"


def row_state(row, prefix=""):
    """shot_state of a shots.csv row, or with prefix "a_first_" / "b_first_" of a side's first shot in a duels.csv
    row."""
    return shot_state(row[prefix + "verdict"], row[prefix + "borderline"], row[prefix + "band"],
                      row[prefix + "verdict_source"])


def state_class(state):
    """A state as the duel openers group them: every state over the line is "over"."""
    return "over" if state in OVER else state


STATE_CLASSES = list(dict.fromkeys(state_class(s) for s in STATES))


def bin_label(value, bins):
    for limit, label in bins:
        if limit is None or value <= limit + 0.05:
            return label
    return bins[-1][1]


def share(part, whole):
    return round(part / whole, 4) if whole else None


def early_label(row, prefix=""):
    """EARLY_LABELS entry for an over-the-line shot, None when the timing isn't known (died or round ended)."""
    if row.get(prefix + "kept_moving") == "1":
        return "kept moving"
    value = row.get(prefix + "ms_too_early", "")
    return bin_label(float(value), EARLY_BINS) if value else None


class Tally:
    """Counts over one row of the report (a group, or a named player) for one weapon filter."""

    def __init__(self):
        self.states = dict.fromkeys(STATES, 0)
        self.hits = dict.fromkeys(STATES, 0)
        # Shots whose hit punch (aim punch from being shot) moved the bullet past the gun's spread cone, by state.
        self.punched = dict.fromkeys(STATES, 0)
        self.early = dict.fromkeys(EARLY_LABELS, 0)
        self.early_ms = []
        self.early_unknown = 0
        # Duel openers: {state class: [won, decided]}
        self.open = {c: [0, 0] for c in STATE_CLASSES}
        self.trade = {"moving_first": [0, 0], "accurate_first": [0, 0]}
        self.on_target = {label: [0, 0] for _, label in ON_TARGET_BINS}
        self.response = {label: [0, 0] for _, label in RESPONSE_BINS}
        self.duels = 0
        self.duels_won = 0
        self.duels_opened = 0

    def add_burst(self, row):
        state = row_state(row)
        if state is None:
            return
        self.states[state] += 1
        if row["hit"] == "1":
            self.hits[state] += 1
        if row.get("punched") == "1":
            self.punched[state] += 1
        if state in OVER:
            label = early_label(row)
            if label is None:
                self.early_unknown += 1
            else:
                self.early[label] += 1
                if label != "kept moving":
                    self.early_ms.append(float(row["ms_too_early"]))

    def add_first_shot(self, duel, side):
        """One side's first shot of a duel: on-target and response timing against its accuracy."""
        state = row_state(duel, side + "_first_")
        if state is None:
            return
        accurate = state == "accurate"
        if duel[side + "_on_target_ms"]:
            cell = self.on_target[bin_label(float(duel[side + "_on_target_ms"]), ON_TARGET_BINS)]
            cell[0] += accurate
            cell[1] += 1
        if side == "b" and duel["b_response_ms"]:
            cell = self.response[bin_label(float(duel["b_response_ms"]), RESPONSE_BINS)]
            cell[0] += accurate
            cell[1] += 1

    def add_opener(self, duel):
        """The duel's first shot (player a) against who won."""
        state = row_state(duel, "a_first_")
        if state is None or duel["winner"] not in ("a", "b"):
            return
        cell = self.open[state_class(state)]
        cell[0] += duel["winner"] == "a"
        cell[1] += 1

        other = row_state(duel, "b_first_")
        if state in OVER and other == "accurate":
            self.trade["moving_first"][0] += duel["winner"] == "b"
            self.trade["moving_first"][1] += 1
        elif state == "accurate" and other in OVER:
            self.trade["accurate_first"][0] += duel["winner"] == "a"
            self.trade["accurate_first"][1] += 1

    def summary(self):
        bursts = sum(self.states.values())
        over = sum(self.states[s] for s in OVER)
        called = bursts - sum(self.states[s] for s in UNCALLED)
        known_early = sum(self.early.values())

        def rate(cell):
            return {"value": share(cell[0], cell[1]), "n": cell[1]}

        return {
            "bursts": bursts,
            "states": {s: {"n": self.states[s], "share": share(self.states[s], bursts)} for s in STATES},
            "over_share": share(over, bursts),
            "at_limit_share": share(self.states["at_limit"], bursts),
            "borderline_share": share(self.states["borderline"], bursts),
            "recovering_share": share(self.states["recovering"], bursts),
            # First-shot accuracy: accurate among the shots the demo can call (recovering counts against it).
            "accuracy": {"value": share(self.states["accurate"], called), "n": called},
            "punched": {"n": self.punched["accurate"], "of": self.states["accurate"],
                        "share": share(self.punched["accurate"], self.states["accurate"])},
            "hit_rate": {
                "accurate": rate([self.hits["accurate"], self.states["accurate"]]),
                "recovering": rate([self.hits["recovering"], self.states["recovering"]]),
                "at_limit": rate([self.hits["at_limit"], self.states["at_limit"]]),
                "borderline": rate([self.hits["borderline"], self.states["borderline"]]),
                "over": rate([sum(self.hits[s] for s in OVER), over]),
            },
            "early": {label: {"n": self.early[label], "share": share(self.early[label], known_early)}
                      for label in EARLY_LABELS},
            "early_known": known_early,
            "early_unknown": self.early_unknown,
            "early_median_ms": round(statistics.median(self.early_ms), 1) if self.early_ms else None,
            "open_win": {k: rate(v) for k, v in self.open.items()},
            "trade": {k: rate(v) for k, v in self.trade.items()},
            "on_target": {k: rate(v) for k, v in self.on_target.items()},
            "response": {k: rate(v) for k, v in self.response.items()},
            "duels": self.duels,
            "duels_won": self.duels_won,
            "duels_opened": self.duels_opened,
        }


def tally_rows(bursts, duels, categories, keep_burst, keep_side):
    """One Tally from the bursts and duels that keep_burst(row) / keep_side(duel, side) select."""
    t = Tally()
    for row in bursts:
        if row["category"] in categories and keep_burst(row):
            t.add_burst(row)
    for duel in duels:
        sides = [side for side in ("a", "b") if keep_side(duel, side)]
        if sides:
            t.duels += 1
        for side in sides:
            t.duels_won += duel["winner"] == side
            t.duels_opened += side == "a"
            if duel[side + "_first_category"] in categories:
                t.add_first_shot(duel, side)
        # The opener counts for the row that holds player a, by a's weapon.
        if "a" in sides and duel["a_first_category"] in categories:
            t.add_opener(duel)
    return t


def aggregate(bursts, duels, groups, players):
    """Every number the page shows: {filter key: {"rows": [...], "players": [...]}}.

    bursts: first shots of bursts inside duels; duels: duel rows; both with a "group" key. groups: group labels in
    order. players: [{"label", "steamids"}]."""
    result = {}
    for key, _, categories in FILTERS:
        rows = []
        for group in groups:
            t = tally_rows(bursts, duels, categories, lambda r, g=group: r["group"] == g,
                           lambda d, s, g=group: d["group"] == g)
            rows.append({"label": group, "kind": "group", **t.summary()})
        for player in players:
            ids = set(player["steamids"])
            t = tally_rows(bursts, duels, categories, lambda r, ids=ids: r["steamid"] in ids,
                           lambda d, s, ids=ids: d[s + "_steamid"] in ids)
            rows.append({"label": player["label"], "kind": "player", **t.summary()})

        people = {}
        for row in bursts:
            people.setdefault((row["group"], row["steamid"]), row["name"])
        for duel in duels:
            for side in ("a", "b"):
                people.setdefault((duel["group"], duel[side + "_steamid"]), duel[side + "_name"])
        focus = {sid: p["label"] for p in players for sid in p["steamids"]}
        player_rows = []
        for (group, steamid), name in sorted(people.items()):
            t = tally_rows(bursts, duels, categories,
                           lambda r, g=group, s=steamid: r["group"] == g and r["steamid"] == s,
                           lambda d, side, g=group, s=steamid: d["group"] == g and d[side + "_steamid"] == s)
            summary = t.summary()
            player_rows.append({
                "group": group, "steamid": steamid, "name": name, "focus": focus.get(steamid, ""),
                "bursts": summary["bursts"],
                "accurate": summary["states"]["accurate"]["share"],
                "recovering": summary["recovering_share"],
                "at_limit": summary["at_limit_share"],
                "borderline": summary["borderline_share"],
                "over": summary["over_share"],
                "in_air": summary["states"]["in_air"]["share"],
                "early_median_ms": summary["early_median_ms"],
                "hit_accurate": summary["hit_rate"]["accurate"]["value"],
                "hit_over": summary["hit_rate"]["over"]["value"],
                "duels": summary["duels"],
                "duel_win": share(summary["duels_won"], summary["duels"]),
                "opened": share(summary["duels_opened"], summary["duels"]),
            })
        result[key] = {"rows": rows, "players": player_rows}
    return result


# --- reading the demos -------------------------------------------------------------------------------------------


def slug(text):
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-") or "group"


def load_manifest(path):
    path = Path(path).resolve()
    manifest = json.loads(path.read_text(encoding="utf-8"))
    base = path.parent

    def resolve(p):
        return Path(p) if Path(p).is_absolute() else base / p

    groups = []
    for g in manifest["groups"]:
        demos = []
        for pattern in g["demos"]:
            matches = sorted(glob.glob(str(resolve(pattern))))
            if not matches:
                raise SystemExit(f"{g['label']}: no demo matches {pattern}")
            demos.extend(Path(m) for m in matches)
        groups.append({"label": g["label"], "slug": slug(g["label"]), "demos": demos})
    if len({g["slug"] for g in groups}) != len(groups):
        raise SystemExit("two groups have the same name once reduced to a folder name")
    return {
        "title": manifest.get("title", "Shot report"),
        "out": resolve(manifest.get("out", "shot-report")),
        "groups": groups,
        "players": [{"label": p["label"], "steamids": [str(s) for s in p["steamids"]]}
                    for p in manifest.get("players", [])],
    }


def build_tool():
    """Builds tools/shotreport when its binary is missing or older than a source file, with the pinned Go, as
    tools/build.ps1 does."""
    sources = list(GO_SOURCE.glob("*.go")) + [GO_SOURCE / "go.mod", GO_SOURCE / "go.sum"]
    if GO_BINARY.exists() and GO_BINARY.stat().st_mtime >= max(s.stat().st_mtime for s in sources):
        return
    print(f"Building {GO_BINARY}", flush=True)
    GO_BINARY.parent.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, GOTOOLCHAIN=third_party.GO_TOOLCHAIN, GOFLAGS="-mod=readonly")
    subprocess.run(["go", "build", "-o", str(GO_BINARY), "."], cwd=GO_SOURCE, env=env, check=True)


def format_version():
    """The table format the Go tool writes (its formatVersion)."""
    for path in sorted(GO_SOURCE.glob("*.go")):
        match = re.search(r"\bformatVersion\s*=\s*(\d+)", path.read_text(encoding="utf-8"))
        if match and not path.name.endswith("_test.go"):
            return int(match.group(1))
    raise SystemExit(f"no formatVersion in {GO_SOURCE}")


def stale(demo, folder, version):
    """Whether the demo's tables are missing, older than the demo or the tool, or from another format version."""
    meta = folder / (demo.stem + ".meta.json")
    if not meta.exists():
        return True
    if meta.stat().st_mtime < max(demo.stat().st_mtime, GO_BINARY.stat().st_mtime):
        return True
    try:
        return json.loads(meta.read_text(encoding="utf-8")).get("format_version") != version
    except (OSError, ValueError):
        return True


def ensure_tables(groups, out, jobs, rebuild):
    version = format_version()
    for g in groups:
        folder = out / "tables" / g["slug"]
        folder.mkdir(parents=True, exist_ok=True)
        todo = [d for d in g["demos"] if rebuild or stale(d, folder, version)]
        if not todo:
            continue
        print(f"{g['label']}: reading {len(todo)} demo(s)", flush=True)
        subprocess.run([str(GO_BINARY), "-out", str(folder), "-jobs", str(jobs)] + [str(d) for d in todo], check=True)


def read_csv(path):
    with open(path, encoding="utf-8", newline="") as f:
        return list(csv.DictReader(f))


def load_tables(groups, out):
    """(bursts, duels, metas): first shots of bursts inside duels, every duel, and each demo's meta.json."""
    bursts, duels, metas = [], [], []
    for g in groups:
        folder = out / "tables" / g["slug"]
        for demo in g["demos"]:
            for row in read_csv(folder / (demo.stem + ".shots.csv")):
                if row["burst_shot"] == "1" and row["duel"]:
                    row["group"] = g["label"]
                    bursts.append(row)
            for row in read_csv(folder / (demo.stem + ".duels.csv")):
                row["group"] = g["label"]
                duels.append(row)
            meta = json.loads((folder / (demo.stem + ".meta.json")).read_text(encoding="utf-8"))
            meta["group"] = g["label"]
            metas.append(meta)
    return bursts, duels, metas


def write_rows(path, rows, columns=None):
    columns = columns or (list(rows[0].keys()) if rows else [])
    with open(path, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=columns, extrasaction="ignore", lineterminator="\n")
        w.writeheader()
        w.writerows(rows)


def flat_summary(stats):
    """summary_rows.csv: one line per filter and row, the main numbers."""
    lines = []
    for key, label, _ in FILTERS:
        for row in stats[key]["rows"]:
            line = {"weapons": label, "row": row["label"], "kind": row["kind"], "first_shots": row["bursts"],
                    "accuracy": row["accuracy"]["value"], "over_the_line": row["over_share"],
                    "recovering": row["recovering_share"], "at_limit": row["at_limit_share"],
                    "borderline": row["borderline_share"], "punched_of_accurate": row["punched"]["share"],
                    "early_median_ms": row["early_median_ms"]}
            for state in STATES:
                line["share_" + state] = row["states"][state]["share"]
            for state, cell in row["hit_rate"].items():
                line[f"hit_rate_{state}"] = cell["value"]
            for state, cell in row["open_win"].items():
                line[f"opener_win_{state}"] = cell["value"]
                line[f"opener_n_{state}"] = cell["n"]
            for label_, cell in row["early"].items():
                line["early_" + label_] = cell["share"]
            lines.append(line)
    return lines


def render(template, payload):
    data = json.dumps(payload, separators=(",", ":"), ensure_ascii=False)
    # The JSON sits in a <script type="application/json">: keep "</" from closing it.
    data = data.replace("</", "<\\/")
    title = payload["title"].replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
    return template.replace("{{TITLE}}", title).replace("{{DATA}}", data)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("manifest")
    parser.add_argument("--jobs", type=int, default=3, help="demos read at once (default 3)")
    parser.add_argument("--rebuild", action="store_true", help="read every demo again")
    args = parser.parse_args(argv)

    manifest = load_manifest(args.manifest)
    out = manifest["out"]
    out.mkdir(parents=True, exist_ok=True)
    build_tool()
    ensure_tables(manifest["groups"], out, args.jobs, args.rebuild)

    bursts, duels, metas = load_tables(manifest["groups"], out)
    labels = [g["label"] for g in manifest["groups"]]
    stats = aggregate(bursts, duels, labels, manifest["players"])

    write_rows(out / "first_shots.csv", bursts)
    write_rows(out / "duels.csv", duels)
    write_rows(out / "summary_rows.csv", flat_summary(stats))
    write_rows(out / "summary_players.csv",
               [dict(weapons=label, **p) for key, label, _ in FILTERS for p in stats[key]["players"]])

    walk = [m["diagnostics"]["walk_speed_peak_percent"] for m in metas
            if m["diagnostics"]["walk_speed_peak_tick_count"]]
    payload = {
        "title": manifest["title"],
        "generated": datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M UTC"),
        "filters": [{"key": k, "label": label} for k, label, _ in FILTERS],
        "states": list(STATES.items()),
        "earlyLabels": EARLY_LABELS,
        "onTargetLabels": [label for _, label in ON_TARGET_BINS],
        "responseLabels": [label for _, label in RESPONSE_BINS],
        "groups": [{"label": g["label"], "demos": len(g["demos"]),
                    "maps": sorted({m["map"] for m in metas if m["group"] == g["label"]})}
                   for g in manifest["groups"]],
        "players": [p["label"] for p in manifest["players"]],
        "stats": stats,
        "facts": {
            "demos": len(metas),
            "rounds": sum(m["rounds"] for m in metas),
            "shots": sum(m["shots"] for m in metas),
            "duels": sum(m["duels"] for m in metas),
            # Demos without the game's per-shot records, judged by speed alone.
            "speed_only_demos": sum(m["shot_source"] != RECORD_SHOTS for m in metas),
            "walk_speed_percent": statistics.median(walk) if walk else None,
            "weapon_data": metas[0]["weapon_data"] if metas else "",
        },
    }
    (out / "report.html").write_text(render(TEMPLATE.read_text(encoding="utf-8"), payload), encoding="utf-8",
                                     newline="\n")
    print(f"{len(metas)} demos, {len(bursts)} first shots in duels, {len(duels)} duels -> {out / 'report.html'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
