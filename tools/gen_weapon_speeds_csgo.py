#!/usr/bin/env python3
"""Generates CS:GO's weapon table from its last items_game.txt (SteamDatabase/GameTracking-CS2, a commit from before
CS2) into tools/shotreport/weapons_csgo_generated.go and csgo-plugin/hud_weapon_speeds_csgo.generated.h.

Usage:
  python -I tools/gen_weapon_speeds_csgo.py --commit <sha>                  # downloads the file
  python -I tools/gen_weapon_speeds_csgo.py --items-game items_game.txt --commit <sha>
"""

import argparse
import re
import sys
import urllib.request
from decimal import Decimal
from pathlib import Path

RAW_URL = "https://raw.githubusercontent.com/SteamDatabase/GameTracking-CS2/{commit}/{path}"
ITEMS_GAME_PATH = "csgo/scripts/items/items_game.txt"
ROOT = Path(__file__).resolve().parent.parent
GO_OUTPUT = ROOT / "tools" / "shotreport" / "weapons_csgo_generated.go"
OUTPUT = ROOT / "csgo-plugin" / "hud_weapon_speeds_csgo.generated.h"

CATEGORIES = {
    "#CSGO_Type_Pistol": "Pistol",
    "#CSGO_Type_SMG": "Smg",
    "#CSGO_Type_Rifle": "Rifle",
    "#CSGO_Type_SniperRifle": "Sniper",
    "#CSGO_Type_Shotgun": "Shotgun",
    "#CSGO_Type_Machinegun": "MachineGun",
    "#CSGO_Type_Knife": "Knife",
    "#CSGO_Type_Grenade": "Grenade",
    "#CSGO_Type_C4": "C4",
}
# "has silencer" 2 is the MP5-SD's fixed one.
DETACHABLE_SILENCER = "1"
# Its "cycletime alt" of 0.3 reaches every weapon; a silenced M4A1-S still fires every 0.1 s.
ROOT_PREFAB = "statted_item_base"
TOKEN = re.compile(r'"((?:[^"\\]|\\.)*)"|([{}])')


def parse_key_values(text: str) -> dict:
    """Valve KeyValues. Blocks repeating a key are merged."""
    root = {}
    stack = [root]
    key = None
    for match in TOKEN.finditer(text):
        if match.group(2) == "{":
            child = stack[-1].get(key)
            if not isinstance(child, dict):
                child = stack[-1][key] = {}
            stack.append(child)
            key = None
        elif match.group(2) == "}":
            stack.pop()
        elif key is None:
            key = match.group(1)
        else:
            stack[-1][key] = match.group(1)
            key = None
    return root


class Prefabs:
    def __init__(self, prefabs: dict):
        self.prefabs = prefabs

    def chain(self, name: str) -> list:
        out = []
        while name in self.prefabs and name not in out:
            out.append(name)
            name = self.prefabs[name].get("prefab", "")
        return out

    def attribute(self, prefab: str, key: str, skip: str = ""):
        for name in self.chain(prefab):
            if name == skip:
                continue
            value = self.prefabs[name].get("attributes", {}).get(key)
            if value is not None:
                return value
        return None

    def field(self, prefab: str, key: str):
        for name in self.chain(prefab):
            value = self.prefabs[name].get(key)
            if isinstance(value, str):
                return value
        return None


def decimal_of(value: str, scale: str = "1") -> float:
    return float(Decimal(value) * Decimal(scale))


