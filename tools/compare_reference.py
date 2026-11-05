#!/usr/bin/env python3
"""Checks the HUD's in-game log against the offline reference parser (M4 in the Implementation scope).

  out\\reference\\reference.exe -demo match.dem -out match.reference.csv -shots match.shots.csv
  python -I tools/compare_reference.py match.reference.csv run1.csv [run2.csv ...] [--shots match.shots.csv]
                                       [--json summary.json]

The in-game files are hud-ticks.csv logs (HUD_CSV=1, tools/testbench.ps1 -Csv): one row per demo tick the game showed,
for the player the camera follows. Each row is joined with the reference row of the same player at the same server
tick and checked against the pass criteria:

  speed      within 1 u/s or 1% (networked) / 3% (position deltas) on >= 99% of eligible ticks
  limit      the HUD's accuracy threshold is 0.34 of the weapon's measured max speed (within 0.01 u/s) on 100%
  threshold  above/below the weapon's accuracy threshold agrees on >= 99.5%, ignoring 1 tick either side of a crossing
  weapon     100% match, ignoring 2 ticks either side of a switch
  buttons    >= 99% per bit for W/A/S/D, crouch, walk and jump where the HUD has input data; fire >= 95%
  key timing the keys the HUD shows belong to the same tick as the speed it shows, within 1 tick
  spikes     no tick above 400 u/s that the reference doesn't have within a tick
  ground     on the ground or not agrees on >= 99.9%, within a tick
  shots found    >= 99% of the reference's gun shots have a HUD shot within 2 ticks (one to one)
  shots real     >= 99% of the HUD's shots have a reference shot within 2 ticks
  shot verdict   accurate / borderline / moving / in air agrees on >= 99% of matched shots, ignoring shots 1 tick
                 from a change (borderline: within THRESHOLD_SLACK of the threshold either way, finding 33)
  shot timing    the shot row's ticks (how long the player had been accurate, or until they were) are within 1 tick
                 of the reference's, for >= 99% of bursts whose verdict agrees
  timing text    the shot row's text is what its ticks should read, on 100% of bursts ("tagged" when burst_by_hit)
  hits real      every tick the HUD marks a hit (is_hit) has the reference's m_flVelocityModifier dropping on it, within
                 a tick (hud_hits.h)
  hits found     every drop of the reference's modifier on a tick the log checks is marked by the HUD, within a tick
  hit cause      every hit the HUD marks has a player_hurt game event for that player 0 to 3 ticks before it, within a
                 tick (--hurts, tools/reference -hurts): the server's own record of damage, which the HUD never reads
  hit stop       an accurate burst's stop is called a hit's ("tagged") exactly when the reference's accurate stretch
                 before the shot starts on a drop of its modifier, on 100% of bursts whose shot timing agrees
  panel text     the word and the line under it follow from the speed, limit and ground state shown, on 100% of ticks
  glide          in slow motion, every frame's speed lies between the reference's speeds of the tick before and the
                 tick shown, and the word agrees with it (hud-frames.csv, found next to each log as <log>.frames.csv)
  filled keys    the keys the lanes show for ticks the game drew no frame on agree with the reference on >= 99%
                 (hud-undrawn.csv, as <log>.undrawn.csv; measurement spec G13)
  round          each change of the HUD's round counter is within 2 ticks of a reference round start, and each round
                 start the log watched has one (--rounds, tools/reference -rounds; G12)
  tally found    >= 99% of every player's reference shots in the watched stretches are in the first-shot tally
                 (hud-shots.csv, as <log>.shots.csv), and tally real >= 99% the other way round (G12)
  tally verdict  the tally's verdict agrees on >= 99% of its shots, ignoring shots 1 tick from a change; tally speed:
                 its speed is within 1 u/s or 1% of the reference's on >= 99%
  first shots    the count the panel shows (this round and the demo, accurate of all, and "partial") is what the
                 reference's shots, verdicts and round starts give for the stretches the log watched, on 100% of
                 ticks (--rounds; G12)

The reference is judged with its own threshold: 0.34 of the max speed measured from demos for its weapon, mode and
scope state (validation/weapon_speeds.json, written by tools/measure_weapon_speeds.py), never the HUD's. Ticks with a
weapon that has no measured max speed are left out of the limit, threshold and verdict checks and counted on their own
line ("unmeasured"). 0.34 itself is still an assumption both share (docs/measurement-spec.md, G2).

The shots are checked only with --shots (tools/reference -shots) and on guns, where the HUD shows a threshold. The
reference's shots are the server's weapon_fire game events when the demo has them, else the weapon's
m_fLastShotTime changes; the HUD counts its magazine going down, so the two are independent.

Eligible ticks: not paused, not fast-forwarding, the player alive in both logs for 16 ticks, and 32 ticks clear of a
seek. Each row is lined up by the tick it shows (its keys_tick, add_shown_ticks), which runs a fixed number of ticks
from the server tick (found per file, from ticks where the player moves); at fast playback it trails or leads the
demo's tick counter by a few ticks, frame by frame. The first-shot tally and the round counter keep the demo's counter,
with their own offset (find_demo_offset). Matches within one tick count, and the strict figure (same tick only) is
reported beside them.

The keys are compared at their own offset, found the same way, so a timing shift between keys and speed shows up once,
as "key timing", instead of as wrong keys. The reference's keys are the user command the server executed on that tick
(GOTV demos carry each command in the tick it ran, see tools/reference).

An unknown ground state (on_ground -1, measurement spec G5) must read "unknown" in the word and the verdicts; such
shots are counted on their own line, not in the verdict checks.

A log with too little movement, or without key data, counts as "no data" for what it can't show. The last block adds
all files up; the exit code is 0 when that passes, 1 otherwise. Standard library only.
"""

import argparse
import bisect
import csv
import json
import math
import re
import struct
import sys
from collections import Counter, defaultdict
from pathlib import Path

BUTTON_BITS = {
    "W": 1 << 3,
    "S": 1 << 4,
    "A": 1 << 9,
    "D": 1 << 10,
    "crouch": 1 << 2,
    "walk": 1 << 16,
    "jump": 1 << 1,
}
FIRE_BIT = 1 << 0
MOVEMENT_BITS = BUTTON_BITS["W"] | BUTTON_BITS["S"] | BUTTON_BITS["A"] | BUTTON_BITS["D"]

# Every check and its target share, in report order.
CHECKS = {
    "speed": 0.99,
    "limit": 1.0,
    "threshold": 0.995,
    "weapon": 1.0,
    **{f"button {name}": 0.99 for name in BUTTON_BITS},
    "button fire": 0.95,
    "ground": 0.999,
    "shots found": 0.99,
    "shots real": 0.99,
    "shot verdict": 0.99,
    "shot timing": 0.99,
    "timing text": 1.0,
    "hits real": 1.0,
    "hits found": 1.0,
    "hit cause": 1.0,
    "hit stop": 1.0,
    "panel text": 1.0,
    "glide": 1.0,
    "filled keys": 0.99,
    "round": 1.0,
    "tally found": 0.99,
    "tally real": 0.99,
    "tally verdict": 0.99,
    "tally speed": 0.99,
    "first shots": 1.0,
}
SPIKE_SPEED = 400.0
# Speeds within this much of the threshold, in u/s, either way, are borderline, as in the HUD (kHudThresholdSlack in
# hud_weapon.h): the networked speed is within about 0.05 u/s of the game's (docs/validation.md, finding 32), and the
# game's own side of the threshold is a float step at full crouch speed, which no demo shows (finding 33).
THRESHOLD_SLACK = 0.05
# Up to this fraction of the max speed, movement adds no inaccuracy (kHudAccuracyThresholdFraction): CS:GO's value,
# which the game's own per-shot log confirms for CS2 (finding 32).
ACCURACY_FRACTION = 0.34
LIMIT_TOLERANCE = 0.01  # u/s between the HUD's threshold and the reference's
DEFAULT_LIMITS = Path(__file__).resolve().parent.parent / "validation" / "weapon_speeds.json"
SHOT_TOLERANCE = 2  # ticks between a HUD shot and the reference's
# Shot timing, as in hud_shots.h: a moving shot waits LATE_STOP_TICKS for the player to become accurate. Bursts: the
# burst rule (RecoveryClock).
LATE_STOP_TICKS = 32
TIMING_PENDING, KEPT_MOVING, TIMING_UNKNOWN = -1, -2, -3
TICK_INTERVAL = 1 / 64
MAX_ACCURATE_WALK = 4096  # ticks walked back to find when an accurate stretch began
MAX_ROW_GAP = 8  # ticks between two rows of the game log within one covered stretch (it logs frames, not ticks)

MAX_OFFSET = 80  # ticks searched either way for the demo tick -> server tick offset
MAX_KEY_SHIFT = 16  # ticks searched either way for the keys' offset, around the speed's
MIN_SAMPLE = 50  # rows needed to find an offset
JITTER = 1  # ticks a shown value may be off its tick counter
MAX_SHOWN_SHIFT = 32  # ticks the shown tick may trail or lead the demo tick: at 4x the state stood still for 14 (kHudMaxTickJump)
SETTLE_TICKS = 32  # after a seek
ALIVE_TICKS = 16  # alive for this long before a tick counts (spawn teleports)
SEEK_TICKS = 64  # a jump in the game log larger than this is a seek
WATCH_GAP_TICKS = 32  # the first-shot tally's watched stretches: frames at most this far apart (kHudMaxTickJump)
ROUND_TOLERANCE = 2  # ticks between the HUD's round counter changing and the reference's round start
HIT_MIN_DROP = 0.001  # the modifier falling less than this isn't a hit (kHudHitMinDrop)
HIT_CAUSE_TICKS = 3  # a hit's player_hurt is at most this many ticks before the drop (tools/measure_hits.py)


