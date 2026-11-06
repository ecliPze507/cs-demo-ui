#!/usr/bin/env python3
"""Generates the weapon table from CS2's game data, twice from the same rows:
plugin/cs2-server-plugin/hud_weapon_speeds.generated.h for the HUD and tools/shotreport/weapons_generated.go for the
shot report, so both use the same accuracy thresholds and burst rule.

Inputs (from SteamDatabase/GameTracking-CS2, pinned to a commit):
  game/csgo/pak01_dir/scripts/weapons.vdata         per weapon class: max speed [unscoped, scoped]; the recovery
                                                    times (standing, crouched, the "final" ones and the bullets
                                                    between which they take over) and the cycle time, for the burst
                                                    rule (plugin/cs2-server-plugin/hud_recovery.h); the inaccuracy
                                                    standing, crouched and added per shot [primary, secondary], for
                                                    the recovered-gun check (hud_game_shot.h); whether the gun
                                                    has a second mode and unzooms after each shot, for Rule F
                                                    without the scope fields
  game/csgo/pak01_dir/scripts/items/items_game.txt  item definition index -> weapon class

Usage:
  python -I tools/gen_weapon_speeds.py --commit <GameTracking-CS2 sha>        # downloads both files
  python -I tools/gen_weapon_speeds.py --vdata weapons.vdata --items-game items_game.txt --commit <sha>

Only the standard library is used, and the inputs are parsed as text, never executed. read_table and read_go_table
read the rows back from the two tables (tools/compare_reference.py, tools/test_rules_in_sync.py).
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
NUMBER_RE = re.compile(r"^-?[0-9]+(\.[0-9]+)?$")
# Read as numbers: one value (kept as a pair of it), or a [primary, secondary] pair.
NUMBER_KEYS = (
    "m_flRecoveryTimeStand",
    "m_flRecoveryTimeStandFinal",
    "m_flRecoveryTimeCrouch",
    "m_flRecoveryTimeCrouchFinal",
    "m_nRecoveryTransitionStartBullet",
    "m_nRecoveryTransitionEndBullet",
    "m_flCycleTime",
)
# [primary, secondary] inaccuracy: the floor the firing penalty falls to standing and crouched, and what a shot adds.
INACCURACY_KEYS = ("m_flInaccuracyStand", "m_flInaccuracyCrouch", "m_flInaccuracyFire")
# true or false: the gun leaves its scope as it fires (the AWP, the SSG 08).
UNZOOMS_KEY = "m_bUnzoomsAfterShot"
# A gun has a second mode with zoom levels, a burst mode, a detachable silencer or the R8's alt fire; without one, its
# m_weaponMode stays 0 (48,850 shots in 17 demos, finding 51).
MODE_KEYS = ("m_nZoomLevels", "m_bHasBurstMode", "m_bIsRevolver", "m_eSilencerType")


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
        if key in ("_base", "_class", "m_WeaponType", "m_szName", UNZOOMS_KEY) or key in MODE_KEYS:
            current[key] = value.strip('"')
        elif key == "m_flMaxSpeed":
            pair = PAIR_RE.match(value)
            if pair:
                current[key] = (float(pair.group(1)), float(pair.group(2)))
        elif key in NUMBER_KEYS or key in INACCURACY_KEYS:
            pair = PAIR_RE.match(value)
            if pair:
                current[key] = (float(pair.group(1)), float(pair.group(2)))
            elif NUMBER_RE.match(value):
                current[key] = (float(value), float(value))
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


def recovery_of(entries: dict, name: str):
    """(stand, stand final, crouch, crouch final, transition start bullet, transition end bullet, primary cycle,
    secondary cycle), or None when a key is missing. A final time of -1 (the prefab's "not set") is the plain one."""
    values = {key: resolve(entries, name, key) for key in NUMBER_KEYS}
    if any(value is None for value in values.values()):
        return None
    stand = values["m_flRecoveryTimeStand"][0]
    crouch = values["m_flRecoveryTimeCrouch"][0]
    stand_final = values["m_flRecoveryTimeStandFinal"][0]
    crouch_final = values["m_flRecoveryTimeCrouchFinal"][0]
    return (
        stand,
        stand if stand_final < 0 else stand_final,
        crouch,
        crouch if crouch_final < 0 else crouch_final,
        int(values["m_nRecoveryTransitionStartBullet"][0]),
        int(values["m_nRecoveryTransitionEndBullet"][0]),
        values["m_flCycleTime"][0],
        values["m_flCycleTime"][1],
    )


def inaccuracy_of(entries: dict, name: str):
    """((stand primary, secondary), (crouch ...), (fire ...)), or None when a key is missing."""
    values = tuple(resolve(entries, name, key) for key in INACCURACY_KEYS)
    return None if any(value is None for value in values) else values


def has_modes(entries: dict, name: str) -> bool:
    zoom, burst, revolver, silencer = (resolve(entries, name, key) for key in MODE_KEYS)
    return (zoom is not None and zoom.isdigit() and int(zoom) > 0) or burst == "true" or revolver == "true" or \
        silencer == "WEAPONSILENCER_DETACHABLE"


def weapon_rows(vdata_text: str, items_game_text: str) -> list:
    """(item definition index, class name, unscoped max speed, scoped max speed, category, recovery, inaccuracy,
    has a second mode, unzooms after a shot), sorted by index. recovery: recovery_of's tuple; inaccuracy:
    inaccuracy_of's."""
    entries = parse_vdata(vdata_text)
    item_names = parse_item_names(items_game_text)

    rows = []
    for def_index in sorted(item_names):
        name = item_names[def_index]
        if name not in entries or not (name.startswith("weapon_") or name.startswith("melee")):
            continue
        speeds = resolve(entries, name, "m_flMaxSpeed")
        weapon_type = resolve(entries, name, "m_WeaponType")
        recovery = recovery_of(entries, name)
        inaccuracy = inaccuracy_of(entries, name)
        if speeds is None or weapon_type is None or recovery is None or inaccuracy is None:
            continue
        category = CATEGORIES.get(weapon_type, "Other")
        unzooms = resolve(entries, name, UNZOOMS_KEY) == "true"
        rows.append(
            (def_index, name, speeds[0], speeds[1], category, recovery, inaccuracy, has_modes(entries, name), unzooms))

    if len(rows) < 30:
        raise SystemExit(f"Only {len(rows)} weapons found, the input format probably changed")
    return rows


def source_lines(commit: str) -> list:
    """Both tables' lines naming the source. The first has the commit in it, as does the kHudWeaponDataSource /
    weaponDataSource line (data_source); the nightly workflow (weapons.yml) compares the header without the lines
    that name GameTracking-CS2."""
    return [
        f"// Source: SteamDatabase/GameTracking-CS2 @ {commit}",
        "//   game/csgo/pak01_dir/scripts/weapons.vdata (m_flMaxSpeed, m_WeaponType, m_flRecoveryTime*,",
        "//   m_nRecoveryTransition*Bullet, m_flCycleTime, m_flInaccuracyStand/Crouch/Fire, m_nZoomLevels,",
        "//   m_bHasBurstMode, m_bIsRevolver, m_eSilencerType, m_bUnzoomsAfterShot)",
        "//   game/csgo/pak01_dir/scripts/items/items_game.txt (item definition indices)",
    ]


def data_source(commit: str) -> str:
    return f"GameTracking-CS2@{commit[:12]}"


def number(value: float) -> str:
    """A value as both tables write it: one decimal when whole, else the shortest text that reads back exactly."""
    return f"{value:.1f}" if value == int(value) else repr(value)


def generate(rows: list, commit: str) -> str:
    """The header for the HUD, from weapon_rows."""

    def f(value):
        return number(value) + "f"

    lines = [
        "// Generated by tools/gen_weapon_speeds.py - do not edit.",
        *source_lines(commit),
        "#pragma once",
        "",
        '#include "hud_weapon_types.h"',
        "",
        f'constexpr const char* kHudWeaponDataSource = "{data_source(commit)}";',
        "",
        "// Sorted by item definition index. Laid out by this script, not clang-format, so the nightly regeneration",
        "// (.github/workflows/weapons.yml) passes the format check.",
        "// clang-format off",
        "constexpr HudWeaponSpeed kHudWeaponSpeeds[] = {",
    ]
    for def_index, name, unscoped, scoped, category, recovery, inaccuracy, modes, unzooms in rows:
        stand, stand_final, crouch, crouch_final, start, end, cycle0, cycle1 = recovery
        pairs = ", ".join(f"{{{f(a)}, {f(b)}}}" for a, b in inaccuracy)
        lines.append(f'    {{{def_index}, "{name}", {f(unscoped)}, {f(scoped)}, HudWeaponCategory::{category},')
        lines.append(f"     {{{f(stand)}, {f(stand_final)}, {f(crouch)}, {f(crouch_final)}, {start}, {end}}},")
        lines.append(f"     {{{f(cycle0)}, {f(cycle1)}}},")
        lines.append(f"     {{{pairs}}}, {str(modes).lower()}, {str(unzooms).lower()}}},")
    lines.append("};")
    lines.append("// clang-format on")
    lines.append("")
    return "\n".join(lines)


def generate_go(rows: list, commit: str) -> str:
    """The same table for tools/shotreport, gofmt-formatted."""
    n = number
    lines = [
        "// Code generated by tools/gen_weapon_speeds.py; DO NOT EDIT.",
        *source_lines(commit),
        "",
        "package main",
        "",
        f'const weaponDataSource = "{data_source(commit)}"',
        "",
        "// weaponSpeeds is sorted by item definition index.",
        "var weaponSpeeds = []weaponSpeed{",
    ]
    for def_index, name, unscoped, scoped, category, recovery, inaccuracy, modes, unzooms in rows:
        stand, stand_final, crouch, crouch_final, start, end, cycle0, cycle1 = recovery
        go_inaccuracy = "weaponInaccuracy{" + ", ".join(f"[2]float64{{{n(a)}, {n(b)}}}" for a, b in inaccuracy) + "}"
        go_recovery = f"weaponRecovery{{{n(stand)}, {n(stand_final)}, {n(crouch)}, {n(crouch_final)}, {start}, {end}}}"
        lines.append(
            f'\t{{{def_index}, "{name}", {n(unscoped)}, {n(scoped)}, category{category}, '
            f"{go_recovery}, [2]float64{{{n(cycle0)}, {n(cycle1)}}}, {go_inaccuracy}, "
            f"{str(modes).lower()}, {str(unzooms).lower()}}},"
        )
    lines.append("}")
    lines.append("")
    return "\n".join(lines)


# Reading the tables back: the rows weapon_rows gave, exactly (number() writes text that reads back as the same float).
_N = r"([0-9.]+)"
_CPP_ROW = re.compile(
    rf'\{{(\d+), "(\w+)", {_N}f, {_N}f, HudWeaponCategory::(\w+),\s*'
    rf"\{{{_N}f, {_N}f, {_N}f, {_N}f, (\d+), (\d+)\}},\s*\{{{_N}f, {_N}f\}},\s*"
    rf"\{{\{{{_N}f, {_N}f\}}, \{{{_N}f, {_N}f\}}, \{{{_N}f, {_N}f\}}\}}, (true|false), (true|false)\}}"
)
_GO_ROW = re.compile(
    rf'\{{(\d+), "(\w+)", {_N}, {_N}, category(\w+), weaponRecovery\{{{_N}, {_N}, {_N}, {_N}, (\d+), (\d+)\}}, '
    rf"\[2\]float64\{{{_N}, {_N}\}}, weaponInaccuracy\{{\[2\]float64\{{{_N}, {_N}\}}, \[2\]float64\{{{_N}, {_N}\}}, "
    rf"\[2\]float64\{{{_N}, {_N}\}}\}}, (true|false), (true|false)\}}"
)
_SOURCE = re.compile(r"^// Source: SteamDatabase/GameTracking-CS2 @ (\w+)$", re.MULTILINE)


def _read_rows(pattern, text: str) -> list:
    rows = []
    for m in pattern.finditer(text):
        g = m.groups()

        def f(i):
            return float(g[i])

        recovery = (f(5), f(6), f(7), f(8), int(g[9]), int(g[10]), f(11), f(12))
        inaccuracy = ((f(13), f(14)), (f(15), f(16)), (f(17), f(18)))
        rows.append((int(g[0]), g[1], f(2), f(3), g[4], recovery, inaccuracy, g[19] == "true", g[20] == "true"))
    return rows


def read_table(path=OUTPUT) -> list:
    """weapon_rows' rows, read from the HUD's header."""
    return _read_rows(_CPP_ROW, Path(path).read_text(encoding="utf-8"))


def read_go_table(path=GO_OUTPUT) -> list:
    """weapon_rows' rows, read from the shot report's table."""
    return _read_rows(_GO_ROW, Path(path).read_text(encoding="utf-8"))


def source_commit(path) -> str:
    """The GameTracking-CS2 commit a table was generated from."""
    return _SOURCE.search(Path(path).read_text(encoding="utf-8")).group(1)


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
    rows = weapon_rows(vdata_text, items_text)
    args.output.write_text(generate(rows, args.commit), encoding="utf-8", newline="\n")
    print(f"Wrote {args.output} ({len(rows)} weapons)")
    args.go_output.parent.mkdir(parents=True, exist_ok=True)
    args.go_output.write_text(generate_go(rows, args.commit), encoding="utf-8", newline="\n")
    print(f"Wrote {args.go_output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
