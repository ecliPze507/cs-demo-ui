"""Turns a history file's records into what the Panorama panel reads: 6 bytes a tick per player, in chunks.

Per tick: the horizontal speed as a float32, a state byte and a key byte. The word (ACCURATE, AT LIMIT, ...) is
worked out here with float32 arithmetic, as the plugin does, so the script in the game only looks it up.
This is a second port of the plugin's rules, for the spike only: nothing checks it against the plugin yet.
"""

import base64
import math
import re
import struct
from pathlib import Path

import hudhist

CHUNK_TICKS = 4096
TICK_BYTES = 6
TICK = struct.Struct("<fBB")

WORDS = ["UNKNOWN", "ACCURATE", "AT LIMIT", "MOVING", "IN AIR", "SPEED", "", ""]
WORD_UNKNOWN, WORD_ACCURATE, WORD_AT_LIMIT, WORD_MOVING, WORD_IN_AIR, WORD_SPEED, _, WORD_NONE = range(8)
STATE_MODE, STATE_SCOPED, STATE_CROUCHED = 0x08, 0x10, 0x20

KEY_BITS = [(hudhist.IN_FORWARD, 1), (hudhist.IN_LEFT, 2), (hudhist.IN_BACK, 4), (hudhist.IN_RIGHT, 8),
            (hudhist.IN_WALK, 16), (hudhist.IN_DUCK, 32), (hudhist.IN_JUMP, 64)]
KEYS_KNOWN = 0x80

LIMIT_CATEGORIES = {"Pistol", "Smg", "Rifle", "Sniper", "Shotgun", "MachineGun"}

PLUGIN = Path(__file__).resolve().parents[2] / "plugin" / "cs2-server-plugin"


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


THRESHOLD_FRACTION = f32(0.34)
SLACK = f32(0.05)


def weapon_table(plugin=PLUGIN):
    """{item definition index: (name, max speed, max speed in the second mode, has a limit)}, from the plugin's
    generated table and its display names, so the spike has no table of its own."""
    speeds = (plugin / "hud_weapon_speeds.generated.h").read_text(encoding="utf-8")
    model = (plugin / "hud_panel_model.cpp").read_text(encoding="utf-8")
    names = dict(re.findall(r'\{"(weapon_\w+)", "([^"]+)"\}', model))
    table = {}
    for index, class_name, unscoped, scoped, category in re.findall(
            r'\{(\d+), "(\w+)", ([\d.]+)f, ([\d.]+)f, HudWeaponCategory::(\w+),', speeds):
        if class_name in names:
            name = names[class_name]
        elif "knife" in class_name or class_name == "weapon_bayonet":
            name = "Knife"
        else:
            name = class_name.removeprefix("weapon_")
        table[int(index)] = (name, float(unscoped), float(scoped), category in LIMIT_CATEGORIES)
    if not table:
        raise ValueError("no weapons found in the plugin's table")
    return table


def speed_of(record):
    return f32(math.sqrt(f32(record.vx) * f32(record.vx) + f32(record.vy) * f32(record.vy)))


def state_of(record, weapons):
    """The state byte: bits 0-2 the word, bit 3 the weapon's second mode, bit 4 scoped, bit 5 crouched."""
    alive = record.flags & hudhist.FLAG_PAWN and record.flags & hudhist.FLAG_ALIVE
    if not alive or not record.flags & hudhist.FLAG_VELOCITY:
        return WORD_NONE
    weapon = weapons.get(record.weapon)
    state = 0
    if record.state(2) == 2:
        state |= STATE_SCOPED
    if record.state(6) == 2:
        state |= STATE_CROUCHED
    if weapon is None or not weapon[3]:
        return state | WORD_SPEED
    _, unscoped, scoped, _ = weapon
    second = record.state(4) == 2 or (scoped != unscoped and record.state(2) == 2)
    if second:
        state |= STATE_MODE
    ground = record.state(0)
    if ground == 0:
        return state | WORD_UNKNOWN
    if ground == 1:
        return state | WORD_IN_AIR
    threshold = f32(THRESHOLD_FRACTION * f32(scoped if second else unscoped))
    speed = speed_of(record)
    if speed > f32(threshold + SLACK):
        return state | WORD_MOVING
    return state | (WORD_AT_LIMIT if speed >= f32(threshold - SLACK) else WORD_ACCURATE)


def keys_of(record):
    if not record.flags & hudhist.FLAG_KEYS:
        return 0
    keys = KEYS_KNOWN
    for mask, bit in KEY_BITS:
        if record.keys & mask:
            keys |= bit
    return keys


def encode_player(rows, weapons):
    """One player's ticks -> (list of chunks as bytes, weapon changes [[tick offset, index], ...],
    pawn changes [[tick offset, pawn index], ...])."""
    chunks, weapon_changes, pawn_changes = [], [], []
    weapon = pawn = None
    for start in range(0, len(rows), CHUNK_TICKS):
        chunk = bytearray()
        for offset, record in enumerate(rows[start:start + CHUNK_TICKS], start):
            chunk += TICK.pack(speed_of(record), state_of(record, weapons), keys_of(record))
            if record.weapon != weapon:
                weapon = record.weapon
                weapon_changes.append([offset, weapon])
            if record.pawn != pawn:
                pawn = record.pawn
                pawn_changes.append([offset, pawn])
        chunks.append(bytes(chunk))
    return chunks, weapon_changes, pawn_changes


def encode(history, weapons):
    """-> (index dict for the panel, {(player, chunk number): base64 text})."""
    index = {
        "format": 1,
        "map": history.map_name,
        "firstTick": history.first_tick,
        "tickCount": history.tick_count,
        "tickInterval": history.tick_interval,
        "chunkTicks": CHUNK_TICKS,
        "words": WORDS,
        "weapons": {str(k): list(v) for k, v in sorted(weapons.items())},
        "players": [],
    }
    chunks = {}
    for number, (player, rows) in enumerate(zip(history.players, history.records)):
        parts, weapon_changes, pawn_changes = encode_player(rows, weapons)
        for i, part in enumerate(parts):
            chunks[(number, i)] = base64.b64encode(part).decode("ascii")
        index["players"].append({
            "steamId": str(player.steam_id),
            "controller": player.controller,
            "name": player.name,
            "weapons": weapon_changes,
            "pawns": pawn_changes,
            "shots": sorted(tick for p, tick in history.shots if p == number),
        })
    return index, chunks