# The burst rule, as in hud_recovery.h: a shot starts a new burst once the gun has recovered from the one before it.
# The firing inaccuracy falls by a factor of 10 every recovery time: standing or crouched (the tick's FL_DUCKING, the
# reference's "ducking"), moved to the final one as the recoil index of the tick before, rounded down, goes between the
# transition's bullets. The index goes up by 1 a shot and, a tick after the gun could fire again, falls to a hundredth
# a second. Worked out from the shots, as the HUD does: the reference's own index agreed on 99.94% of 38,197 shots
# (docs/validation.md, finding 39). The recovery times are the HUD's table, the game's weapon data.
FALLBACK_BURST_GAP_TICKS = 16  # kHudFallbackBurstGapTicks: without the gun's data, shots 250 ms apart
RECOIL_INDEX_DECAY_PER_SECOND = 2 * math.log(10)
WEAPON_TABLE = Path(__file__).resolve().parent.parent / "plugin" / "cs2-server-plugin" / "hud_weapon_speeds.generated.h"
_ROW = re.compile(r'\{(\d+), "(\w+)", [0-9.]+f, [0-9.]+f, HudWeaponCategory::\w+,\s*'
                  r"\{([0-9.]+)f, ([0-9.]+)f, ([0-9.]+)f, ([0-9.]+)f, (\d+), (\d+)\},\s*\{([0-9.]+)f, ([0-9.]+)f\}\}")


def float32(value):
    """The value as a C++ float holds it."""
    return struct.unpack("f", struct.pack("f", value))[0]


_WEAPON_TABLES = {}


def load_weapon_recovery(path=WEAPON_TABLE):
    """{item definition index: {stand, stand_final, crouch, crouch_final, start, end, cycle: (primary, secondary)}}.
    Read once per path: the same dicts each time, so a gun is told apart by identity, as the HUD's table rows."""
    if str(path) in _WEAPON_TABLES:
        return _WEAPON_TABLES[str(path)]
    weapons = _WEAPON_TABLES[str(path)] = {}
    for m in _ROW.finditer(Path(path).read_text(encoding="utf-8")):
        weapons[int(m.group(1))] = {
            "name": m.group(2), "stand": float32(float(m.group(3))), "stand_final": float32(float(m.group(4))),
            "crouch": float32(float(m.group(5))), "crouch_final": float32(float(m.group(6))),
            "start": int(m.group(7)), "end": int(m.group(8)),
            "cycle": (float32(float(m.group(9))), float32(float(m.group(10))))}
    return weapons


def recovery_time(weapon, crouched, index_floor):
    """HudRecoveryTimeFor."""
    plain = weapon["crouch"] if crouched else weapon["stand"]
    final = weapon["crouch_final"] if crouched else weapon["stand_final"]
    start, end = weapon["start"], weapon["end"]
    if end <= start:
        share = 1.0 if index_floor >= end else 0.0
    else:
        share = float32(min(max((index_floor - start) / (end - start), 0.0), 1.0))
    return float32(plain + float32(float32(final - plain) * share))


def recovery_window_ticks(weapon, interval=None):
    """HudRecoveryWindowTicks: the longest the gun can take to recover, in ticks."""
    if weapon is None:
        return FALLBACK_BURST_GAP_TICKS
    interval = interval or TICK_INTERVAL
    longest = max(weapon["stand"], weapon["stand_final"], weapon["crouch"], weapon["crouch_final"])
    return max(1, math.ceil(longest / interval - 1e-6))


class RecoveryClock:
    """HudRecoveryClock::Shot, for one player: "unknown" (the first shot), "starts" or "continues"."""

    def __init__(self):
        self.has_shot = False
        self.last_tick = 0
        self.weapon = None
        self.mode = 0
        self.index = 0.0

    def copy(self):
        other = RecoveryClock()
        other.__dict__.update(self.__dict__)
        return other

    def shot(self, tick, weapon, mode, crouched_at, shots=1, interval=None):
        interval = interval or TICK_INTERVAL
        if self.has_shot and tick <= self.last_tick:
            self.index = float32(self.index + shots)
            return "continues"
        decay = math.exp(-RECOIL_INDEX_DECAY_PER_SECOND * interval)
        index = 0.0
        if not self.has_shot:
            start = "unknown"
        elif weapon is not self.weapon:
            start = "starts"
        elif weapon is None:
            start = "starts" if tick - self.last_tick > FALLBACK_BURST_GAP_TICKS else "continues"
        else:
            cycle = self.weapon["cycle"][1 if self.mode == 1 else 0]
            delay = math.floor(cycle / interval + 1.0)
            gap = tick - self.last_tick
            progress, recovered, index = 0.0, False, self.index
            for g in range(1, gap + 1):
                time = recovery_time(self.weapon, crouched_at(self.last_tick + g), math.floor(index))
                progress += interval / time if time > 0 else 1.0
                if g > delay:
                    index *= decay
                if not recovered and progress >= 1.0 - 1e-9:
                    recovered = True
                if recovered and g > delay:
                    index *= decay ** (gap - g)
                    break
            start = "starts" if recovered else "continues"
        self.index = float32((index if weapon is self.weapon else 0.0) + shots)
        self.has_shot, self.last_tick, self.mode, self.weapon = True, tick, mode, weapon
        return start


def reference_burst_starts(reference, steamid, shot_ticks, weapons):
    """{server tick: (start, window ticks, {starts or continues if the tick were one off})} for one player's shots,
    by the burst rule over the reference's stance and guns. The gun is the tick before's, as the HUD's."""
    def crouched_at(tick):
        row = reference.get(steamid, tick)
        return row is not None and row.ducking

    clock = RecoveryClock()
    out = {}
    for tick in shot_ticks:
        row = reference.get(steamid, tick - 1) or reference.get(steamid, tick)
        weapon = weapons.get(int(row.weapon_def)) if row is not None and row.weapon_def.isdigit() else None
        mode = 1 if row is not None and row.weapon_mode == "1" else 0
        nearby = {clock.copy().shot(tick + d, weapon, mode, crouched_at) for d in (-JITTER, JITTER)}
        out[tick] = (clock.shot(tick, weapon, mode, crouched_at), recovery_window_ticks(weapon), nearby)
    return out


class Reference:
    """The reference rows needed for some players and a tick range, keyed by (steamid, tick)."""

    def __init__(self, rows):
        self.rows = rows

    @classmethod
    def load(cls, path, wanted):
        """wanted: {steamid: (first tick, last tick)}, already widened by the caller."""
        rows = {}
        with open(path, newline="", encoding="utf-8") as handle:
            reader = csv.reader(handle)
            column = {name: i for i, name in enumerate(next(reader))}
            c_tick, c_steamid = column["tick"], column["steamid"]
            for f in reader:
                span = wanted.get(f[c_steamid])
                if span is None:
                    continue
                tick = int(f[c_tick])
                if span[0] <= tick <= span[1]:
                    rows[(f[c_steamid], tick)] = ReferenceRow(f, column)
        return cls(rows)

    def get(self, steamid, tick):
        return self.rows.get((steamid, tick))


class ReferenceRow:
    __slots__ = ("alive", "speed", "weapon_def", "weapon_mode", "buttons", "scoped", "airborne", "freezetime",
                 "modifier", "ducking")

    def __init__(self, f, column):
        self.alive = f[column["alive"]] == "1"
        self.speed = float(f[column["speed"]])
        self.weapon_def = f[column["weapon_def"]]
        self.weapon_mode = f[column["weapon_mode"]]
        self.buttons = int(f[column["buttons"]])
        self.scoped = f[column["is_scoped"]] == "1"
        # None in references written before the column existed.
        self.airborne = f[column["airborne"]] == "1" if "airborne" in column else None
        self.freezetime = f[column["freezetime"]] == "1" if "freezetime" in column else None
        # m_flVelocityModifier, in references written since 5 Nov 2026.
        value = f[column["velocity_modifier"]] if "velocity_modifier" in column else ""
        self.modifier = float(value) if value else None
        # FL_DUCKING (demoinfocs' IsDucking): the gun recovers at its crouched rate.
        self.ducking = f[column["ducking"]] == "1" if "ducking" in column else False


def load_limits(path):
    """{(weapon_def, weapon_mode, scoped): accuracy threshold} for the groups measure_weapon_speeds.py measured."""
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    return {
        (str(g["weapon_def"]), g["weapon_mode"], bool(g["scoped"])): ACCURACY_FRACTION * g["max_speed"]
        for g in data["weapons"] if g["max_speed"] is not None
    }


def reference_limit(ref, limits):
    """The reference's own accuracy threshold at one tick, None when its weapon's max speed wasn't measured."""
    return None if ref is None else limits.get((ref.weapon_def, ref.weapon_mode, ref.scoped))


def reference_shot_limit(reference, steamid, tick, limits):
    """The limit a shot on this server tick is judged by: the reference's own on the tick before, the weapon and scope
    it was fired with (a sniper rifle drops its scope on the tick it fires; hud_shots.h, HudShotLimit)."""
    return reference_limit(reference.get(steamid, tick - 1), limits)


def reference_shot_verdict(reference, steamid, tick, limits):
    """The reference's verdict for a shot on this server tick, None when it can't tell."""
    ref = reference.get(steamid, tick)
    limit = reference_shot_limit(reference, steamid, tick, limits)
    if ref is None or ref.airborne is None or limit is None:
        return None
    return reference_verdict(ref, limit)


def reference_hit(reference, steamid, tick):
    """True when the reference's velocity modifier drops on this tick (a hit, hud_hits.h), alive on it and the tick
    before; None when it can't tell."""
    now, before = reference.get(steamid, tick), reference.get(steamid, tick - 1)
    if now is None or before is None or now.modifier is None or before.modifier is None:
        return None
    return now.alive and before.alive and now.modifier < before.modifier - HIT_MIN_DROP


