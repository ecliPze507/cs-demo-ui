#!/usr/bin/env python3
"""Generates the weapon speed table from CS2's game data, twice from the same rows:
plugin/cs2-server-plugin/hud_weapon_speeds.generated.h for the HUD and tools/shotreport/weapons_generated.go for the
shot report, so both use the same accuracy thresholds.

Inputs (from SteamDatabase/GameTracking-CS2, pinned to a commit):
  game/csgo/pak01_dir/scripts/weapons.vdata         max speed per weapon class, [unscoped, scoped]
  game/csgo/pak01_dir/scripts/items/items_game.txt  item definition index -> weapon class

Usage:
  python -I tools/gen_weapon_speeds.py --commit <GameTracking-CS2 sha>        # downloads both files
  python -I tools/gen_weapon_speeds.py --vdata weapons.vdata --items-game items_game.txt --commit <sha>

Only the standard library is used, and the inputs are parsed as text, never executed.
"""

import argparse
import re
import sys
import urllib.request
from pathlib import Path

RAW_URL = "https://raw.githubusercontent.com/SteamDatabase/GameTracking-CS2/{commit}/{path}"
VDATA_PATH = "game/csgo/pak01_dir/scripts/weapons.vdata"
ITEMS_GAME_PATH = "game/csgo/pak01_dir/scripts/items/items_game.txt"
ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "plugin" / "cs2-server-plugin" / "hud_weapon_speeds.generated.h"
GO_OUTPUT = ROOT / "tools" / "shotreport" / "weapons_generated.go"

# m_WeaponType -> HudWeaponCategory in the header. The HUD shows the accuracy threshold only for gun categories.
CATEGORIES = {
    "WEAPONTYPE_PISTOL": "Pistol",
    "WEAPONTYPE_SUBMACHINEGUN": "Smg",
    "WEAPONTYPE_RIFLE": "Rifle",
    "WEAPONTYPE_SNIPER_RIFLE": "Sniper",
    "WEAPONTYPE_SHOTGUN": "Shotgun",
    "WEAPONTYPE_MACHINEGUN": "MachineGun",
    "WEAPONTYPE_KNIFE": "Knife",
    "WEAPONTYPE_GRENADE": "Grenade",
    "WEAPONTYPE_C4": "C4",
    "WEAPONTYPE_TASER": "Taser",
}

ENTRY_RE = re.compile(r"^\t([A-Za-z0-9_]+) =\s*$")
KEY_RE = re.compile(r"^\t\t([A-Za-z0-9_]+) = (.*?)\s*$")
PAIR_RE = re.compile(r"^\[\s*([0-9.]+)\s*,\s*([0-9.]+)\s*\]$")


def fetch(commit: str, path: str) -> str:
    url = RAW_URL.format(commit=commit, path=path)
    with urllib.request.urlopen(url, timeout=60) as response:
        return response.read().decode("utf-8")


def parse_vdata(text: str) -> dict:
    """Top-level entries of weapons.vdata with the few keys we need, read at their own nesting level only."""
    entries = {}
    current = None
    for line in text.splitlines():
        match = ENTRY_RE.match(line)
        if match:
            current = entries.setdefault(match.group(1), {})
            continue
        if line.startswith("\t}"):
            current = None
            continue
        if current is None:
            continue
        match = KEY_RE.match(line)
        if not match:
            continue
        key, value = match.groups()
        if key in ("_base", "_class", "m_WeaponType", "m_szName"):
            current[key] = value.strip('"')
        elif key == "m_flMaxSpeed":
            pair = PAIR_RE.match(value)
            if pair:
                current[key] = (float(pair.group(1)), float(pair.group(2)))
    return entries


def resolve(entries: dict, name: str, key: str):
    """Looks a key up through the _base chain."""
    seen = set()
    while name in entries and name not in seen:
        seen.add(name)
        entry = entries[name]
        if key in entry:
            return entry[key]
        name = entry.get("_base")
    return None


def parse_item_names(text: str) -> dict:
    """Item definition index -> item class name, from the "items" section of items_game.txt."""
    names = {}
    in_items = False
    current = None
    for line in text.splitlines():
        if not in_items:
            if line.rstrip() == '\t"items"':
                in_items = True
            continue
        if line.startswith("\t}"):
            break
        match = re.match(r'^\t\t"(\d+)"\s*$', line)
        if match:
            current = int(match.group(1))
            continue
        match = re.match(r'^\t\t\t"name"\s+"([^"]+)"', line)
        if match and current is not None:
            names[current] = match.group(1)
    return names