def weapon_rows(items_game_text: str) -> list:
    game = parse_key_values(items_game_text)["items_game"]
    prefabs = Prefabs(game["prefabs"])
    rows = []
    for key, item in game["items"].items():
        name = item.get("name", "")
        if not key.isdigit() or not name.startswith("weapon_"):
            continue
        prefab = item.get("prefab", "")

        def a(attribute, default=None):
            value = prefabs.attribute(prefab, attribute)
            return default if value is None else value

        speed = a("max player speed")
        stand, crouch = a("recovery time stand"), a("recovery time crouch")
        inaccuracy = [a("inaccuracy stand"), a("inaccuracy crouch"), a("inaccuracy fire")]
        cycle = a("cycletime")
        if None in (speed, stand, crouch, cycle, *inaccuracy):
            continue
        stand_final, crouch_final = decimal_of(a("recovery time stand final", "-1")), decimal_of(
            a("recovery time crouch final", "-1"))
        stand, crouch = decimal_of(stand), decimal_of(crouch)
        recovery = (
            stand,
            stand if stand_final < 0 else stand_final,
            crouch,
            crouch if crouch_final < 0 else crouch_final,
            int(a("recovery transition start bullet", "0")),
            int(a("recovery transition end bullet", "0")),
            decimal_of(cycle),
            decimal_of(prefabs.attribute(prefab, "cycletime alt", skip=ROOT_PREFAB) or cycle),
        )
        pairs = tuple(
            (decimal_of(value, "0.001"), decimal_of(a(f"{attribute} alt", value), "0.001"))
            for attribute, value in zip(("inaccuracy stand", "inaccuracy crouch", "inaccuracy fire"), inaccuracy))
        category = "Taser" if name == "weapon_taser" else CATEGORIES.get(prefabs.field(prefab, "item_type_name"),
                                                                         "Other")
        modes = int(a("zoom levels", "0")) > 0 or a("has burst mode") == "1" or a("is revolver") == "1" or \
            a("has silencer") == DETACHABLE_SILENCER
        rows.append((int(key), name, decimal_of(speed), decimal_of(a("max player speed alt", speed)), category,
                     recovery, pairs, modes, a("unzoom after shot") == "1"))

    rows.sort()
    if len(rows) < 30:
        raise SystemExit(f"Only {len(rows)} weapons found, the input format probably changed")
    return rows


def number(value: float) -> str:
    return f"{value:.1f}" if value == int(value) else repr(value)


def generate_go(rows: list, commit: str) -> str:
    n = number
    lines = [
        "// Code generated by tools/gen_weapon_speeds_csgo.py; DO NOT EDIT.",
        f"// Source: SteamDatabase/GameTracking-CS2 @ {commit}",
        f"//   {ITEMS_GAME_PATH} (CS:GO's prefab attributes and item definition indices)",
        "",
        "package main",
        "",
        f'const csgoWeaponDataSource = "GameTracking-CS2@{commit[:12]} (CS:GO)"',
        "",
        "// csgoWeaponSpeeds is sorted by item definition index.",
        "var csgoWeaponSpeeds = []weaponSpeed{",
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


def generate(rows: list, commit: str) -> str:
    """The same table as plugin/cs2-server-plugin/hud_weapon_speeds.generated.h, which hud_weapon.cpp swaps it for."""

    def f(value):
        return number(value) + "f"

    lines = [
        "// Generated by tools/gen_weapon_speeds_csgo.py - do not edit.",
        f"// Source: SteamDatabase/GameTracking-CS2 @ {commit}",
        f"//   {ITEMS_GAME_PATH} (CS:GO's prefab attributes and item definition indices)",
        "#pragma once",
        "",
        '#include "hud_weapon_types.h"',
        "",
        f'constexpr const char* kHudWeaponDataSource = "GameTracking-CS2@{commit[:12]} (CS:GO)";',
        "",
        "// Sorted by item definition index. Laid out by the script, not clang-format.",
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


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--commit", required=True, help="GameTracking-CS2 commit the data comes from")
    parser.add_argument("--items-game", type=Path, help="local items_game.txt (downloaded when omitted)")
    parser.add_argument("--go-output", type=Path, default=GO_OUTPUT)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    args = parser.parse_args()

    if args.items_game:
        text = args.items_game.read_text(encoding="utf-8", errors="replace")
    else:
        url = RAW_URL.format(commit=args.commit, path=ITEMS_GAME_PATH)
        with urllib.request.urlopen(url, timeout=60) as response:
            text = response.read().decode("utf-8", errors="replace")
    rows = weapon_rows(text)
    args.go_output.write_text(generate_go(rows, args.commit), encoding="utf-8", newline="\n")
    args.output.write_text(generate(rows, args.commit), encoding="utf-8", newline="\n")
    print(f"{len(rows)} weapons -> {args.go_output}, {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