def load_hurts(path, wanted):
    """{steamid: [server tick, ...]} of the player_hurt game events (tools/reference -hurts)."""
    hurts = defaultdict(list)
    with open(path, newline="", encoding="utf-8") as handle:
        for r in csv.DictReader(handle):
            span = wanted.get(r["steamid"])
            tick = int(r["tick"])
            if span is not None and span[0] <= tick <= span[1]:
                hurts[r["steamid"]].append(tick)
    return {steamid: sorted(ticks) for steamid, ticks in hurts.items()}


def load_shots(path, wanted):
    """The reference's gun shots: ({steamid: [server tick, ...]}, source name), from tools/reference -shots.

    The server's weapon_fire game events when the demo has any, else the m_fLastShotTime changes. A click on an empty
    magazine ("dry", in references written since 4 Nov 2026) isn't a shot: no bullet, and the magazine the HUD watches
    doesn't move.
    """
    by_source = defaultdict(lambda: defaultdict(list))
    with open(path, newline="", encoding="utf-8") as handle:
        for r in csv.DictReader(handle):
            if r.get("dry") == "1":
                continue
            span = wanted.get(r["steamid"])
            tick = int(r["tick"])
            if span is not None and span[0] <= tick <= span[1]:
                by_source[r["source"]][r["steamid"]].append(tick)
    source = "game_event" if by_source.get("game_event") else "last_shot_time"
    return {steamid: sorted(ticks) for steamid, ticks in by_source[source].items()}, source


class Tally:
    def __init__(self):
        self.total = 0
        self.ok = 0
        self.strict = 0

    def add(self, ok, strict):
        self.total += 1
        self.ok += ok
        self.strict += strict

    def merge(self, other):
        self.total += other.total
        self.ok += other.ok
        self.strict += other.strict

    def share(self):
        return self.ok / self.total if self.total else None

    def strict_share(self):
        return self.strict / self.total if self.total else None


def number(value):
    try:
        return float(value)
    except (TypeError, ValueError):
        return None


def load_game(path):
    with open(path, newline="", encoding="utf-8") as handle:
        rows = [r for r in csv.DictReader(handle) if None not in r.values() and None not in r]
    for r in rows:
        r["tick"] = int(r["demo_tick"])
    add_shown_ticks(rows)
    return rows


def add_shown_ticks(rows):
    """Each row's "shown" tick: the tick of the state it shows, in demo ticks. The HUD's keys_tick is the simulation
    tick on screen; at 1x it runs a fixed number of ticks ahead of the demo tick, but at fast playback the state shown
    trails the demo's tick counter by 0 to 3 ticks, frame by frame (MM_1 at 4x: every networked speed matched the
    reference at its keys_tick, while its demo tick was 1 to 3 ticks off). The values and the shots the row shows are
    lined up by this tick; the first-shot tally's bookkeeping (watched stretches, its shot ticks) by the demo tick, as
    in the HUD. r["shift"] is the shown tick minus the demo tick; 0 where there is no keys_tick (older logs)."""
    def keys_tick(r):
        value = r.get("keys_tick", "")
        return int(value) if value not in ("", "-1") else None

    leads = Counter(keys_tick(r) - r["tick"] for r in rows
                    if keys_tick(r) is not None and r["paused"] == "0" and r["skipping"] == "0")
    lead = leads.most_common(1)[0][0] if leads else None
    for r in rows:
        k = keys_tick(r)
        shift = 0 if lead is None or k is None else k - r["tick"] - lead
        r["shift"] = shift if abs(shift) <= MAX_SHOWN_SHIFT else 0
        r["shown"] = r["tick"] + r["shift"]
        r["keys_lead"] = lead


def shown_lead(rows):
    """keys_tick minus the shown tick, the same on every row with a keys_tick; None without any."""
    return rows[0]["keys_lead"] if rows else None


def shown_shifts(rows):
    """How far the shown tick was from the demo tick, over the rows played: {shift: rows}."""
    return Counter(r["shift"] for r in rows if r["paused"] == "0" and r["skipping"] == "0")


def load_frames(path):
    """hud-frames.csv: one row per frame in slow motion."""
    with open(path, newline="", encoding="utf-8") as handle:
        return [r for r in csv.DictReader(handle) if None not in r.values() and None not in r]


def mark_settled(rows):
    """Marks rows within SETTLE_TICKS of a seek (the log jumping back, or ahead by more than SEEK_TICKS)."""
    last_seek = None
    previous = None
    for r in rows:
        tick = r["tick"]
        if previous is None or tick < previous or tick - previous > SEEK_TICKS or r["skipping"] == "1":
            last_seek = tick
        previous = tick
        r["settled"] = last_seek is None or tick - last_seek > SETTLE_TICKS


def speed_tolerance(reference_speed, source):
    share = 0.03 if source == "delta" else 0.01
    return max(1.0, share * reference_speed)


def speed_matches(game_speed, source, reference_rows):
    return any(
        ref is not None and abs(game_speed - ref.speed) <= speed_tolerance(ref.speed, source) for ref in reference_rows
    )