def format_float(value: float) -> str:
    text = f"{value:.1f}" if value == int(value) else repr(value)
    return text + "f"


def weapon_rows(vdata_text: str, items_game_text: str) -> list:
    """(item definition index, class name, unscoped max speed, scoped max speed, category), sorted by index."""
    entries = parse_vdata(vdata_text)
    item_names = parse_item_names(items_game_text)

    rows = []
    for def_index in sorted(item_names):
        name = item_names[def_index]
        if name not in entries or not (name.startswith("weapon_") or name.startswith("melee")):
            continue
        speeds = resolve(entries, name, "m_flMaxSpeed")
        weapon_type = resolve(entries, name, "m_WeaponType")
        if speeds is None or weapon_type is None:
            continue
        category = CATEGORIES.get(weapon_type, "Other")
        rows.append((def_index, name, speeds[0], speeds[1], category))

    if len(rows) < 30:
        raise SystemExit(f"Only {len(rows)} weapons found, the input format probably changed")
    return rows


def generate(vdata_text: str, items_game_text: str, commit: str) -> str:
    rows = weapon_rows(vdata_text, items_game_text)
    lines = [
        "// Generated by tools/gen_weapon_speeds.py - do not edit.",
        f"// Source: SteamDatabase/GameTracking-CS2 @ {commit}",
        "//   game/csgo/pak01_dir/scripts/weapons.vdata (m_flMaxSpeed, m_WeaponType)",
        "//   game/csgo/pak01_dir/scripts/items/items_game.txt (item definition indices)",
        "#pragma once",
        "",
        '#include "hud_weapon_types.h"',
        "",
        f'constexpr const char* kHudWeaponDataSource = "GameTracking-CS2@{commit[:12]}";',
        "",
        "// Sorted by item definition index.",
        "constexpr HudWeaponSpeed kHudWeaponSpeeds[] = {",
    ]
    for def_index, name, unscoped, scoped, category in rows:
        lines.append(
            f'    {{{def_index}, "{name}", {format_float(unscoped)}, {format_float(scoped)}, HudWeaponCategory::{category}}},'
        )
    lines.append("};")
    lines.append("")
    return "\n".join(lines)


def format_go_float(value: float) -> str:
    return f"{value:.1f}" if value == int(value) else repr(value)


def generate_go(vdata_text: str, items_game_text: str, commit: str) -> str:
    """The same table for tools/shotreport, gofmt-formatted."""
    rows = weapon_rows(vdata_text, items_game_text)
    lines = [
        "// Code generated by tools/gen_weapon_speeds.py; DO NOT EDIT.",
        f"// Source: SteamDatabase/GameTracking-CS2 @ {commit}",
        "//   game/csgo/pak01_dir/scripts/weapons.vdata (m_flMaxSpeed, m_WeaponType)",
        "//   game/csgo/pak01_dir/scripts/items/items_game.txt (item definition indices)",
        "",
        "package main",
        "",
        f'const weaponDataSource = "GameTracking-CS2@{commit[:12]}"',
        "",
        "// weaponSpeeds is sorted by item definition index.",
        "var weaponSpeeds = []weaponSpeed{",
    ]
    for def_index, name, unscoped, scoped, category in rows:
        go_category = "category" + category
        lines.append(
            f'\t{{{def_index}, "{name}", {format_go_float(unscoped)}, {format_go_float(scoped)}, {go_category}}},'
        )
    lines.append("}")
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--commit", required=True, help="GameTracking-CS2 commit the data comes from")
    parser.add_argument("--vdata", type=Path, help="local weapons.vdata (downloaded when omitted)")
    parser.add_argument("--items-game", type=Path, help="local items_game.txt (downloaded when omitted)")
    parser.add_argument("--output", type=Path, default=OUTPUT)
    parser.add_argument("--go-output", type=Path, default=GO_OUTPUT)
    args = parser.parse_args()

    vdata_text = args.vdata.read_text(encoding="utf-8") if args.vdata else fetch(args.commit, VDATA_PATH)
    items_text = (
        args.items_game.read_text(encoding="utf-8") if args.items_game else fetch(args.commit, ITEMS_GAME_PATH)
    )
    header = generate(vdata_text, items_text, args.commit)
    args.output.write_text(header, encoding="utf-8", newline="\n")
    print(f"Wrote {args.output} ({header.count('HudWeaponCategory::')} weapons)")
    go_table = generate_go(vdata_text, items_text, args.commit)
    args.go_output.parent.mkdir(parents=True, exist_ok=True)
    args.go_output.write_text(go_table, encoding="utf-8", newline="\n")
    print(f"Wrote {args.go_output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
