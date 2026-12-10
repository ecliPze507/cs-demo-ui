"""Reads the history file (docs/history.md, "Format") and writes a small synthetic one for tests.

Only what the spike's panel needs: the header, the player table, the records and the shot table's ticks.
"""

import math
import struct
from dataclasses import dataclass, field

MAGIC = b"HUDHIST\0"
HEADER = struct.Struct("<8sIIIIIiifQII32s")  # up to offset 88
RECORD = struct.Struct("<ffQHHBBBBf")  # 28 bytes, version 8 on
RECORD_V1 = struct.Struct("<ffQHHBBBB")  # 24 bytes
PLAYER = struct.Struct("<QII48s")
SHOT_HEAD = struct.Struct("<IiHH")

FLAG_PAWN, FLAG_ALIVE, FLAG_VELOCITY, FLAG_KEYS = 1, 2, 4, 8
FLAG_SHOT_TABLE = 2


@dataclass
class Record:
    vx: float = 0.0
    vy: float = 0.0
    keys: int = 0
    weapon: int = 0
    pawn: int = 0
    flags: int = 0
    states: int = 0
    shots: int = 0
    modifier: float = 0.0

    def state(self, shift):
        """0 unknown, 1 no, 2 yes. Shifts: 0 on the ground, 2 scoped, 4 secondary mode, 6 crouched."""
        return (self.states >> shift) & 3


@dataclass
class Player:
    steam_id: int
    controller: int
    name: str


@dataclass
class History:
    first_tick: int
    tick_count: int
    tick_interval: float
    map_name: str
    players: list
    records: list  # per player, a list of Record per tick
    shots: list = field(default_factory=list)  # (player index, tick)
    version: int = 9


def _name(raw):
    return raw.split(b"\0", 1)[0].decode("utf-8", "replace")


def read(blob):
    if blob[:8] != MAGIC:
        raise ValueError("not a history file")
    (_, version, header_size, player_size, record_size, player_count, first_tick, tick_count, interval, _demo_size,
     flags, _, map_name) = HEADER.unpack_from(blob)
    if not 1 <= version <= 9:
        raise ValueError(f"history file version {version}")
    shot_count = shot_size = 0
    if header_size >= 96:
        shot_count, shot_size = struct.unpack_from("<II", blob, 88)

    players = []
    for i in range(player_count):
        steam_id, controller, _, name = PLAYER.unpack_from(blob, header_size + i * player_size)
        players.append(Player(steam_id, controller, _name(name)))

    layout = RECORD if record_size >= RECORD.size else RECORD_V1
    at = header_size + player_count * player_size
    records = []
    for _ in range(player_count):
        row = []
        for _ in range(tick_count):
            fields = layout.unpack_from(blob, at)
            row.append(Record(*fields[:8], modifier=fields[9] if layout is RECORD else 0.0))
            at += record_size
        records.append(row)

    shots = []
    if flags & FLAG_SHOT_TABLE:
        for i in range(shot_count):
            player, tick, _, _ = SHOT_HEAD.unpack_from(blob, at + i * shot_size)
            shots.append((player, tick))
    else:
        for player, row in enumerate(records):
            shots += [(player, first_tick + i) for i, r in enumerate(row) for _ in range(r.shots)]
    return History(first_tick, tick_count, interval, _name(map_name), players, records, shots, version)


def write(history):
    """Version 9 with an 80-byte shot table whose other fields are 0, and empty kill and kick tables."""
    header = HEADER.pack(MAGIC, 9, 112, PLAYER.size, RECORD.size, len(history.players), history.first_tick,
                         history.tick_count, history.tick_interval, 0, FLAG_SHOT_TABLE, 0,
                         history.map_name.encode("utf-8"))
    header += struct.pack("<6I", len(history.shots), 80, 0, 64, 0, 24)
    out = bytearray(header)
    for p in history.players:
        out += PLAYER.pack(p.steam_id, p.controller, 0, p.name.encode("utf-8"))
    for row in history.records:
        for r in row:
            out += RECORD.pack(r.vx, r.vy, r.keys, r.weapon, r.pawn, r.flags, r.states, r.shots, 0, r.modifier)
    for player, tick in sorted(history.shots, key=lambda s: (s[1], s[0])):
        out += SHOT_HEAD.pack(player, tick, history.records[player][tick - history.first_tick].weapon, 0)
        out += bytes(80 - SHOT_HEAD.size)
    return bytes(out)


IN_FORWARD, IN_BACK, IN_LEFT, IN_RIGHT, IN_DUCK, IN_WALK, IN_JUMP = 0x8, 0x10, 0x200, 0x400, 0x4, 0x10000, 0x2


def synthetic(tick_count=2048, first_tick=1000, player_count=2):
    """Players who strafe left and right with an AK-47 (player 0) or an AWP (others), stop, shoot, and jump once
    every 512 ticks. Speeds follow CS2's shape only roughly; the point is a curve that crosses the limit."""
    players = [Player(76561198000000001 + i, i + 1, f"player {i + 1}") for i in range(player_count)]
    records, shots = [], []
    for p in range(player_count):
        weapon, top = (7, 215.0) if p == 0 else (9, 200.0)
        row, speed, direction = [], 0.0, 1
        for i in range(tick_count):
            phase = (i + 37 * p) % 128
            cycle = (i + 37 * p) % 512
            moving = phase < 80
            if phase == 0:
                direction = -direction
            in_air = 400 <= cycle < 440
            # Speeds at 0.34 of top speed sit exactly on the limit now and then: the AT LIMIT band.
            target = top if moving else 0.0
            step = 5.5 if moving else 12.0
            speed = min(target, speed + step) if speed < target else max(target, speed - step)
            if not moving and abs(speed - 0.34 * top) < 6.0 and cycle < 128:
                speed = struct.unpack("<f", struct.pack("<f", 0.34 * top))[0]
            keys = (IN_LEFT if direction < 0 else IN_RIGHT) if moving else 0
            if not moving and phase < 86:
                keys = IN_RIGHT if direction < 0 else IN_LEFT  # the counter-strafe tap
            if in_air:
                keys |= IN_JUMP if cycle == 400 else 0
            shot = 1 if phase in (90, 96, 102) else 0
            if shot:
                shots.append((p, first_tick + i))
            scoped = 2 if (p != 0 and 84 <= phase < 110) else 1
            angle = math.radians(30 + 5 * p)
            row.append(Record(vx=speed * direction * math.cos(angle), vy=speed * direction * math.sin(angle),
                              keys=keys, weapon=weapon, pawn=100 + p,
                              flags=FLAG_PAWN | FLAG_ALIVE | FLAG_VELOCITY | FLAG_KEYS | 0x40 | 0x80,
                              states=(1 if in_air else 2) | scoped << 2 | 1 << 4 | 1 << 6, shots=shot, modifier=1.0))
        records.append(row)
    return History(first_tick, tick_count, 1 / 64, "de_synthetic", players, records, shots)