def find_offset(rows, reference):
    """The offset (server tick = demo tick + offset) that matches the most networked speeds exactly.

    Only rows where the player moves count: a player standing still (a paused match, freeze time) matches every
    offset. None when the log has too little movement to tell.
    """
    sample = [
        r for r in rows
        if r["speed_source"] == "networked" and r["paused"] == "0" and r["skipping"] == "0" and float(r["speed"]) > 1
    ]
    if len(sample) < MIN_SAMPLE:
        return None, 0.0
    sample = sample[:: max(1, len(sample) // 1500)]
    best = (None, 0)
    for offset in range(-MAX_OFFSET, MAX_OFFSET + 1):
        hits = 0
        for r in sample:
            ref = reference.get(r["steamid"], r["shown"] + offset)
            if ref is not None and speed_matches(float(r["speed"]), "networked", [ref]):
                hits += 1
        if hits > best[1]:
            best = (offset, hits)
    return best[0], best[1] / len(sample)


def find_key_offset(rows, reference, speed_offset):
    """The offset at which the movement keys (W/A/S/D) agree best, searched around the speed's.

    Only rows with input data and a movement key held count. None when there are too few.
    """
    sample = [
        r for r in rows
        if r["paused"] == "0" and r["skipping"] == "0" and r["settled"] and r.get("buttons_valid", "1") == "1"
        and int(r["buttons"]) & MOVEMENT_BITS
    ]
    if len(sample) < MIN_SAMPLE:
        return None
    sample = sample[:: max(1, len(sample) // 3000)]
    best = (None, None)
    for offset in range(speed_offset - MAX_KEY_SHIFT, speed_offset + MAX_KEY_SHIFT + 1):
        differing = 0  # movement bits that differ: fewer is better
        for r in sample:
            ref = reference.get(r["steamid"], r["shown"] + offset)
            if ref is not None:
                differing += bin((int(r["buttons"]) ^ ref.buttons) & MOVEMENT_BITS).count("1")
        if best[1] is None or differing < best[1]:
            best = (offset, differing)
    return best[0]


def window(reference, steamid, tick, radius):
    return [reference.get(steamid, tick + d) for d in range(-radius, radius + 1)]


def speed_accuracy(speed, threshold):
    """"accurate", "borderline" or "moving": a port of HudSpeedAccuracyFor (hud_weapon.h)."""
    if speed > threshold + THRESHOLD_SLACK:
        return "moving"
    return "borderline" if speed >= threshold - THRESHOLD_SLACK else "accurate"


def near_band_edge(speed, threshold, tolerance):
    """True when a speed is within the tolerance of either edge of the borderline band, so it may read either way."""
    return any(abs(speed - (threshold + d)) <= tolerance for d in (-THRESHOLD_SLACK, THRESHOLD_SLACK))


def reference_verdict(ref, threshold):
    """The shot verdict the reference gives at one tick, as the HUD names it (hud_shots.cpp)."""
    if ref.airborne:
        return "in_air"
    return speed_accuracy(ref.speed, threshold)


def is_reference_accurate(ref, limits):
    """On the ground and clearly under its own limit (not borderline); None when that can't be told (no row, or no
    measured limit)."""
    if ref is None or ref.airborne is None:
        return None
    limit = reference_limit(ref, limits)
    if limit is None:
        return None
    return not ref.airborne and speed_accuracy(ref.speed, limit) == "accurate"


def reference_timing(reference, steamid, tick, verdict, limits):
    """The shot row's ticks for a burst whose first shot the reference has on this tick, worked out from the
    reference alone (hud_shots.cpp's rules): for an accurate shot, how long the player had been accurate; else ticks
    until accurate, or KEPT_MOVING. None when the reference can't tell."""
    if verdict == "accurate":
        t = tick
        while tick - t < MAX_ACCURATE_WALK:
            state = is_reference_accurate(reference.get(steamid, t - 1), limits)
            if state is None:
                return None
            if not state:
                return tick - t
            t -= 1
        return None
    for u in range(tick + 1, tick + LATE_STOP_TICKS + 1):
        state = is_reference_accurate(reference.get(steamid, u), limits)
        if state is None:
            return None
        if state:
            return u - tick
    return KEPT_MOVING


def timing_text(verdict, ticks, interval=TICK_INTERVAL, tagged=False):
    """What the shot row should say for its ticks: a port of HudFormatShotTiming (hud_shots.cpp). tagged: the stop was
    a hit's (HudShotSummary::isStopFromHit)."""
    def milliseconds(t):
        return math.floor(t * interval * 1000 + 0.5)

    if verdict == "accurate":
        how = "tagged" if tagged else "stopped"
        if ticks < 0:
            return ""
        if ticks == 0:
            return f"{how} just before"
        if milliseconds(ticks) >= 1000:
            return f"{how} {ticks * interval:.1f} s before"
        return f"{how} {milliseconds(ticks)} ms before"
    if verdict in ("unknown", "borderline"):
        return ""
    if ticks == KEPT_MOVING:
        return "no stop within 0.5 s"
    return f"{milliseconds(ticks)} ms too early" if ticks > 0 else ""


def shown_units(value):
    """A speed or limit as the panel prints it (HudShownUnits)."""
    return math.floor(value + 0.5)


def near_rounding(value, logged_step=0.0005):
    """True when a value logged to 3 decimals is too close to x.5 to tell which way the HUD rounded it."""
    return abs((value + 0.5) - round(value + 0.5)) <= logged_step


def ground_state(value):
    """A log's on_ground: True, False, or None when the HUD didn't know (-1, measurement spec G5)."""
    return None if value in ("-1", "") else value != "0"


def expected_panel_text(shows_threshold, on_ground, speed, threshold):
    """(word, line under it) for what the panel shows: ports of HudLiveStateFor and HudFormatLimitDistance. The line
    is the difference of the two numbers on screen. on_ground None: unknown."""
    if not shows_threshold:
        return "no_limit", "no accuracy limit"
    if on_ground is None:
        return "unknown", "ground state unknown"
    if not on_ground:
        return "in_air", "no accuracy in the air"
    accuracy = speed_accuracy(speed, threshold)
    if accuracy == "accurate":
        under = shown_units(threshold) - shown_units(speed)
        return "accurate", f"{under} under limit" if under >= 1 else "just under limit"
    if accuracy == "borderline":
        return "borderline", "may be inaccurate"
    over = shown_units(speed) - shown_units(threshold)
    return "moving", f"{over} over limit" if over >= 1 else "just over limit"


def panel_text_matches(word, line, shows_threshold, on_ground, speed, threshold):
    """(ok, expected word, expected line). A speed logged right at a rounding boundary, or at an edge of the
    borderline band, matches either way."""
    expected = expected_panel_text(shows_threshold, on_ground, speed, threshold)
    if (word, line) == expected:
        return True, *expected
    if near_rounding(speed) or near_band_edge(speed, threshold, 0.0005):
        for nudge in (-0.001, 0.001):
            if (word, line) == expected_panel_text(shows_threshold, on_ground, speed + nudge, threshold):
                return True, *expected
    return False, *expected


def compare_timing(rows, reference, offset, shots, limits, tallies, mismatches):
    """The shot row's timing (hud-ticks.csv's burst_* and timing_* columns) against the reference's, per burst."""
    bursts = {}
    for r in rows:
        if r["burst_tick"] in ("", "-1"):
            continue
        key = (r["steamid"], int(r["burst_tick"]))
        if key not in bursts:
            # The burst counts only if its first shot was on a tick the log checks. Its tick on the shown clock of
            # the frame that took it, as the row's shots (add_shown_ticks).
            bursts[key] = {"counted": r["paused"] == "0" and r["skipping"] == "0" and r["settled"],
                           "shift": r.get("shift", 0)}
        bursts[key].update(verdict=r["burst_verdict"], ticks=int(r["timing_ticks"]), text=r["timing_text"],
                           by_hit=r.get("burst_by_hit") == "1")

    for (steamid, demo_tick), b in sorted(bursts.items()):
        if not b["counted"]:
            continue
        verdict, ticks = b["verdict"], b["ticks"]
        pending = verdict != "accurate" and ticks == TIMING_PENDING
        if not pending:
            expected = timing_text(verdict, ticks, tagged=b["by_hit"])
            ok = b["text"] == expected
            tallies["timing text"].add(ok, ok)
            if not ok and len(mismatches["timing text"]) < 10:
                mismatches["timing text"].append(f"demo tick {demo_tick}: '{b['text']}' for {verdict} {ticks} ticks, "
                                                 f"expected '{expected}'")
        if pending or (verdict == "accurate" and ticks < 0) or verdict == "unknown" or ticks == TIMING_UNKNOWN \
                or shots is None:
            continue

        tick = demo_tick + b["shift"] + offset
        candidates = [t for t in shots.get(steamid, []) if abs(t - tick) <= SHOT_TOLERANCE]
        if not candidates:
            continue  # "shots real" counts it
        ref_tick = min(candidates, key=lambda t: (abs(t - tick), t))
        ref_verdict = reference_shot_verdict(reference, steamid, ref_tick, limits)
        if ref_verdict is None:
            continue
        if ref_verdict != verdict:
            continue  # "shot verdict" counts it
        expected = reference_timing(reference, steamid, ref_tick, verdict, limits)
        if expected is None:
            continue
        if KEPT_MOVING in (ticks, expected):
            other = expected if ticks == KEPT_MOVING else ticks
            strict = ticks == expected
            ok = strict or other >= LATE_STOP_TICKS - JITTER + 1
        else:
            strict = ticks == expected
            ok = abs(ticks - expected) <= JITTER
        tallies["shot timing"].add(ok, strict)
        if not ok and len(mismatches["shot timing"]) < 10:
            mismatches["shot timing"].append(f"server tick {tick}: HUD {verdict} {ticks} ticks ('{b['text']}'), "
                                             f"reference {expected} (its shot on {ref_tick})")
        # Whose stop: the reference's accurate stretch starts on a drop of its modifier (a hit) or not.
        if ok and verdict == "accurate" and expected >= 0 and "burst_by_hit" in rows[0]:
            ref_by_hit = reference_hit(reference, steamid, ref_tick - expected)
            if ref_by_hit is not None:
                same = b["by_hit"] == ref_by_hit
                tallies["hit stop"].add(same, same)
                if not same and len(mismatches["hit stop"]) < 10:
                    mismatches["hit stop"].append(
                        f"server tick {tick}: HUD '{b['text']}', reference stretch from {ref_tick - expected} "
                        f"{'starts' if ref_by_hit else 'does not start'} on a hit")


def compare_glide(frames, settled_ticks, reference, offset, limits, tallies, mismatches):
    """Slow motion: each frame's drawn speed against the reference's speeds of the tick before and the tick shown."""
    last = {}
    for f in frames:
        if f["paused"] != "0" or int(f["demo_tick"]) not in settled_ticks:
            continue
        steamid, demo_tick = f["steamid"], int(f["demo_tick"])
        tick = demo_tick + offset
        fraction = float(f["tick_fraction"])
        drawn = float(f["drawn_speed"])
        previous = reference.get(steamid, tick - 1)
        current = reference.get(steamid, tick)
        if previous is None or current is None or not current.alive or not previous.alive:
            continue
        low, high = sorted((previous.speed, current.speed))
        tolerance = speed_tolerance(high, "networked")
        problems = []
        if not 0 <= fraction <= 1:
            problems.append(f"fraction {fraction}")
        if (steamid, demo_tick) in last and fraction < last[(steamid, demo_tick)]:
            problems.append(f"fraction went back to {fraction} from {last[(steamid, demo_tick)]}")
        last[(steamid, demo_tick)] = fraction
        blend = float(f["previous_speed"]) + (float(f["speed"]) - float(f["previous_speed"])) * min(max(fraction, 0), 1)
        if abs(drawn - blend) > 0.01:
            problems.append(f"drawn {drawn:.3f} isn't the blend {blend:.3f}")
        if not low - tolerance <= drawn <= high + tolerance:
            problems.append(f"drawn {drawn:.1f} outside the reference's {low:.1f}-{high:.1f}")
        limit = reference_limit(current, limits)
        if f["shows_threshold"] == "1" and limit is not None and current.airborne is not None:
            word = "in_air" if current.airborne else speed_accuracy(drawn, limit)
            if f.get("on_ground") == "-1":
                word = "unknown"
            # The word is the drawn speed against the limit, so only the limit's tolerance (and the log's 3 decimals)
            # can put it on the other side of an edge of the borderline band, 0.1 u/s wide.
            edge = LIMIT_TOLERANCE + 0.0005
            sides = {speed_accuracy(drawn + d, limit) for d in (-edge, edge)}
            near = not current.airborne and near_band_edge(drawn, limit, edge)
            if word != f["live_state"] and not (near and f["live_state"] in sides):
                problems.append(f"word {f['live_state']} at {drawn:.1f}, reference {word} against {limit:.1f}")
        if "distance_text" in f and f["threshold"]:
            ok, word, line = panel_text_matches(f["live_state"], f["distance_text"], f["shows_threshold"] == "1",
                                                ground_state(f["on_ground"]), drawn, float(f["threshold"]))
            if not ok:
                problems.append(f"text {f['live_state']} '{f['distance_text']}', expected {word} '{line}'")
        tallies["glide"].add(not problems, not problems)
        if problems and len(mismatches["glide"]) < 10:
            mismatches["glide"].append(f"demo tick {demo_tick} at {fraction:.2f}: " + "; ".join(problems))


def load_undrawn(path):
    """hud-undrawn.csv: the ticks the game drew no frame on, with the keys the lanes show for them (G13)."""
    rows = load_frames(path)
    for r in rows:
        r["tick"] = int(r["demo_tick"])
    return rows


def compare_undrawn(undrawn, reference, key_offset, tallies, mismatches, lead=None):
    """The keys filled in for undrawn ticks, against the reference's at the keys' own offset. lead: the log's keys_tick
    minus its shown tick (shown_lead), to line them up by their keys_tick as the log's rows are."""
    missing = 0
    for r in undrawn:
        if r["buttons_valid"] != "1":
            missing += 1
            continue
        shown = r["tick"]
        if lead is not None and r.get("keys_tick", "") not in ("", "-1") and                 abs(int(r["keys_tick"]) - lead - r["tick"]) <= MAX_SHOWN_SHIFT:
            shown = int(r["keys_tick"]) - lead
        key_tick = shown + key_offset
        ref = reference.get(r["steamid"], key_tick)
        if ref is None or not ref.alive:
            continue
        near = [x for x in window(reference, r["steamid"], key_tick, JITTER) if x is not None]
        buttons = int(r["buttons"])
        ok = strict = True
        for bit in [*BUTTON_BITS.values(), FIRE_BIT]:
            game_bit = bool(buttons & bit)
            ok &= any(bool(x.buttons & bit) == game_bit for x in near)
            strict &= bool(ref.buttons & bit) == game_bit
        tallies["filled keys"].add(ok, strict)
        if not ok and len(mismatches["filled keys"]) < 10:
            mismatches["filled keys"].append(f"demo tick {r['tick']}: HUD keys {buttons:#x}, reference {ref.buttons:#x}")
    return missing


def watched_stretches(rows):
    """The stretches of demo ticks the log watched, as the first-shot tally counts them (HudFirstShotTally::Watch):
    frames at most WATCH_GAP_TICKS apart, not fast-forwarding. Sorted [(first, last)]."""
    stretches = []
    previous = None
    for r in rows:
        tick = r["tick"]
        if r["skipping"] == "1":
            previous = None
            continue
        if previous is not None and 0 <= tick - previous <= WATCH_GAP_TICKS and stretches:
            stretches[-1][1] = max(stretches[-1][1], tick)
        else:
            stretches.append([tick, tick])
        previous = tick
    merged = []
    for first, last in sorted(stretches):
        if merged and first <= merged[-1][1] + 1:
            merged[-1][1] = max(merged[-1][1], last)
        else:
            merged.append([first, last])
    return [tuple(x) for x in merged]


def is_watched(stretches, first, last):
    """Every tick from first to last is in one stretch."""
    i = bisect.bisect_right(stretches, (first, math.inf)) - 1
    return i >= 0 and stretches[i][0] <= first and stretches[i][1] >= last


def load_rounds(path):
    """The reference's round starts (tools/reference -rounds): sorted server ticks."""
    with open(path, newline="", encoding="utf-8") as handle:
        return sorted(int(r["tick"]) for r in csv.DictReader(handle))


def compare_rounds(rows, rounds, offset, tallies, mismatches):
    """The HUD's round counter changes (hud-ticks.csv "round") against the reference's round starts."""
    if not rows or "round" not in rows[0]:
        return
    starts = [t - offset for t in rounds]  # demo ticks
    changes = []
    previous = None
    for r in rows:
        if previous is not None and r["skipping"] == "0" and 0 <= r["tick"] - previous["tick"] <= WATCH_GAP_TICKS \
                and previous["round"] not in ("", "-1") and r["round"] not in ("", "-1") \
                and r["round"] != previous["round"]:
            changes.append((previous["tick"], r["tick"]))
        previous = r if r["skipping"] == "0" else None
    for before, after in changes:
        ok = any(before - ROUND_TOLERANCE <= s <= after + ROUND_TOLERANCE for s in starts)
        tallies["round"].add(ok, any(before < s <= after for s in starts))
        if not ok and len(mismatches["round"]) < 10:
            mismatches["round"].append(f"HUD round changed between demo ticks {before} and {after}, no reference "
                                       "round start there")
    stretches = watched_stretches(rows)
    for s in starts:
        # Only starts the log watched across, with room either side.
        if not is_watched(stretches, s - ROUND_TOLERANCE - 1, s + ROUND_TOLERANCE + 1):
            continue
        ok = any(before - ROUND_TOLERANCE <= s <= after + ROUND_TOLERANCE for before, after in changes)
        tallies["round"].add(ok, any(before < s <= after for before, after in changes))
        if not ok and len(mismatches["round"]) < 10:
            mismatches["round"].append(f"reference round start at demo tick {s}, the HUD's counter didn't change")


def load_tally_shots(path):
    """hud-shots.csv: every shot the first-shot tally took, as it took it (G12)."""
    rows = load_frames(path)
    for r in rows:
        r["tick"] = int(r["demo_tick"])
    return rows


def tally_records(shot_rows):
    """What the tally keeps, per player: replays hud-shots.csv's added / replaced / duplicate decisions.
    {steamid: [row, ...]} in tick order."""
    kept = defaultdict(list)
    for r in shot_rows:
        records = kept[r["steamid"]]
        if r["record"] == "added":
            records.append(r)
        elif r["record"] == "replaced":
            near = [x for x in records if abs(x["tick"] - r["tick"]) <= 2]
            if near:
                records.remove(min(near, key=lambda x: abs(x["tick"] - r["tick"])))
            records.append(r)
    return {steamid: sorted(records, key=lambda x: x["tick"]) for steamid, records in kept.items()}


def find_demo_offset(shot_rows, shots, fallback):
    """The offset for what the HUD keeps on the demo's own tick counter (the first-shot tally, its round counter): the
    one that puts the most tally shots on a reference shot's tick, searched within MAX_KEY_SHIFT of the speed's
    (fallback). At 1x the two are the same; at fast playback the state shown trails the counter (add_shown_ticks), so
    the speed's offset is off by that much for the counter (MM_1 at 4x: -2 against -1). fallback with too few shots."""
    differences = Counter()
    counted = 0
    for steamid, records in tally_records(shot_rows).items():
        expected = shots.get(steamid, [])
        for r in records:
            counted += 1
            low = bisect.bisect_left(expected, r["tick"] + fallback - MAX_KEY_SHIFT)
            high = bisect.bisect_right(expected, r["tick"] + fallback + MAX_KEY_SHIFT)
            for tick in expected[low:high]:
                differences[tick - r["tick"]] += 1
    if counted < MIN_SAMPLE // 2 or not differences:
        return fallback
    return max(differences, key=lambda d: (differences[d], d == fallback))


def reference_verdicts(reference, steamid, tick, limits):
    """The verdicts the reference allows for a shot on this server tick: the set over JITTER ticks either side, so a
    shot next to a change may read either way. None when it can't tell (no row, no measured limit)."""
    verdicts = {reference_shot_verdict(reference, steamid, tick + d, limits) for d in range(-JITTER, JITTER + 1)}
    return None if None in verdicts else verdicts


def compare_tally_shots(shot_rows, stretches, reference, shots, offset, limits, tallies, mismatches, unmeasured):
    """Every player's shots in the first-shot tally against the reference's, in the stretches the log watched."""
    kept = tally_records(shot_rows)
    server_stretches = [(a + offset, b + offset) for a, b in stretches]

    def inside(tick):
        return is_watched(server_stretches, tick - SHOT_TOLERANCE, tick + SHOT_TOLERANCE)

    for steamid in sorted(set(kept) | set(shots)):
        game = []
        for r in kept.get(steamid, []):
            game += [r] * max(1, int(r["shots"] or 1))
        game_ticks = [r["tick"] + offset for r in game]
        expected = shots.get(steamid, [])
        pairs = match_shots(game_ticks, expected)
        paired_game = {i for i, _ in pairs}
        paired_reference = {j for _, j in pairs}
        same = {(i, j) for i, j in pairs if game_ticks[i] == expected[j]}
        for j, tick in enumerate(expected):
            ref = reference.get(steamid, tick)
            if not inside(tick) or ref is None or not ref.alive:
                continue
            found = j in paired_reference
            tallies["tally found"].add(found, any(jj == j for _, jj in same))
            if not found and len(mismatches["tally found"]) < 10:
                mismatches["tally found"].append(f"server tick {tick}: player {steamid}'s reference shot not in the "
                                                 "tally")
        for i, tick in enumerate(game_ticks):
            if not inside(tick):
                continue
            real = i in paired_game
            tallies["tally real"].add(real, any(ii == i for ii, _ in same))
            if not real and len(mismatches["tally real"]) < 10:
                mismatches["tally real"].append(f"server tick {tick}: player {steamid}'s tally shot "
                                                f"({game[i]['source']}) not in the reference")
        checked = set()
        for i, j in pairs:
            r = game[i]
            if id(r) in checked or not inside(game_ticks[i]):
                continue
            checked.add(id(r))
            ref_tick = expected[j]
            ref = reference.get(steamid, ref_tick)
            if ref is None:
                continue
            if r["speed"] != "":
                near = window(reference, steamid, ref_tick, JITTER)
                ok = speed_matches(float(r["speed"]), "networked", near)
                tallies["tally speed"].add(ok, speed_matches(float(r["speed"]), "networked", [ref]))
                if not ok and len(mismatches["tally speed"]) < 10:
                    mismatches["tally speed"].append(f"server tick {ref_tick}: player {steamid}'s tally speed "
                                                     f"{float(r['speed']):.1f} ({r['source']}), reference {ref.speed:.1f}")
            if r["verdict"] == "unknown":
                unmeasured["tally unknown"] = unmeasured.get("tally unknown", 0) + 1
                continue
            verdicts = reference_verdicts(reference, steamid, ref_tick, limits)
            if verdicts is None:
                unmeasured["shots"] += 1
                continue
            if len(verdicts) != 1:
                continue
            ok = r["verdict"] in verdicts
            tallies["tally verdict"].add(ok, ok)
            if not ok and len(mismatches["tally verdict"]) < 10:
                mismatches["tally verdict"].append(f"server tick {ref_tick}: player {steamid}'s tally {r['verdict']} "
                                                   f"({r['source']}), reference {verdicts.pop()} at {ref.speed:.1f}")


def expected_bursts(reference, steamid, shot_ticks, starts, stretches, offset, limits, unknown_ticks=(),
                    weapons=None):
    """The bursts the tally should count for one player from the reference alone, in demo ticks:
    [(first tick, round index, possible verdicts, possible "counts" values)].

    A burst is shots in one round (round index: the last reference round start at or before the shot) fired before
    the gun recovered from the one before (the burst rule, RecoveryClock). It counts when the gun's window before its
    first shot (recovery_window_ticks) was watched. Where the HUD's tick may differ by a tick from the reference's (a
    shot a tick from recovering, a watched stretch beginning right there), either answer is allowed. unknown_ticks:
    demo ticks where the tally judged this player's shot "unknown" (ground state or speed not known, G5): such a first
    shot isn't counted. weapons: load_weapon_recovery()."""
    weapons = load_weapon_recovery() if weapons is None else weapons
    rule = reference_burst_starts(reference, steamid, shot_ticks, weapons)
    bursts = []
    previous = None
    for server_tick in shot_ticks:
        tick = server_tick - offset
        round_index = bisect.bisect_right(starts, tick) - 1
        same_round = previous is not None and previous[1] == round_index
        previous = (tick, round_index)
        start, window, nearby = rule[server_tick]
        if same_round and start == "continues" and "starts" not in nearby:
            continue
        maybe_continuation = same_round and (start == "continues" or "continues" in nearby)
        verdicts = reference_verdicts(reference, steamid, server_tick, limits) or {"accurate", "borderline", "moving",
                                                                                    "in_air"}
        counted = {is_watched(stretches, tick - window + d, tick) for d in (-JITTER, 0, JITTER)}
        if maybe_continuation:
            counted.add(False)
        if any(abs(u - tick) <= SHOT_TOLERANCE for u in unknown_ticks):
            counted = {False}
        bursts.append((tick, round_index, verdicts, counted))
    return bursts


def compare_first_shots(rows, reference, shots, rounds, offset, limits, tallies, mismatches, shot_rows=None):
    """The panel's first-shot count (hud-ticks.csv round_* / demo_* / partial_round) against what the reference's
    shots, verdicts and round starts give for the watched stretches, on each tick of the log. shot_rows: hud-shots.csv,
    for the shots the tally judged unknown."""
    if not rows or "round_total" not in rows[0]:
        return
    starts = [t - offset for t in rounds]
    stretches = watched_stretches(rows)
    unknown = defaultdict(list)
    for steamid, records in tally_records(shot_rows or []).items():
        unknown[steamid] = [r["tick"] for r in records if r["verdict"] == "unknown"]
    cache = {}
    for r in rows:
        if r["paused"] != "0" or r["skipping"] != "0" or r["alive"] != "1" or r["shows_threshold"] != "1":
            continue
        # The count of the state on screen, by the tick it shows (add_shown_ticks): the tally files each shot on its own
        # tick through a steady lead, the same clock. By the demo tick, a frame during a state stall at 4x (5 ticks
        # behind) read as missing the burst it hadn't shown yet (Nuke, 4 Nov 2026).
        steamid, tick = r["steamid"], r["shown"]
        if steamid not in cache:
            cache[steamid] = expected_bursts(reference, steamid, shots.get(steamid, []), starts, stretches, offset,
                                             limits, unknown[steamid])
        bursts = cache[steamid]
        round_index = bisect.bisect_right(starts, tick) - 1
        # Too close to a shot or a round start to say which side of it the tick is.
        if any(abs(b[0] - tick) <= SHOT_TOLERANCE for b in bursts) or                 any(abs(s - tick) <= ROUND_TOLERANCE for s in starts):
            continue
        low = {"round_total": 0, "round_accurate": 0, "demo_total": 0, "demo_accurate": 0}
        high = dict(low)
        for first, b_round, verdicts, counted in bursts:
            if first > tick:
                break
            if True not in counted:
                continue
            # A borderline burst, like an unknown one, is left out of the counts.
            if verdicts == {"borderline"}:
                continue
            certain = counted == {True}
            accurate_low = certain and verdicts == {"accurate"}
            accurate_high = "accurate" in verdicts
            scopes = ["demo"] + (["round"] if b_round == round_index else [])
            for scope in scopes:
                low[f"{scope}_total"] += certain and "borderline" not in verdicts
                high[f"{scope}_total"] += 1
                low[f"{scope}_accurate"] += accurate_low
                high[f"{scope}_accurate"] += accurate_high
        problems = [f"{name} {r[name]} not in {low[name]}-{high[name]}" for name in low
                    if not low[name] <= int(r[name]) <= high[name]]
        # Not partial when the round's start was watched across and everything since, or everything since a tick
        # of its freeze time, when nobody can shoot (a seek to the round start lands there).
        if round_index >= 0 and r["round"] not in ("", "-1"):
            start = starts[round_index]
            complete = {is_watched(stretches, start - 1 + d, tick) for d in (-ROUND_TOLERANCE, ROUND_TOLERANCE)}
            i = bisect.bisect_right(stretches, (tick, math.inf)) - 1
            if i >= 0 and stretches[i][0] >= start and stretches[i][1] >= tick:
                first = stretches[i][0]
                freeze = [reference.get(steamid, first + offset + d) for d in (0, ROUND_TOLERANCE)]
                if all(x is not None and x.freezetime for x in freeze):
                    complete = {True}
                elif any(x is not None and x.freezetime for x in freeze):
                    complete = {True, False}
            if len(complete) == 1 and (r["partial_round"] == "1") == complete.pop():
                problems.append(f"partial_round {r['partial_round']}")
        ok = not problems
        tallies["first shots"].add(ok, ok)
        if not ok and len(mismatches["first shots"]) < 10:
            mismatches["first shots"].append(f"demo tick {tick}: " + ", ".join(problems))


def match_shots(game_ticks, reference_ticks):
    """Pairs each HUD shot with the nearest unpaired reference shot within SHOT_TOLERANCE, in tick order.

    Both lists are sorted server ticks (a tick repeats for several shots). Returns [(game index, reference index)].
    """
    pairs = []
    used = set()
    for i, tick in enumerate(game_ticks):
        best = None
        for j in range(bisect.bisect_left(reference_ticks, tick - SHOT_TOLERANCE), len(reference_ticks)):
            ref_tick = reference_ticks[j]
            if ref_tick > tick + SHOT_TOLERANCE:
                break
            if j not in used and (best is None or abs(ref_tick - tick) < abs(reference_ticks[best] - tick)):
                best = j
        if best is not None:
            used.add(best)
            pairs.append((i, best))
    return pairs


def compare_shots(shot_rows, eligible_ticks, reference, shots, tallies, mismatches, limits=None, unmeasured=None):
    """The shot checks for one log. shot_rows: {steamid: [(server tick, verdict, threshold), ...]}, one per shot;
    eligible_ticks: {steamid: {server tick: threshold}} where the HUD showed a gun and the tick counts. limits: the
    reference's own thresholds (load_limits); None judges the reference with the HUD's threshold, as before G1."""
    for steamid, ticks in eligible_ticks.items():
        # Shots count only when their whole matching window lies in a stretch the log covers: at the edge of a log, a
        # seek or a knife-out stretch, the partner could be just outside. The log has a row per frame, not per tick,
        # so a stretch may skip a few ticks. The matching itself uses every shot, so such a partner still pairs.
        starts, ends = [], []
        for tick in sorted(ticks):
            if ends and tick - ends[-1] <= MAX_ROW_GAP:
                ends[-1] = tick
            else:
                starts.append(tick)
                ends.append(tick)

        def inside(tick):
            span = bisect.bisect_right(starts, tick - SHOT_TOLERANCE) - 1
            return span >= 0 and tick + SHOT_TOLERANCE <= ends[span]

        game = sorted(shot_rows.get(steamid, []))
        expected = shots.get(steamid, [])
        pairs = match_shots([g[0] for g in game], expected)
        paired_game = {i for i, _ in pairs}
        paired_reference = {j for _, j in pairs}
        same_tick = [(i, j) for i, j in pairs if game[i][0] == expected[j]]
        same_tick_game = {i for i, _ in same_tick}
        same_tick_reference = {j for _, j in same_tick}

        for j, tick in enumerate(expected):
            if not inside(tick):
                continue
            found = j in paired_reference
            tallies["shots found"].add(found, j in same_tick_reference)
            if not found and len(mismatches["shots found"]) < 10:
                mismatches["shots found"].append(f"server tick {tick}: reference shot, none in the HUD")
        for i, (tick, _, _) in enumerate(game):
            if not inside(tick):
                continue
            real = i in paired_game
            tallies["shots real"].add(real, i in same_tick_game)
            if not real and len(mismatches["shots real"]) < 10:
                mismatches["shots real"].append(f"server tick {tick}: HUD shot, none in the reference")

        for i, j in pairs:
            tick, verdict, threshold = game[i]
            if not inside(tick):
                continue
            ref_tick = expected[j]
            ref = reference.get(steamid, ref_tick)
            if ref is None or ref.airborne is None:
                continue
            around = [x for x in window(reference, steamid, ref_tick, JITTER) if x is not None]
            if limits is not None:
                verdicts = reference_verdicts(reference, steamid, ref_tick, limits)
                if verdicts is None:
                    unmeasured["shots"] += 1
                    continue
                threshold = reference_shot_limit(reference, steamid, ref_tick, limits)
            else:
                verdicts = {reference_verdict(x, threshold) for x in around}
            if len(verdicts) != 1:
                continue
            if verdict == "unknown":
                unmeasured["unknown"] += 1
                continue
            tallies["shot verdict"].add(verdict in verdicts, verdict == reference_verdict(ref, threshold))
            if verdict not in verdicts and len(mismatches["shot verdict"]) < 10:
                mismatches["shot verdict"].append(
                    f"server tick {ref_tick}: HUD {verdict}, reference {reference_verdict(ref, threshold)} "
                    f"(speed {ref.speed:.1f}, threshold {threshold:.1f}, airborne {int(ref.airborne)})"
                )


def compare(rows, reference, offset, key_offset, shots=None, limits=None, hurts=None):
    """Tallies every check for one log. key_offset None skips the keys; shots None skips the shot checks. limits: the
    reference's own thresholds (load_limits); None judges the reference with the HUD's threshold and skips the limit
    check. hurts: the player_hurt events (load_hurts); None skips the hit cause check."""
    tallies = {name: Tally() for name in CHECKS}
    unmeasured = {"ticks": 0, "shots": 0, "unknown": 0}
    scope = Tally()
    spikes = []
    mismatches = defaultdict(list)
    has_button_validity = bool(rows) and "buttons_valid" in rows[0]
    has_shots = shots is not None and bool(rows) and "shots" in rows[0]
    shot_rows = defaultdict(list)
    eligible_ticks = defaultdict(dict)
    eligible = 0
    has_hits = bool(rows) and "is_hit" in rows[0]
    game_hits = set()      # (steamid, server tick) the HUD marked
    reference_drops = []   # (steamid, server tick) of the reference's drops on ticks the log checks

    for r in rows:
        if r["paused"] != "0" or r["skipping"] != "0" or r["alive"] != "1" or not r["settled"]:
            continue
        steamid, tick = r["steamid"], r["shown"] + offset
        # Shots before the reference-row test: the parser now and then reads two ticks in one frame and has no row
        # for the first, and a shot the HUD shows on that tick still has its partner a tick away.
        limit = number(r["threshold"])
        # The limit the tick's shots were judged by: the tick before's (shot_threshold, logs since 4 Nov 2026).
        shot_limit = number(r["shot_threshold"]) if "shot_threshold" in r else \
            (limit if r["shows_threshold"] == "1" else None)
        if has_shots and r["shows_threshold"] == "1" and limit is not None:
            eligible_ticks[steamid][tick] = limit
        if has_shots and "shot_ticks" in r:
            # Each shot on its own tick, which can be before the row's when the game skipped ticks (logs since G15).
            if shot_limit is not None:
                eligible_ticks[steamid].setdefault(tick, shot_limit)
            for entry in r["shot_ticks"].split():
                shot_tick, verdict = entry.split(":")
                # On the row's shown clock: the HUD logs a shot as the frame's demo tick minus its ticks before
                # the tick shown.
                shot_rows[steamid].append((int(shot_tick) + r["shift"] + offset, verdict, shot_limit))
        elif has_shots and shot_limit is not None:
            eligible_ticks[steamid].setdefault(tick, shot_limit)
            for _ in range(int(r["shots"] or 0)):
                shot_rows[steamid].append((tick, r["shot_verdict"], shot_limit))

        if "live_state" in r and r["live_state"] and limit is not None:
            # At full speed the panel draws the tick's own speed; the per-frame blend is the glide check's.
            if float(r["timescale"] or 1) > 0.5:
                ok, word, line = panel_text_matches(r["live_state"], r["distance_text"], r["shows_threshold"] == "1",
                                                    ground_state(r["on_ground"]), float(r["speed"]), limit)
                tallies["panel text"].add(ok, ok)
                if not ok and len(mismatches["panel text"]) < 10:
                    mismatches["panel text"].append(f"tick {r['tick']}: HUD {r['live_state']} '{r['distance_text']}', "
                                                    f"expected {word} '{line}' at {float(r['speed']):.2f}")

        ref = reference.get(steamid, tick)
        if ref is None or not all(
            x is not None and x.alive for x in (reference.get(steamid, tick - d) for d in (0, 8, ALIVE_TICKS))
        ):
            continue
        eligible += 1

        if has_hits and reference_hit(reference, steamid, tick) is not None:
            if r["is_hit"] == "1":
                game_hits.add((steamid, tick))
                near_drops = [reference_hit(reference, steamid, tick + d) for d in range(-JITTER, JITTER + 1)]
                ok = any(near_drops)
                tallies["hits real"].add(ok, bool(reference_hit(reference, steamid, tick)))
                if not ok and len(mismatches["hits real"]) < 10:
                    mismatches["hits real"].append(f"tick {r['tick']} (server {tick}): HUD hit, no drop of the "
                                                   f"reference's modifier within {JITTER}")
                if hurts is not None:
                    events = hurts.get(steamid, [])
                    ok = any(tick - HIT_CAUSE_TICKS - JITTER <= t <= tick + JITTER for t in events)
                    strict = any(tick - HIT_CAUSE_TICKS <= t <= tick for t in events)
                    tallies["hit cause"].add(ok, strict)
                    if not ok and len(mismatches["hit cause"]) < 10:
                        mismatches["hit cause"].append(f"tick {r['tick']} (server {tick}): HUD hit, no player_hurt "
                                                       f"0-{HIT_CAUSE_TICKS} ticks before")
            if reference_hit(reference, steamid, tick):
                reference_drops.append((steamid, tick))

        near = window(reference, steamid, tick, JITTER)
        game_speed = float(r["speed"])
        source = r["speed_source"]
        if source in ("networked", "delta"):
            ok = speed_matches(game_speed, source, near)
            tallies["speed"].add(ok, speed_matches(game_speed, source, [ref]))
            if not ok and len(mismatches["speed"]) < 10:
                mismatches["speed"].append(f"tick {r['tick']}: HUD {game_speed:.1f} ({source}), reference {ref.speed:.1f}")
        # A spike is a speed the player didn't have: landing from a fall can be one (410 u/s on MM_1, in the
        # reference too), and the speed check judges that.
        if game_speed > SPIKE_SPEED and not speed_matches(game_speed, source, near):
            spikes.append(r["tick"])

        if r["shows_threshold"] == "1" and r.get("on_ground") == "-1":
            unmeasured["unknown ticks"] = unmeasured.get("unknown ticks", 0) + 1

        if r["shows_threshold"] == "1" and limit is not None and limits is not None:
            # The HUD's threshold against the reference's, away from weapon and scope switches.
            ref_limits = {reference_limit(x, limits) for x in window(reference, steamid, tick, JITTER + 2)}
            if None in ref_limits:
                unmeasured["ticks"] += 1
            elif len(ref_limits) == 1:
                ref_limit = ref_limits.pop()
                ok = abs(limit - ref_limit) <= LIMIT_TOLERANCE
                tallies["limit"].add(ok, ok)
                if not ok and len(mismatches["limit"]) < 10:
                    mismatches["limit"].append(f"tick {r['tick']}: HUD {limit:.2f}, reference {ref_limit:.2f} "
                                               f"(weapon {ref.weapon_def}, mode {ref.weapon_mode or '-'}, "
                                               f"scoped {int(ref.scoped)})")

        if r["shows_threshold"] == "1" and limit is not None:
            around = window(reference, steamid, tick, JITTER + 1)
            if limits is not None:
                ref_limits = [reference_limit(x, limits) for x in around]
            else:
                ref_limits = [limit] * len(around)
            if all(x is not None for x in around) and None not in ref_limits:
                states = {x.speed > (x_limit + THRESHOLD_SLACK) for x, x_limit in zip(around, ref_limits)}
                if len(states) == 1:
                    game_above = r["above_threshold"] == "1"
                    ref_limit = ref_limits[len(around) // 2]
                    tallies["threshold"].add(game_above in states,
                                             game_above == (ref.speed > (ref_limit + THRESHOLD_SLACK)))
                    if game_above not in states and len(mismatches["threshold"]) < 10:
                        mismatches["threshold"].append(
                            f"tick {r['tick']}: HUD {'above' if game_above else 'below'} {limit:.1f} at "
                            f"{game_speed:.1f}, reference {ref.speed:.1f} against {ref_limit:.1f}"
                        )

        around = window(reference, steamid, tick, JITTER + 2)
        definitions = {x.weapon_def for x in around if x is not None}
        if len(definitions) == 1 and ref.weapon_def and int(r["weapon_def"] or 0) > 0:
            ok = r["weapon_def"] == ref.weapon_def
            tallies["weapon"].add(ok, ok)
            if not ok and len(mismatches["weapon"]) < 10:
                mismatches["weapon"].append(f"tick {r['tick']}: HUD {r['weapon_def']}, reference {ref.weapon_def}")
            if r["is_scoped"] in ("0", "1"):
                game_scoped = r["is_scoped"] == "1"
                scope.add(any(x is not None and x.scoped == game_scoped for x in near), game_scoped == ref.scoped)

        # Within a tick, as the other checks: it used to skip 2 ticks either side of a jump or landing, which hid
        # TrueView putting both 2 ticks early (docs/validation.md finding 21).
        if r.get("on_ground") in ("0", "1") and ref.airborne is not None:
            around = window(reference, steamid, tick, JITTER)
            if all(x is not None for x in around):
                states = {not x.airborne for x in around}
                game_on_ground = r["on_ground"] == "1"
                tallies["ground"].add(game_on_ground in states, game_on_ground == (not ref.airborne))
                if game_on_ground not in states and len(mismatches["ground"]) < 10:
                    mismatches["ground"].append(
                        f"tick {r['tick']}: HUD {'on the ground' if game_on_ground else 'in the air'}, "
                        f"reference {'in the air' if ref.airborne else 'on the ground'}"
                    )

        if key_offset is None or (has_button_validity and r["buttons_valid"] != "1"):
            continue
        key_tick = r["shown"] + key_offset
        key_ref = reference.get(steamid, key_tick)
        if key_ref is None:
            continue
        key_near = window(reference, steamid, key_tick, JITTER)
        game_buttons = int(r["buttons"])
        for name, bit in {**BUTTON_BITS, "fire": FIRE_BIT}.items():
            game_bit = bool(game_buttons & bit)
            tallies[f"button {name}"].add(
                any(x is not None and bool(x.buttons & bit) == game_bit for x in key_near),
                bool(key_ref.buttons & bit) == game_bit,
            )

    for steamid, tick in reference_drops:
        ok = any((steamid, tick + d) in game_hits for d in range(-JITTER, JITTER + 1))
        tallies["hits found"].add(ok, (steamid, tick) in game_hits)
        if not ok and len(mismatches["hits found"]) < 10:
            mismatches["hits found"].append(f"server tick {tick}: the reference's modifier drops, no HUD hit within "
                                            f"{JITTER}")
    if has_shots:
        compare_shots(shot_rows, eligible_ticks, reference, shots, tallies, mismatches, limits, unmeasured)
    if rows and "burst_tick" in rows[0] and limits is not None:
        compare_timing(rows, reference, offset, shots, limits, tallies, mismatches)
    return {"eligible": eligible, "tallies": tallies, "scope": scope, "spikes": spikes, "mismatches": mismatches,
            "unmeasured": unmeasured}


def percent(value):
    return "    n/a" if value is None else f"{100 * value:6.2f}%"


def key_timing(lead):
    """(verdict, text) for the keys' offset minus the speed's; None when there was no key data."""
    if lead is None:
        return "no data", "no key data with a movement key held"
    if lead == 0:
        text = "keys and speed from the same tick"
    else:
        ticks = f"{abs(lead)} tick{'s' if abs(lead) != 1 else ''}"
        text = f"keys shown {ticks} {'ahead of' if lead > 0 else 'behind'} the speed"
    return ("PASS" if abs(lead) <= JITTER else "FAIL"), text


def check_lines(tallies, leads, spikes, scope, unmeasured=None):
    """The verdict and report lines for a set of tallies: "no data" when nothing could be checked."""
    lines = []
    failed = False
    any_data = False
    for name, target in CHECKS.items():
        tally = tallies[name]
        share = tally.share()
        if share is None:
            verdict = "no data"
        else:
            any_data = True
            verdict = "PASS" if share >= target else "FAIL"
            failed |= verdict == "FAIL"
        lines.append(f"  {name:<13} {verdict:<7} {percent(share)} of {tally.total:>6} (same tick only "
                     f"{percent(tally.strict_share())}), target {100 * target:.1f}%")

    distinct = sorted({lead for lead in leads if lead is not None})
    verdict, text = key_timing(max(distinct, key=abs) if distinct else None)
    if len(distinct) > 1:
        text += f" (leads seen: {', '.join(str(lead) for lead in distinct)})"
    failed |= verdict == "FAIL"
    lines.append(f"  {'key timing':<13} {verdict:<7} {text} (target within {JITTER})")
    lines.append(f"  {'scope':<13} {'info':<7} {percent(scope.share())} of {scope.total:>6}")
    if unmeasured is not None:
        lines.append(f"  {'unmeasured':<13} {'info':<7} {unmeasured['ticks']} ticks and {unmeasured['shots']} shots "
                     "not checked: no measured max speed for the weapon")
        if unmeasured.get("unknown") or unmeasured.get("unknown ticks") or unmeasured.get("tally unknown"):
            lines.append(f"  {'unknown':<13} {'info':<7} {unmeasured.get('unknown ticks', 0)} ticks, "
                         f"{unmeasured.get('unknown', 0)} shots and {unmeasured.get('tally unknown', 0)} tally shots "
                         "with the ground state or speed unknown, not in the verdict checks")

    failed |= bool(spikes)
    lines.append(f"  {'spikes':<13} {'PASS' if not spikes else 'FAIL':<7} {len(spikes)} ticks above "
                 f"{SPIKE_SPEED:.0f} u/s" + (f", first at tick {spikes[0]}" if spikes else ""))
    return ("FAIL" if failed else "PASS" if any_data else "no data"), lines


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("reference", type=Path, help="CSV written by tools/reference")
    parser.add_argument("game", type=Path, nargs="+", help="hud-ticks.csv files from the game")
    parser.add_argument("--offset", type=int, help="demo tick -> server tick offset, found per file when omitted")
    parser.add_argument("--shots", type=Path, help="the reference's shots (tools/reference -shots)")
    parser.add_argument("--json", type=Path, help="also write the results here")
    parser.add_argument("--limits", type=Path, default=DEFAULT_LIMITS,
                        help="measured max speeds (tools/measure_weapon_speeds.py --json)")
    parser.add_argument("--rounds", type=Path, help="the reference's round starts (tools/reference -rounds)")
    parser.add_argument("--hurts", type=Path, help="the reference's player_hurt events (tools/reference -hurts)")
    args = parser.parse_args(argv)
    limits = load_limits(args.limits)

    games = [(path, load_game(path)) for path in args.game]
    tally_shots = {}
    wanted = {}
    for path, rows in games:
        mark_settled(rows)
        for r in rows:
            low, high = wanted.get(r["steamid"], (r["tick"], r["tick"]))
            wanted[r["steamid"]] = (min(low, r["tick"]), max(high, r["tick"]))
        # Every player's shots (G12): their reference rows over the log's ticks too.
        shots_path = path.with_name(path.stem + ".shots.csv")
        if shots_path.exists() and rows:
            tally_shots[path] = load_tally_shots(shots_path)
            first, last = rows[0]["tick"], max(r["tick"] for r in rows)
            for steamid in {r["steamid"] for r in tally_shots[path]} - {"0"}:
                low, high = wanted.get(steamid, (first, last))
                wanted[steamid] = (min(low, first), max(high, last))
    margin = MAX_OFFSET + MAX_KEY_SHIFT + ALIVE_TICKS + JITTER + 3
    wanted = {steamid: (low - margin, high + margin) for steamid, (low, high) in wanted.items()}
    reference = Reference.load(args.reference, wanted)
    shots = None
    if args.shots:
        shots, source = load_shots(args.shots, wanted)
        print(f"Reference shots: {sum(len(t) for t in shots.values())} in range, from "
              f"{'weapon_fire game events' if source == 'game_event' else 'm_fLastShotTime changes'}")

    rounds = load_rounds(args.rounds) if args.rounds else None
    hurts = load_hurts(args.hurts, wanted) if args.hurts else None
    totals = {name: Tally() for name in CHECKS}
    total_scope = Tally()
    total_unmeasured = defaultdict(int)
    leads, spikes, summaries, with_data = [], [], [], 0
    for path, rows in games:
        if args.offset is not None:
            offset, share = args.offset, 1.0
        else:
            offset, share = find_offset(rows, reference)
        if offset is None:
            print(f"{path}: {len(rows)} rows, too little movement to line up with the reference: no data")
            summaries.append({"file": str(path), "rows": len(rows), "verdict": "no data"})
            continue

        key_offset = find_key_offset(rows, reference, offset)
        lead = None if key_offset is None else key_offset - offset
        result = compare(rows, reference, offset, key_offset, shots, limits, hurts)
        frames_path = path.with_name(path.stem + ".frames.csv")
        if frames_path.exists():
            settled = {r["tick"] for r in rows if r["settled"]}
            compare_glide(load_frames(frames_path), settled, reference, offset, limits, result["tallies"],
                          result["mismatches"])
        undrawn_path = path.with_name(path.stem + ".undrawn.csv")
        if undrawn_path.exists() and key_offset is not None:
            result["unmeasured"]["undrawn without keys"] = compare_undrawn(
                load_undrawn(undrawn_path), reference, key_offset, result["tallies"], result["mismatches"],
                shown_lead(rows))
        # The tally and the round counter keep the demo's own tick counter.
        demo_offset = offset
        if args.offset is None and path in tally_shots and shots is not None:
            demo_offset = find_demo_offset(tally_shots[path], shots, offset)
        if rounds is not None:
            compare_rounds(rows, rounds, demo_offset, result["tallies"], result["mismatches"])
        if path in tally_shots and shots is not None:
            compare_tally_shots(tally_shots[path], watched_stretches(rows), reference, shots, demo_offset, limits,
                                result["tallies"], result["mismatches"], result["unmeasured"])
        if rounds is not None and shots is not None:
            compare_first_shots(rows, reference, shots, rounds, demo_offset, limits, result["tallies"],
                                result["mismatches"], tally_shots.get(path))
        verdict, lines = check_lines(result["tallies"], [lead], result["spikes"], result["scope"],
                                     result["unmeasured"])
        print(f"{path}: {len(rows)} rows, {result['eligible']} eligible, server tick = demo tick {offset:+d} "
              f"({100 * share:.1f}% exact)" + (f", the tally's {demo_offset:+d}" if demo_offset != offset else "")
              + f": {verdict}")
        print("\n".join(lines))
        shifts = shown_shifts(rows)
        if shifts and set(shifts) != {0}:
            played = sum(shifts.values())
            parts = ", ".join(f"{100 * n / played:.1f}% {shift:+d}" for shift, n in sorted(shifts.items()))
            print(f"  shown tick    info    the state shown against the demo tick, in ticks: {parts}")
        for kind, examples in result["mismatches"].items():
            print(f"  {kind} mismatches, first {len(examples)}:")
            print("\n".join(f"    {e}" for e in examples))

        with_data += verdict != "no data"
        for name in CHECKS:
            totals[name].merge(result["tallies"][name])
        total_scope.merge(result["scope"])
        for kind, count in result["unmeasured"].items():
            total_unmeasured[kind] += count
        leads.append(lead)
        spikes += result["spikes"]
        summaries.append({
            "file": str(path), "rows": len(rows), "eligible": result["eligible"], "offset": offset, "demo_offset": demo_offset,
            "key_lead_ticks": lead, "spikes": len(result["spikes"]), "verdict": verdict,
            "shown_shifts": {str(k): v for k, v in sorted(shown_shifts(rows).items())},
            "unmeasured": result["unmeasured"],
            "checks": {name: {"share": t.share(), "strict": t.strict_share(), "total": t.total}
                       for name, t in result["tallies"].items()},
        })

    verdict, lines = check_lines(totals, leads, spikes, total_scope, total_unmeasured)
    print(f"All files ({with_data} of {len(games)} with data): {verdict}")
    print("\n".join(lines))
    if args.json:
        args.json.write_text(json.dumps({
            "reference": str(args.reference), "limits": str(args.limits), "verdict": verdict, "files": summaries,
            "unmeasured": dict(total_unmeasured),
            "totals": {name: {"share": t.share(), "strict": t.strict_share(), "total": t.total, "target": CHECKS[name]}
                       for name, t in totals.items()},
        }, indent=2) + "\n", encoding="utf-8")
    return 0 if verdict == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
