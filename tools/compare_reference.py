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
  connected      a shot's white line (shot_hits_enemy) is there exactly when a gun's player_hurt by the shooter took
                 health from an enemy on the shot's tick, within a tick, on >= 99% of shots the log knows it for
                 (--hurts from tools/reference since 7 Nov 2026, with teams; finding 54)
  slowed         TAGGED's modifier (shown_modifier, shown as "slowed to N%") is the reference's on the tick within
                 SLOWED_TOLERANCE, on >= 99% of ticks either is under SLOWED_BELOW, within a tick (finding 53)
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

Logs since 5 Nov 2026 judge shots by the game's own record of each one (CMsgTEFireBullets; the log's shot_source
column, and the tally's verdict_source and cause). With a reference whose shots file has its "fire_bullets"
rows, the verdicts above then follow the record's rules, worked out here from the reference's own data (GameRules):
Rule V (the record's movement term decides accurate or moving; AT LIMIT only without a record or on a landing tick
without Extra), Rule F (a burst's first shot with a fresh landing, re-draw or mode-change penalty left is RECOVERING)
and Rule P (the hit punch moved the bullet out of the cone: "punched"). And:

  shot source    the HUD judged a shot by the record ("fb") exactly when the reference has one that gives the term
                 (on a landing tick without Extra either), else by its speed, on >= 99% of matched shots
  fresh penalty  a burst's first shot the record calls accurate is RECOVERING or ACCURATE as Rule F says, >= 99%
  shot cause     a RECOVERING shot's cause (landing, drew, scoped) is Rule F's, and its time within a tick, >= 99%
  punch          "punched" agrees with Rule P, and the offset the HUD gives is the reference's (within PUNCH_TOLERANCE
                 and the log's rounding), on >= 99% of matched shots
  punch time     on a shot both call punched, how long before the punch came within the cone it was fired ("clean in 60
                 ms") and when the punch read 0 (the panel's strip) are the reference's within PUNCH_MS_TOLERANCE,
                 on >= 99%
  tally source, tally cause   the same for the first-shot tally's shots of every player

Older logs keep the speed rule and skip these. RECOVERING bursts have no shot timing or timing text check here.

The reference is judged with its own threshold: 0.34 of the max speed measured from demos for its weapon, mode and
scope state (validation/weapon_speeds.json, written by tools/measure_weapon_speeds.py), never the HUD's. Ticks with a
weapon that has no measured max speed are left out of the limit, threshold and verdict checks and counted on their own
line ("unmeasured"). 0.34 itself is still an assumption both share (docs/measurement-spec.md, G2).

The shots are checked only with --shots (tools/reference -shots) and on guns, where the HUD shows a threshold. The
reference's shots are the game's FireBullets records when the shots file has them (references since 5 Nov 2026),
else the server's weapon_fire game events when the demo has them, else the weapon's m_fLastShotTime changes; the HUD
counts its magazine going down, so the two are independent.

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
import struct
import sys
from collections import Counter, defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gen_weapon_speeds  # noqa: E402  (the game's weapon data, as the generated table holds it)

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
    "shot source": 0.99,
    "fresh penalty": 0.99,
    "shot cause": 0.99,
    "punch": 0.99,
    "punch time": 0.99,
    "shot timing": 0.99,
    "timing text": 1.0,
    "hits real": 1.0,
    "hits found": 1.0,
    "hit cause": 1.0,
    "hit stop": 1.0,
    "connected": 0.99,
    "slowed": 0.99,
    "panel text": 1.0,
    "glide": 1.0,
    "filled keys": 0.99,
    "round": 1.0,
    "tally found": 0.99,
    "tally real": 0.99,
    "tally verdict": 0.99,
    "tally source": 0.99,
    "tally cause": 0.99,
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
# Ticks the shown tick may trail or lead the demo tick: at 4x the state stood still for 14 (kHudMaxTickJump).
MAX_SHOWN_SHIFT = 32
SETTLE_TICKS = 32  # after a seek
ALIVE_TICKS = 16  # alive for this long before a tick counts (spawn teleports)
SEEK_TICKS = 64  # a jump in the game log larger than this is a seek
WATCH_GAP_TICKS = 32  # the first-shot tally's watched stretches: frames at most this far apart (kHudMaxTickJump)
LIFE_GAP_TICKS = 32  # a player's rows further apart than this are different lives (kHudMaxTickJump)
ROUND_TOLERANCE = 2  # ticks between the HUD's round counter changing and the reference's round start
HIT_MIN_DROP = 0.001  # the modifier falling less than this isn't a hit (kHudHitMinDrop)
SLOWED_BELOW = 0.995  # TAGGED shows while the modifier reads under 100% (HudFormatSlowed)
SLOWED_TOLERANCE = 0.0002  # the log's 4 decimals and the float
HIT_CAUSE_TICKS = 3  # a hit's player_hurt is at most this many ticks before the drop (measure_hits.py, finding 37)


# The burst rule, as in hud_recovery.h: a shot starts a new burst once the gun has recovered from the one before it.
# The firing inaccuracy falls by a factor of 10 every recovery time: standing or crouched (the tick's FL_DUCKING, the
# reference's "ducking"), moved to the final one as the recoil index of the tick before, rounded down, goes between the
# transition's bullets. The index goes up by 1 a shot and, a tick after the gun could fire again, falls to a hundredth
# a second. Worked out from the shots, as the HUD does: the reference's own index agreed on 99.94% of 38,197 shots
# (docs/validation.md, finding 39). The recovery times are the HUD's table, the game's weapon data.
FALLBACK_BURST_GAP_TICKS = 16  # kHudFallbackBurstGapTicks: without the gun's data, shots 250 ms apart
RECOIL_INDEX_DECAY_PER_SECOND = 4.605170185988091  # 2 ln 10
# The ticks' shares of their recovery times have added up to one, give or take float rounding.
RECOVERED_PROGRESS = 1.0 - 1e-9


def float32(value):
    """The value as a C++ float holds it."""
    return struct.unpack("f", struct.pack("f", value))[0]


def load_weapon_recovery(path=gen_weapon_speeds.OUTPUT):
    """{item definition index: {item_def, name, max_speed: (unscoped, scoped), stand, stand_final, crouch,
    crouch_final, start, end, cycle: (primary, secondary), inaccuracy_stand, inaccuracy_crouch, inaccuracy_fire:
    (primary, secondary)}}, as the HUD's floats."""
    weapons = {}
    for def_index, name, unscoped, scoped, _, recovery, inaccuracy, *_ in gen_weapon_speeds.read_table(path):
        stand, stand_final, crouch, crouch_final, start, end, cycle0, cycle1 = recovery

        def pair(a, b):
            return float32(a), float32(b)

        weapons[def_index] = {
            "item_def": def_index, "name": name, "max_speed": pair(unscoped, scoped), "stand": float32(stand),
            "stand_final": float32(stand_final), "crouch": float32(crouch), "crouch_final": float32(crouch_final),
            "start": start, "end": end, "cycle": pair(cycle0, cycle1), "inaccuracy_stand": pair(*inaccuracy[0]),
            "inaccuracy_crouch": pair(*inaccuracy[1]), "inaccuracy_fire": pair(*inaccuracy[2])}
    return weapons


def same_gun(a, b):
    """Whether two of the table's guns are one, as the HUD compares its table rows (None: a gun it lacks)."""
    return a is b or (a is not None and b is not None and a["item_def"] == b["item_def"])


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
        elif not same_gun(weapon, self.weapon):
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
                if not recovered and progress >= RECOVERED_PROGRESS:
                    recovered = True
                if recovered and g > delay:
                    index *= decay ** (gap - g)
                    break
            start = "starts" if recovered else "continues"
        self.index = float32((index if same_gun(weapon, self.weapon) else 0.0) + shots)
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


# Shots judged by the game's own record of each one (CMsgTEFireBullets: tools/reference -shots, source "fire_bullets";
# docs/validation.md finding 40), in this file's own code: the HUD (C++) and the shot report (Go) implement the same
# rules in theirs (docs/measurement-spec.md). The constants are the rules' own; tools/test_rules_in_sync.py compares
# them with the HUD's and the report's.
#
# Rule V, the verdict: in the air on the shot's tick is IN AIR; else the record's movement term decides (Extra's
# inaccuracy_move; without Extra the inaccuracy less the gun's penalty of the tick before, or of one more tick of
# recovery when that is negative): MOVING above MOVE_TERM_MIN, else ACCURATE. A landing tick without Extra, or a shot
# without a record, keeps the speed rule.
MOVE_TERM_MIN = 0.000001  # no-term model error <= 1.9e-9, smallest real term 4.5e-5 (matchmaking)
# Rule F, a fresh penalty (SPEC revision 3): a burst's first shot (the recovery clock's) that Rule V calls accurate is
# RECOVERING when more is left of its penalty above the gun's standing floor than FRESH_PENALTY_SHARE of what the
# clock's shot before added (plus FRESH_PENALTY_SLACK), and the player landed, drew the gun or changed its mode since
# that shot and within FRESH_EVENT_LOOKBACK_TICKS. No event clock: the line decides.
FRESH_PENALTY_SHARE = 0.1
FRESH_PENALTY_SLACK = 0.0000001
FRESH_EVENT_LOOKBACK_TICKS = 256
# Rule P, the punch mark: the hit punch (m_unpredictableBaseAngle) decays every half tick, by e^-8 a second, then 18
# degrees a second along its direction (the own recoil's velocity decays by e^-4.5 a second; the hit punch has none);
# linear between steps; a punch shorter than 1/32 degree reads 0. The bullet goes twice the punch's pitch and yaw;
# punched when that is more than the cone, atan(inaccuracy + spread).
PUNCH_STEP_SECONDS = 0.0078125  # 1/128 s, half a tick
PUNCH_STEPS_PER_TICK = 2  # the punch's base ticks count half ticks
PUNCH_DECAY_EXPONENTIAL = 8.0
PUNCH_DECAY_LINEAR = 18.0
PUNCH_VELOCITY_DECAY = 4.5
PUNCH_CUTOFF_DEGREES = 0.03125  # 1/32
PUNCH_BULLET_SCALE = 2.0
PUNCH_BASE_LEAD_TICKS = 0.5  # a shot writes its own recoil's base half a tick after its attack time
# A punched shot's times after the hit (clean: the offset within the cone; gone: the punch reads 0) are found by
# halving the span a punch can last, this many half ticks, this many times.
PUNCH_MAX_STEPS = 3000
PUNCH_SOLVE_STEPS = 40
PUNCH_TICK_MS = PUNCH_STEP_SECONDS * PUNCH_STEPS_PER_TICK * 1000  # a punch-model tick: 1/64 s at any tick rate
# How close to a line a value may read either way between this file's doubles and the HUD's floats (not rules).
FRESH_EXCESS_TOLERANCE = 1e-8
PUNCH_TOLERANCE = 1e-3  # degrees
PUNCH_MS_TOLERANCE = 0.05  # ms, for the punch times


def float32_or_none(text):
    """A float32 written as its shortest text (tools/reference float32Text), exactly; None when empty."""
    return float32(float(text)) if text not in ("", None) else None


class FireBullets:
    """One "fire_bullets" row of tools/reference -shots: the record and the shooter's state of the tick before and of
    the shot's tick (tools/reference fbColumns)."""

    __slots__ = ("tick", "item_def", "fb_mode", "inaccuracy", "spread", "recoil_index", "has_extra", "move", "air",
                 "penalty_before", "on_ground_before", "on_ground_after", "ducking_before", "ducking_after",
                 "weapon_mode_before", "recoil_index_before", "punch_before", "punch_base_before", "punch_after",
                 "punch_base_after", "attack", "died", "pawn", "deaths")

    def __init__(self, r):
        def flag(name):
            return None if r.get(name, "") == "" else r[name] == "1"

        def angle(prefix):
            parts = [float32_or_none(r.get(f"{prefix}_{c}", "")) for c in ("pitch", "yaw", "roll")]
            return None if None in parts else tuple(parts)

        def half_ticks(name):
            return int(r[name]) / PUNCH_STEPS_PER_TICK if r.get(name, "") != "" else None

        self.tick = int(r["tick"])
        self.item_def = int(r["item_def"])
        self.fb_mode = int(r["fb_mode"] or 0)
        self.inaccuracy = float32_or_none(r["inaccuracy"])
        self.spread = float32_or_none(r["spread"])
        self.recoil_index = float32_or_none(r["recoil_index"])
        self.has_extra = r["has_extra"] == "1"
        self.move = float32_or_none(r["inaccuracy_move"])
        self.air = float32_or_none(r["inaccuracy_air"])
        self.penalty_before = float32_or_none(r["penalty_before"])
        self.on_ground_before, self.on_ground_after = flag("on_ground_before"), flag("on_ground_after")
        self.ducking_before, self.ducking_after = flag("ducking_before"), flag("ducking_after")
        self.weapon_mode_before = r["weapon_mode_before"]
        self.recoil_index_before = float32_or_none(r.get("recoil_index_before", ""))
        self.punch_before, self.punch_base_before = angle("punch_before"), half_ticks("punch_base_tick_before")
        self.punch_after, self.punch_base_after = angle("punch_after"), half_ticks("punch_base_tick_after")
        # The shot's attack time, in ticks: the base it wrote, less PUNCH_BASE_LEAD_TICKS.
        base, interp = r["predictable_base_tick_after"], float32_or_none(r["predictable_interp_after"])
        self.attack = (int(base) / PUNCH_STEPS_PER_TICK + interp - PUNCH_BASE_LEAD_TICKS
                       if base not in ("", "0") and interp is not None else None)
        self.died = r["died"] == "1"
        # The shooter's pawn and scoreboard deaths on the tick before: one life from the next (references since
        # revision 4; None before).
        self.pawn = int(r["pawn"]) if r.get("pawn") else None
        self.deaths = int(r["deaths"]) if r.get("deaths") else None
        if self.died:
            # The dead pawn's flags are cleared on the tick it died: ground and stance are the tick before's.
            self.on_ground_after, self.ducking_after = self.on_ground_before, self.ducking_before


def load_fire_bullets(path, steamids):
    """{steamid: [FireBullets, ...] in tick order} for these players, every tick of the demo (the burst clock and Rule F
    need the shots before a log's first tick too). Empty when the file has no "fire_bullets" rows (references written
    before 5 Nov 2026)."""
    shots = defaultdict(list)
    with open(path, newline="", encoding="utf-8") as handle:
        for r in csv.DictReader(handle):
            if r["source"] == "fire_bullets" and r["steamid"] in steamids:
                shots[r["steamid"]].append(FireBullets(r))
    for list_ in shots.values():
        list_.sort(key=lambda s: s.tick)
    return dict(shots)


ELITE_ITEM_DEF = 2  # the Dual Berettas: their m_weaponMode is the hand that fires, so their mode index is always 0


def mode_index(weapon, item_def, weapon_mode, scoped):
    """The weapon mode index k the HUD's limit uses (SelectHudWeaponModeIndex): 1 for m_weaponMode 1, or scoped with a
    scoped max speed of its own; else 0."""
    if item_def == ELITE_ITEM_DEF:
        return 0
    if weapon_mode == "1":
        return 1
    if scoped and weapon is not None and weapon["max_speed"][1] != weapon["max_speed"][0]:
        return 1
    return 0


def record_mode_index(item_def, fb_mode):
    """Rule F's mode index k: the record's mode, as the gun fired (SPEC revision 3)."""
    return 1 if fb_mode == 1 and item_def != ELITE_ITEM_DEF else 0


def base_inaccuracy(weapon, crouched, k):
    """The floor a gun's firing penalty recovers to: m_flInaccuracyCrouch or Stand for its mode."""
    return weapon["inaccuracy_crouch" if crouched else "inaccuracy_stand"][k]


def movement_term(shot, weapon, k, interval=TICK_INTERVAL):
    """Rule V's term for a shot with a record: (verdict, P, the penalty the shot used), verdict "in_air", "moving",
    "accurate", or None when only the speed rule can tell (a landing tick without Extra, a field the demo lacks); P is
    then the tick before's. In the air, P is Extra's (the inaccuracy less its terms), else the tick before's."""
    if shot.on_ground_after is None:
        return None, shot.penalty_before
    if not shot.on_ground_after:
        if shot.has_extra and shot.move is not None and shot.air is not None:
            return "in_air", shot.inaccuracy - shot.move - shot.air
        return "in_air", shot.penalty_before
    if shot.has_extra and shot.move is not None and shot.air is not None:
        term = shot.move
        used = shot.inaccuracy - shot.move - shot.air
    elif shot.on_ground_before is not True or shot.penalty_before is None:
        return None, shot.penalty_before  # landed on the shot's tick: the landing penalty hides the term
    else:
        term = shot.inaccuracy - shot.penalty_before
        used = shot.penalty_before
        if term < 0:
            # The shot tick's own recovery ran before the shot: one more tick of it, for the shot tick's stance and
            # the gun's recoil index of the tick before. The record's index has then decayed a tick more: by it, 4 of
            # 281 such matchmaking shots crossed an integer and got Extra's verdict wrong; by the tick before's, 1
            # (a stance-change tick timed by the stance before, docs/validation.md finding 39).
            index = shot.recoil_index_before if shot.recoil_index_before is not None else shot.recoil_index
            if weapon is None or index is None:
                return None, shot.penalty_before
            base = base_inaccuracy(weapon, shot.ducking_after, k)
            time = recovery_time(weapon, shot.ducking_after, math.floor(index))
            if time > 0:  # the Zeus has none: its penalty stays
                used = base + (shot.penalty_before - base) * 10 ** (-interval / time)
                term = shot.inaccuracy - used
    return ("moving" if term > MOVE_TERM_MIN else "accurate"), used


def punch_step(angle, velocity):
    """One half-tick step of a punch part: exponential decay, then linear along its direction (to nothing when less is
    left), then its velocity's move."""
    h = PUNCH_STEP_SECONDS
    e = math.exp(-PUNCH_DECAY_EXPONENTIAL * h)
    angle = [a * e for a in angle]
    length = math.sqrt(sum(a * a for a in angle))
    linear = PUNCH_DECAY_LINEAR * h
    angle = [a * (1 - linear / length) for a in angle] if length > linear else [0.0, 0.0, 0.0]
    decay = math.exp(-PUNCH_VELOCITY_DECAY * h)
    moved = [v * decay for v in velocity]
    return [a + h / 2 * (v + w) for a, v, w in zip(angle, velocity, moved)], moved


def punch_at(angle, steps, velocity=(0.0, 0.0, 0.0)):
    """A punch part `steps` half ticks after its base time (its base angle before then), linear between steps; 0 when
    shorter than PUNCH_CUTOFF_DEGREES, and past PUNCH_MAX_STEPS or for a step that isn't a number."""
    if not steps <= PUNCH_MAX_STEPS:
        return [0.0, 0.0, 0.0]
    steps = max(0.0, steps)
    whole = math.floor(steps)
    a, v = list(angle), list(velocity)
    for _ in range(whole):
        if not any(a) and not any(v):
            break
        a, v = punch_step(a, v)
    b, _ = punch_step(a, v)
    r = steps - whole
    p = [x * (1 - r) + y * r for x, y in zip(a, b)]
    return [0.0, 0.0, 0.0] if math.sqrt(sum(x * x for x in p)) < PUNCH_CUTOFF_DEGREES else p


def hit_punch_offset(angle, base_time, attack):
    """Degrees a hit punch (base angle, base time in ticks) moved a bullet fired at the attack time: twice its pitch
    and yaw. None when a field is missing."""
    if angle is None or base_time is None or attack is None:
        return None
    if not any(angle):
        return 0.0
    p = punch_at(angle, PUNCH_STEPS_PER_TICK * (attack - base_time))
    return PUNCH_BULLET_SCALE * math.hypot(p[0], p[1])


def punch_mark(shot):
    """Rule P: (offset, cone, punched) in degrees, None when it can't be told. The tick before's hit punch, or, when
    the shot's tick has another (a hit in the same tick), the smaller of the two: the game used one or the other."""
    offset = hit_punch_offset(shot.punch_before, shot.punch_base_before, shot.attack)
    hit_on_the_tick = shot.punch_after != shot.punch_before or shot.punch_base_after != shot.punch_base_before
    if offset is not None and hit_on_the_tick:
        other = hit_punch_offset(shot.punch_after, shot.punch_base_after, shot.attack)
        offset = offset if other is None else min(offset, other)
    if offset is None or shot.inaccuracy is None or shot.spread is None:
        return None
    cone = math.degrees(math.atan(shot.inaccuracy + shot.spread))
    return offset, cone, offset > 0 and offset > cone


def hit_punch_ticks_until(angle, degrees):
    """Ticks after its base time when a hit punch's offset is down to `degrees` or less (0 when it already is; 0
    degrees: when it reads 0). The offset only shrinks, so the first such time is found by halving."""
    def offset(ticks):
        p = punch_at(angle, PUNCH_STEPS_PER_TICK * ticks)
        return PUNCH_BULLET_SCALE * math.hypot(p[0], p[1])
    lo, hi = 0.0, PUNCH_MAX_STEPS / PUNCH_STEPS_PER_TICK
    if offset(lo) <= degrees:
        return 0.0
    for _ in range(PUNCH_SOLVE_STEPS):
        mid = 0.5 * (lo + hi)
        if offset(mid) <= degrees:
            hi = mid
        else:
            lo = mid
    return hi


def punch_times(shot):
    """A punched shot's times after the hit, in punch-model ticks: (the shot, clean, gone), of the hit punch state
    Rule P took (punch_mark); None when it isn't punched or can't be told."""
    mark = punch_mark(shot)
    if mark is None or not mark[2]:
        return None
    states = [(shot.punch_before, shot.punch_base_before)]
    if shot.punch_after != shot.punch_before or shot.punch_base_after != shot.punch_base_before:
        states.append((shot.punch_after, shot.punch_base_after))
    known = [(hit_punch_offset(a, b, shot.attack), a, b) for a, b in states]
    _, angle, base = min((s for s in known if s[0] is not None), key=lambda s: s[0])
    return shot.attack - base, hit_punch_ticks_until(angle, mark[1]), hit_punch_ticks_until(angle, 0.0)


class ShotJudgement:
    """What the rules give for one shot of the reference's records. verdicts: the verdicts the HUD may show (more
    than one where it can't be told: a tick from the burst clock's cut-off, a value at a rule's line, a row the
    reference lacks); term: Rule V's alone (the speed rule's where the record can't tell); exact: Rule V's term came
    from the record; starts: whether it starts a burst, {True, False} when either; fresh: Rule F's possible outcomes,
    {(verdict, cause, ticks before)}, None where it doesn't apply or can't be told; mark: Rule P's (offset, cone,
    punched) or None."""

    __slots__ = ("shot", "verdicts", "term", "exact", "starts", "fresh", "mark")

    def __init__(self, shot, verdicts, term, exact, starts, fresh, mark):
        self.shot, self.verdicts, self.term, self.exact = shot, verdicts, term, exact
        self.starts, self.fresh, self.mark = starts, fresh, mark


class GameRules:
    """The reference's verdicts by Rules V, F and P for every player's records (load_fire_bullets), worked out from
    its own rows: ground, stance, guns and modes per tick (Reference) and the game's weapon data
    (load_weapon_recovery). Without records (an old reference) every shot keeps the speed rule."""

    def __init__(self, reference, fire_bullets, limits, weapons=None, interval=TICK_INTERVAL):
        self.reference, self.limits, self.interval = reference, limits, interval
        self.weapons = load_weapon_recovery() if weapons is None else weapons
        self.has_records = any(fire_bullets.values())
        self.judged = {}
        for steamid, shots in fire_bullets.items():
            self._judge_player(steamid, shots)

    def at(self, steamid, tick):
        """The judgement of the player's record on this tick, None without one."""
        return self.judged.get((steamid, tick))

    def verdicts(self, steamid, tick):
        """The verdicts the HUD may show for a shot on this server tick; None when the reference can't tell. Without
        a record, the speed rule's (with RECOVERING beside ACCURATE: the tick before's penalty, which Rule F needs,
        isn't in the reference's rows at full precision)."""
        judged = self.at(steamid, tick)
        if judged is not None:
            return judged.verdicts
        speed = reference_verdicts(self.reference, steamid, tick, self.limits)
        if speed is None:
            return None
        return speed | {"recovering"} if "accurate" in speed else speed

    def _row(self, steamid, tick):
        """The reference's row of the tick, or, for a tick the parser didn't read (finding 11), the last one before it
        within MAX_ROW_GAP ticks; None beyond."""
        for t in range(tick, tick - MAX_ROW_GAP - 1, -1):
            row = self.reference.get(steamid, t)
            if row is not None:
                return row
        return None

    def _same_life(self, steamid, earlier, later):
        """Whether two of a player's shots are in one life, as the HUD has it: no death in between (the earlier shot's
        own tick included), the same pawn, and no more than LIFE_GAP_TICKS ticks between two rows of the player (the
        HUD starts over after such a jump), counted from the last alive row at or before the earlier shot to the
        later shot. A death is a rise of the scoreboard's count or a row the player is dead on: the count can reset
        early in a match, with or without a death (faceit3). Only the player's loaded rows count: ticks before the
        first or after the last aren't a gap."""
        if earlier.died:
            return False
        if earlier.pawn is not None and later.pawn is not None and earlier.pawn != later.pawn:
            return False
        if earlier.deaths is not None and later.deaths is not None and later.deaths > earlier.deaths:
            return False
        span = self.reference.span(steamid)
        if span is None:
            return True
        start = earlier.tick - LIFE_GAP_TICKS - 1
        seen = None if start < span[0] else start
        for t in range(start + 1, later.tick + 1):
            row = self.reference.get(steamid, t)
            if row is None or (t <= earlier.tick and not row.alive):
                continue
            if not row.alive and t < later.tick:
                return False
            if seen is not None and t - seen > LIFE_GAP_TICKS:
                return False
            seen = t
        return seen is None or later.tick - seen <= LIFE_GAP_TICKS or later.tick > span[1]

    def _judge_player(self, steamid, shots):
        clock = RecoveryClock()
        previous = None
        for shot in shots:
            weapon = self.weapons.get(shot.item_def)
            # The record's mode, the one the game fired in (a scope-in on the shot's tick), as in the HUD and the
            # report: for Rule V and for the speed rule's limit (finding 49).
            k = record_mode_index(shot.item_def, shot.fb_mode)
            # The shot before counts for Rule F only with the same gun and in the same life, as the HUD's burst clock:
            # a death or a new pawn resets it.
            same = clock.has_shot and weapon is not None and same_gun(clock.weapon, weapon)
            if same and not self._same_life(steamid, previous[0], shot):
                same = False
            before = previous if same else None  # (shot, P it used)
            missing = []

            def crouched_at(t):
                row = self._row(steamid, t)
                if row is None:
                    missing.append(t)
                    return False
                return row.ducking

            mode = 1 if shot.weapon_mode_before == "1" else 0
            # Rows the reference lacks matter only where the gun may not have recovered yet.
            near = clock.has_shot and shot.tick - clock.last_tick <= recovery_window_ticks(clock.weapon) + JITTER + 1
            nearby = {clock.copy().shot(shot.tick + d, weapon, mode, crouched_at) for d in (-JITTER, JITTER)}
            start = clock.shot(shot.tick, weapon, mode, crouched_at)
            starts = {start != "continues"} | {n != "continues" for n in nearby}
            if missing and near:
                starts = {True, False}

            term, used = movement_term(shot, weapon, k, self.interval)
            exact = term is not None
            if exact:
                verdicts = {term}
            else:
                # The speed rule; a dead shooter's speed and ground are the tick before's.
                limit = record_limit(self.limits, shot.item_def, k)
                verdicts = reference_verdicts(self.reference, steamid, shot.tick - shot.died, self.limits, limit) or \
                    {"accurate", "borderline", "moving", "in_air"}
            term_verdicts = set(verdicts)
            fresh = None
            if "accurate" in verdicts and True in starts:
                fresh = self._fresh(steamid, shot, weapon, used, before)
                outcomes = {"accurate", "recovering"} if fresh is None else {f[0] for f in fresh}
                if False in starts:
                    outcomes.add("accurate")
                verdicts = (verdicts - {"accurate"}) | outcomes
            self.judged.setdefault((steamid, shot.tick), ShotJudgement(shot, verdicts, term_verdicts, exact, starts,
                                                                        fresh, punch_mark(shot)))
            previous = (shot, used)

    def _fresh(self, steamid, shot, weapon, used, before):
        """Rule F's possible outcomes for a burst's first shot Rule V calls accurate: {("accurate", None, None)} or
        {("recovering", cause, ticks before the shot)}, both where the excess sits at the line; None when it can't be
        told (no weapon data, a field missing). before: (the clock's shot before, the P it used) when it was the same
        gun. SPEC revisions 3 and 4: the excess over the gun's standing floor in the record's mode, whatever the stance
        (a crouch never leaves a shot unrecovered), against what the shot before of the same gun left: its P plus one
        shot's fire penalty, over the standing floor, both in its record's mode (its penalty after the shot isn't used:
        a scoped AWP or SSG 08 shot sets it exactly to the unscoped floor); else what one shot in this mode adds."""
        if weapon is None or used is None:
            return None
        k = record_mode_index(shot.item_def, shot.fb_mode)
        excess = used - weapon["inaccuracy_stand"][k]
        if before is not None:
            before_shot, before_used = before
            if before_used is None:
                return None
            k_before = record_mode_index(before_shot.item_def, before_shot.fb_mode)
            added = before_used + weapon["inaccuracy_fire"][k_before] - weapon["inaccuracy_stand"][k_before]
            before = before_shot
        else:
            added = weapon["inaccuracy_fire"][k]
        line = FRESH_PENALTY_SHARE * added + FRESH_PENALTY_SLACK
        outcomes = set()
        if excess <= line + FRESH_EXCESS_TOLERANCE:
            outcomes.add(("accurate", None, None))
        if excess <= line - FRESH_EXCESS_TOLERANCE:
            return outcomes
        event = self._latest_event(steamid, shot, k, before)
        if event is None:
            outcomes.add(("accurate", None, None))
        else:
            tick, cause = event
            outcomes.add(("recovering", cause, shot.tick - tick))
        return outcomes

    def _latest_event(self, steamid, shot, k, before):
        """Rule F's latest event for a shot: (tick, cause), None without one. Ticks after the shot before of the same
        gun and within FRESH_EVENT_LOOKBACK_TICKS before the shot, up to its own; no event clock (revision 2: a
        re-draw's penalty outlasts its gun's recovery time). On one tick a draw comes first, then a mode change, then a
        landing. The shot's own tick is the shot's state: on the ground as at the shot, holding its gun in the
        record's mode k (a sniper rifle drops its scope on the tick it fires, which is no new penalty). A tick g has an
        event only with the reference's alive rows of g and g - 1 (a tick the parser skipped, a respawn, has none), in
        the shot's life (after a dead row or a gap of more than LIFE_GAP_TICKS between rows: the HUD's clock restarts
        there). A draw or a mode change needs a weapon held on both: nothing held is unknown, as in the HUD."""
        first = shot.tick - FRESH_EVENT_LOOKBACK_TICKS
        if before is not None:
            first = max(first, before.tick + 1)
        seen = shot.tick
        for t in range(shot.tick - 1, first - 1, -1):
            row = self.reference.get(steamid, t)
            if row is None:
                continue
            if not row.alive or seen - t > LIFE_GAP_TICKS:
                first = t + 1
                break
            seen = t
        weapon = self.weapons.get(shot.item_def)

        def state(t):
            if t == shot.tick:
                return bool(shot.on_ground_after), shot.item_def, k
            row = self.reference.get(steamid, t)
            if row is None or row.airborne is None or not row.alive:
                return None
            if not row.weapon_def.isdigit() or int(row.weapon_def) <= 0:
                return not row.airborne, None, None
            item = int(row.weapon_def)
            return not row.airborne, item, mode_index(weapon, item, row.weapon_mode, row.scoped)

        now = state(shot.tick)
        for g in range(shot.tick, first - 1, -1):
            previous = state(g - 1)
            if now is not None and previous is not None:
                ground, item, mode = now
                ground_before, item_before, mode_before = previous
                held = item is not None and item_before is not None
                if held and item == shot.item_def and item_before != shot.item_def:
                    return g, "drew"
                if held and item == shot.item_def and mode != mode_before:
                    return g, "scoped"
                if ground and not ground_before:
                    return g, "landing"
            now = previous
        return None


class Reference:
    """The reference rows needed for some players and a tick range, keyed by (steamid, tick)."""

    def __init__(self, rows):
        self.rows = rows
        self._spans = None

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

    def span(self, steamid):
        """The first and last tick with a row of the player, None without one."""
        if self._spans is None:
            self._spans = {}
            for s, tick in self.rows:
                low, high = self._spans.get(s, (tick, tick))
                self._spans[s] = (min(low, tick), max(high, tick))
        return self._spans.get(steamid)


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


def record_limit(limits, item_def, k):
    """The measured limit of the record's mode k (record_mode_index), the one the game fired in: scoped in mode 1 where
    the gun was measured scoped. None when that mode wasn't measured, so the tick before's is used."""
    groups = {scoped: v for (d, m, scoped), v in limits.items() if d == str(item_def) and m == str(k)}
    return groups.get(k == 1, next(iter(groups.values()), None))


def reference_shot_verdict(reference, steamid, tick, limits, limit=None):
    """The reference's verdict for a shot on this server tick, None when it can't tell. limit: the shot's own (its
    record's mode's), else the tick before's."""
    ref = reference.get(steamid, tick)
    if limit is None:
        limit = reference_shot_limit(reference, steamid, tick, limits)
    if ref is None or ref.airborne is None or limit is None:
        return None
    return reference_verdict(ref, limit)


def slowed_text(modifier):
    """The line under TAGGED for a velocity modifier, as the HUD writes it (HudFormatSlowed): "" at 100% or unknown."""
    if modifier is None or not modifier >= 0:
        return ""
    percent = math.floor(modifier * 100.0 + 0.5)
    return f"slowed to {percent}%" if percent < 100 else ""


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


def load_attacks(path, wanted):
    """{attacker steamid: [server tick, ...]} of the gun damage to enemies (tools/reference -hurts: a player_hurt by a
    gun that took health from another team's player), None from a reference written before its team and gun columns."""
    attacks = defaultdict(list)
    with open(path, newline="", encoding="utf-8") as handle:
        reader = csv.DictReader(handle)
        if not {"team", "attacker_team", "gun"} <= set(reader.fieldnames or []):
            return None
        for r in reader:
            span = wanted.get(r["attacker"])
            tick = int(r["tick"])
            if span is None or not span[0] <= tick <= span[1] or r["gun"] != "1" or r["attacker"] == r["steamid"]:
                continue
            if r["team"] != r["attacker_team"] and int(r["health_damage"] or 0) > 0:
                attacks[r["attacker"]].append(tick)
    return {steamid: sorted(ticks) for steamid, ticks in attacks.items()}


def load_shots(path, wanted):
    """The reference's gun shots: ({steamid: [server tick, ...]}, source name), from tools/reference -shots.

    The game's FireBullets records when the file has them (references since 5 Nov 2026: with the shots fired on the
    tick the shooter died and a Glock burst's second and third bullets, no clicks on an empty magazine), else the
    server's weapon_fire game events when the demo has any, else the m_fLastShotTime changes. A click on an empty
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
    source = next((s for s in ("fire_bullets", "game_event") if by_source.get(s)), "last_shot_time")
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


MAX_EXAMPLES = 10  # mismatches the report shows per check


def note(mismatches, check, text):
    """Keeps a mismatch of a check as an example, up to MAX_EXAMPLES."""
    if len(mismatches[check]) < MAX_EXAMPLES:
        mismatches[check].append(text)


def number(value):
    try:
        return float(value)
    except (TypeError, ValueError):
        return None


def judges_by_record(rows):
    """Whether a log or a first-shot tally judges shots by the game's record of each one (a shot_source column, since
    5 Nov 2026); older ones keep the speed rule."""
    return bool(rows) and "shot_source" in rows[0]


def read_log(path, rename=None):
    """A log the game wrote: (rows as dicts, how many rows were left out). The game writes as it goes, so a row cut off
    when it closed has a wrong number of fields: such rows are left out. rename: {column: name to read it by}."""
    with open(path, newline="", encoding="utf-8") as handle:
        reader = csv.reader(handle)
        header = [(rename or {}).get(name, name) for name in next(reader, [])]
        rows, left_out = [], 0
        for f in reader:
            if len(f) == len(header):
                rows.append(dict(zip(header, f)))
            elif f:
                left_out += 1
    return rows, left_out


def load_game(path):
    """hud-ticks.csv: (rows, rows left out)."""
    rows, left_out = read_log(path)
    for r in rows:
        r["tick"] = int(r["demo_tick"])
    add_shown_ticks(rows)
    return rows, left_out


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
    """hud-frames.csv, one row per frame in slow motion: (rows, rows left out)."""
    return read_log(path)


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


CAUSE_VERBS = {"landing": "landed", "drew": "drew", "scoped": "scoped"}  # a RECOVERING shot row's word for its cause


def timing_text(verdict, ticks, interval=TICK_INTERVAL, tagged=False, cause=None):
    """What the shot row should say for its ticks: a port of HudFormatShotTiming (hud_shots.cpp). tagged: the stop was
    a hit's (HudShotSummary::isStopFromHit). A RECOVERING shot's ticks are since its cause (landing, drew, scoped)."""
    def milliseconds(t):
        return math.floor(t * interval * 1000 + 0.5)

    if verdict in ("accurate", "recovering"):
        how = CAUSE_VERBS.get(cause, "") if verdict == "recovering" else "tagged" if tagged else "stopped"
        if not how:
            return ""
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


def compare_timing(rows, reference, offset, shots, limits, tallies, mismatches, rules=None):
    """The shot row's timing (hud-ticks.csv's burst_* and timing_* columns) against the reference's, per burst. rules:
    GameRules for a log that judges shots by the game's record: the burst's verdict is the record's, and a RECOVERING
    burst's row ("landed 47 ms before") names Rule F's cause, its ticks since it within a tick."""
    logs_hit_stops = bool(rows) and "burst_by_hit" in rows[0]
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
        if verdict == "recovering":
            compare_recovering_timing(steamid, demo_tick, b, rules, shots, offset, tallies, mismatches)
            continue
        pending = verdict != "accurate" and ticks == TIMING_PENDING
        if not pending:
            expected = timing_text(verdict, ticks, tagged=b["by_hit"])
            ok = b["text"] == expected
            tallies["timing text"].add(ok, ok)
            if not ok:
                note(mismatches, "timing text", f"demo tick {demo_tick}: '{b['text']}' for {verdict} {ticks} ticks, "
                                                f"expected '{expected}'")
        if pending or (verdict == "accurate" and ticks < 0) or verdict == "unknown" or ticks == TIMING_UNKNOWN \
                or shots is None:
            continue

        tick = demo_tick + b["shift"] + offset
        candidates = [t for t in shots.get(steamid, []) if abs(t - tick) <= SHOT_TOLERANCE]
        if not candidates:
            continue  # "shots real" counts it
        ref_tick = min(candidates, key=lambda t: (abs(t - tick), t))
        if rules is not None:
            verdicts = rules.verdicts(steamid, ref_tick)
            ref_verdict = next(iter(verdicts)) if verdicts is not None and len(verdicts) == 1 else None
        else:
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
        if not ok:
            note(mismatches, "shot timing", f"server tick {tick}: HUD {verdict} {ticks} ticks ('{b['text']}'), "
                                            f"reference {expected} (its shot on {ref_tick})")
        # Whose stop: the reference's accurate stretch starts on a drop of its modifier (a hit) or not.
        if ok and verdict == "accurate" and expected >= 0 and logs_hit_stops:
            ref_by_hit = reference_hit(reference, steamid, ref_tick - expected)
            if ref_by_hit is not None:
                same = b["by_hit"] == ref_by_hit
                tallies["hit stop"].add(same, same)
                if not same:
                    starts = "starts" if ref_by_hit else "does not start"
                    note(mismatches, "hit stop", f"server tick {tick}: HUD '{b['text']}', reference stretch from "
                                                 f"{ref_tick - expected} {starts} on a hit")


def compare_recovering_timing(steamid, demo_tick, burst, rules, shots, offset, tallies, mismatches):
    """A RECOVERING burst's shot row: its text is what its ticks read with the word for its cause ("timing text"), and
    the cause and ticks are Rule F's for the reference's shot within a tick ("shot timing"). Not checked without a
    cause line and ticks: the HUD couldn't tell the cause (a mode change it can't see, finding 51)."""
    ticks, text = burst["ticks"], burst["text"]
    if ticks < 0 and text == "":
        return
    cause = next((c for c, verb in CAUSE_VERBS.items() if text.split(" ")[0] == verb), None)
    expected = timing_text("recovering", ticks, cause=cause) if cause is not None and ticks >= 0 else None
    ok = expected is not None and text == expected
    tallies["timing text"].add(ok, ok)
    if not ok:
        note(mismatches, "timing text", f"demo tick {demo_tick}: '{text}' for recovering {ticks} ticks")
    if rules is None or shots is None:
        return
    tick = demo_tick + burst["shift"] + offset
    candidates = [t for t in shots.get(steamid, []) if abs(t - tick) <= SHOT_TOLERANCE]
    if not candidates:
        return  # "shots real" counts it
    ref_tick = min(candidates, key=lambda t: (abs(t - tick), t))
    judged = rules.at(steamid, ref_tick)
    options = {(f[1], f[2]) for f in (judged.fresh or ()) if f[0] == "recovering"} if judged is not None else set()
    if not options:
        return  # "shot verdict" counts it
    ok = any(c == cause and abs(ticks - t) <= JITTER for c, t in options)
    tallies["shot timing"].add(ok, any(c == cause and ticks == t for c, t in options))
    if not ok:
        want = ", ".join(f"{c} {t} ticks" for c, t in sorted(options))
        note(mismatches, "shot timing", f"server tick {tick}: HUD '{text}' ({ticks} ticks), Rule F {want} "
                                        f"(its shot on {ref_tick})")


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
        if problems:
            note(mismatches, "glide", f"demo tick {demo_tick} at {fraction:.2f}: " + "; ".join(problems))


def load_undrawn(path):
    """hud-undrawn.csv, the ticks the game drew no frame on with the keys the lanes show for them (G13): (rows, rows
    left out)."""
    rows, left_out = read_log(path)
    for r in rows:
        r["tick"] = int(r["demo_tick"])
    return rows, left_out


def compare_undrawn(undrawn, reference, key_offset, tallies, mismatches, lead=None):
    """The keys filled in for undrawn ticks, against the reference's at the keys' own offset. lead: the log's keys_tick
    minus its shown tick (shown_lead), to line them up by their keys_tick as the log's rows are."""
    missing = 0
    for r in undrawn:
        if r["buttons_valid"] != "1":
            missing += 1
            continue
        shown = r["tick"]
        if lead is not None and r.get("keys_tick", "") not in ("", "-1") \
                and abs(int(r["keys_tick"]) - lead - r["tick"]) <= MAX_SHOWN_SHIFT:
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
        if not ok:
            note(mismatches, "filled keys", f"demo tick {r['tick']}: HUD keys {buttons:#x}, reference {ref.buttons:#x}")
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
        if not ok:
            note(mismatches, "round", f"HUD round changed between demo ticks {before} and {after}, no reference "
                                      "round start there")
    stretches = watched_stretches(rows)
    for s in starts:
        # Only starts the log watched across, with room either side.
        if not is_watched(stretches, s - ROUND_TOLERANCE - 1, s + ROUND_TOLERANCE + 1):
            continue
        ok = any(before - ROUND_TOLERANCE <= s <= after + ROUND_TOLERANCE for before, after in changes)
        tallies["round"].add(ok, any(before < s <= after for before, after in changes))
        if not ok:
            note(mismatches, "round", f"reference round start at demo tick {s}, the HUD's counter didn't change")


def load_tally_shots(path):
    """hud-shots.csv, every shot the first-shot tally took, as it took it (G12): (rows, rows left out). Since 5 Nov 2026
    it has the verdict's source (fb or speed, "verdict_source", read as "shot_source", as the log's) and a RECOVERING
    shot's cause."""
    rows, left_out = read_log(path, {"verdict_source": "shot_source"})
    for r in rows:
        r["tick"] = int(r["demo_tick"])
    return rows, left_out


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


def reference_verdicts(reference, steamid, tick, limits, limit=None):
    """The verdicts the reference allows for a shot on this server tick: the set over JITTER ticks either side, so a
    shot next to a change may read either way. None when it can't tell (no row, no measured limit). limit: as for
    reference_shot_verdict."""
    verdicts = {reference_shot_verdict(reference, steamid, tick + d, limits, limit) for d in range(-JITTER, JITTER + 1)}
    return None if None in verdicts else verdicts


def compare_tally_shots(shot_rows, stretches, reference, shots, offset, limits, tallies, mismatches, unmeasured,
                        rules=None):
    """Every player's shots in the first-shot tally against the reference's, in the stretches the log watched. rules:
    GameRules, for a tally that judges shots by the game's record (judges_by_record)."""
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
            if not found:
                note(mismatches, "tally found", f"server tick {tick}: player {steamid}'s reference shot not in the "
                                                "tally")
        for i, tick in enumerate(game_ticks):
            if not inside(tick):
                continue
            real = i in paired_game
            tallies["tally real"].add(real, any(ii == i for ii, _ in same))
            if not real:
                note(mismatches, "tally real", f"server tick {tick}: player {steamid}'s tally shot "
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
                if not ok:
                    note(mismatches, "tally speed", f"server tick {ref_tick}: player {steamid}'s tally speed "
                                                    f"{float(r['speed']):.1f} ({r['source']}), reference "
                                                    f"{ref.speed:.1f}")
            if r["verdict"] == "unknown":
                unmeasured["tally unknown"] = unmeasured.get("tally unknown", 0) + 1
                continue
            if rules is not None:
                label, judged = f"server tick {ref_tick}, player {steamid}", rules.at(steamid, ref_tick)
                check_source("tally source", label, r.get("shot_source", ""), judged, rules, tallies, mismatches)
                if judged is not None:
                    check_cause("tally cause", label, r["verdict"], r.get("cause", ""), "", judged, rules.interval,
                                tallies, mismatches)
                verdicts = rules.verdicts(steamid, ref_tick)
            else:
                verdicts = reference_verdicts(reference, steamid, ref_tick, limits)
            if verdicts is None:
                unmeasured["shots"] += 1
                continue
            if len(verdicts) != 1:
                continue
            ok = r["verdict"] in verdicts
            tallies["tally verdict"].add(ok, ok)
            if not ok:
                note(mismatches, "tally verdict", f"server tick {ref_tick}: player {steamid}'s tally {r['verdict']} "
                                                  f"({r['source']}), reference {verdicts.pop()} at {ref.speed:.1f}")


def expected_bursts(reference, steamid, shot_ticks, starts, stretches, offset, limits, unknown_ticks=(),
                    weapons=None, verdicts_of=None):
    """The bursts the tally should count for one player from the reference alone, in demo ticks:
    [(first tick, round index, possible verdicts, possible "counts" values)].

    A burst is shots in one round (round index: the last reference round start at or before the shot) fired before
    the gun recovered from the one before (the burst rule, RecoveryClock). It counts when the gun's window before its
    first shot (recovery_window_ticks) was watched. Where the HUD's tick may differ by a tick from the reference's (a
    shot a tick from recovering, a watched stretch beginning right there), either answer is allowed. unknown_ticks:
    demo ticks where the tally judged this player's shot "unknown" (ground state or speed not known, G5): such a first
    shot isn't counted. weapons: load_weapon_recovery(). verdicts_of(steamid, server tick): the verdicts a shot may
    have (GameRules.verdicts, for a log that judges shots by the game's record); the speed rule's by default."""
    weapons = load_weapon_recovery() if weapons is None else weapons
    if verdicts_of is None:
        def verdicts_of(steamid, tick):
            return reference_verdicts(reference, steamid, tick, limits)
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
        verdicts = verdicts_of(steamid, server_tick) or {"accurate", "recovering", "borderline", "moving", "in_air"}
        counted = {is_watched(stretches, tick - window + d, tick) for d in (-JITTER, 0, JITTER)}
        if maybe_continuation:
            counted.add(False)
        if any(abs(u - tick) <= SHOT_TOLERANCE for u in unknown_ticks):
            counted = {False}
        bursts.append((tick, round_index, verdicts, counted))
    return bursts


FIRST_SHOT_COLUMNS = ("round_total", "round_accurate", "demo_total", "demo_accurate")  # hud-ticks.csv's counts


def compare_first_shots(rows, reference, shots, rounds, offset, limits, tallies, mismatches, shot_rows=None,
                        rules=None, weapons=None):
    """The panel's first-shot count (hud-ticks.csv round_* / demo_* / partial_round) against what the reference's
    shots, verdicts and round starts give for the watched stretches, on each tick of the log. shot_rows: hud-shots.csv,
    for the shots the tally judged unknown. rules: GameRules, for a log that judges shots by the game's record
    (judges_by_record): a RECOVERING first shot counts, not as accurate. weapons: load_weapon_recovery()."""
    if not rows or "round_total" not in rows[0]:
        return
    verdicts_of = rules.verdicts if rules is not None else None
    weapons = load_weapon_recovery() if weapons is None else weapons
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
                                             limits, unknown[steamid], weapons, verdicts_of)
        bursts = cache[steamid]
        round_index = bisect.bisect_right(starts, tick) - 1
        # Too close to a shot or a round start to say which side of it the tick is.
        if any(abs(b[0] - tick) <= SHOT_TOLERANCE for b in bursts) \
                or any(abs(s - tick) <= ROUND_TOLERANCE for s in starts):
            continue
        low = dict.fromkeys(FIRST_SHOT_COLUMNS, 0)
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
        if not ok:
            note(mismatches, "first shots", f"demo tick {tick}: " + ", ".join(problems))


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


SHOT_DETAIL_COLUMNS = ("shot_source", "shot_cause", "shot_cause_ms", "shot_punch_deg", "shot_punched",
                       "shot_punch_early_ms", "shot_punch_gone_ms")


def shot_details(r, count):
    """The per-shot columns of a log row that judges shots by the game's record (SHOT_DETAIL_COLUMNS), one dict per
    shot of the row: a column with one value per shot (space separated), or on a row with one shot its value. None per
    shot in an older log, or where a row's several shots can't be told apart."""
    if "shot_source" not in r:
        return [None] * count
    values = {name: (r.get(name) or "").split() for name in SHOT_DETAIL_COLUMNS}
    out = []
    for n in range(count):
        details = {}
        for name, parts in values.items():
            if len(parts) == count:
                details[name] = parts[n]
            elif not parts or count == 1:
                details[name] = " ".join(parts)
            else:
                details = None
                break
        out.append(details)
    return out


def cause_name(text):
    """A cause as Rule F names it (drew, scoped, landing), from the HUD's wording; "" for none."""
    text = (text or "").strip().lower()
    for name, starts in (("drew", ("drew", "draw", "redr", "re-dr")), ("scoped", ("scop", "zoom", "mode")),
                         ("landing", ("land",))):
        if text.startswith(starts):
            return name
    return text


def expected_source(judged, has_records):
    """The verdict sources the HUD may give a shot: "fb" where the reference's record gives Rule V's term, "speed"
    without a record; either on a landing tick without Extra. None when the reference has no records at all."""
    if not has_records:
        return None
    if judged is None:
        return {"speed"}
    return {"fb"} if judged.exact else {"fb", "speed"}


def logged_step(text):
    """The rounding step of a number as the log wrote it: 0.001 for "1.234"."""
    return 10.0 ** -len(text.split(".")[1]) if "." in text else 1.0


def check_source(check, label, source, judged, rules, tallies, mismatches):
    """The source the HUD judged a shot by ("fb" or "speed") against the reference's record of it (judged, None
    without one)."""
    allowed = expected_source(judged, rules.has_records)
    if source and allowed is not None:
        ok = source in allowed
        tallies[check].add(ok, ok)
        if not ok:
            note(mismatches, check, f"{label}: HUD judged by {source}, reference "
                                    f"{'has a record' if judged is not None else 'has no record'}")


def check_fresh(label, verdict, judged, tallies, mismatches):
    """Rule F's call on a burst's first shot that Rule V calls accurate, where the call is certain."""
    certain_first = judged.term == {"accurate"} and judged.starts == {True} and judged.fresh is not None
    calls = {f[0] for f in judged.fresh} if judged.fresh is not None else set()
    if not (certain_first and len(calls) == 1 and verdict in ("accurate", "recovering")):
        return
    expected = calls.pop()
    ok = verdict == expected
    tallies["fresh penalty"].add(ok, ok)
    if not ok:
        fresh = next(iter(judged.fresh))
        note(mismatches, "fresh penalty", f"{label}: HUD {verdict}, Rule F {expected}"
                                          + (f" ({fresh[1]} {fresh[2]} ticks before)" if fresh[1] else ""))


def check_cause(check, label, verdict, cause_text, ms_text, judged, interval, tallies, mismatches):
    """A RECOVERING shot's cause against Rule F's, and its time (ms_text; "" when the log has none) within a tick. Not
    checked when the HUD names none it could tell ("unknown": a mode change it can't see, finding 51)."""
    options = {(f[1], f[2]) for f in judged.fresh or () if f[0] == "recovering"}
    cause = cause_name(cause_text)
    if verdict != "recovering" or not options or cause == "unknown":
        return
    ms = number(ms_text)
    interval_ms = 1000 * interval
    if ms is not None:
        ok = any(c == cause and abs(ms - t * interval_ms) <= interval_ms * JITTER + 0.5 for c, t in options)
        strict = any(c == cause and abs(ms - t * interval_ms) <= 0.5 for c, t in options)
    else:
        ok = strict = any(c == cause for c, _ in options)
    tallies[check].add(ok, strict)
    if not ok:
        want = ", ".join(f"{c} {t * interval_ms:.0f} ms" for c, t in sorted(options))
        note(mismatches, check, f"{label}: HUD '{cause_text}' {ms_text} ms, Rule F {want}")


def check_punch(label, details, judged, tallies, mismatches):
    """Rule P's mark, and on a shot both call punched its times: how long before clean it was fired, and when the
    punch read 0 (the panel's strip)."""
    if judged.mark is None or details.get("shot_punched", "") not in ("0", "1"):
        return
    offset, cone, punched = judged.mark
    said = details["shot_punched"] == "1"
    either = abs(offset - cone) <= PUNCH_TOLERANCE
    ok = said == punched or either
    text = details.get("shot_punch_deg", "")
    logged = number(text)
    if logged is not None and (said or logged > 0):
        ok &= abs(logged - offset) <= PUNCH_TOLERANCE + logged_step(text) / 2
    tallies["punch"].add(ok, ok and not either)
    if not ok:
        note(mismatches, "punch", f"{label}: HUD punched {int(said)} {text} deg, reference {offset:.4f} deg "
                                  f"against a cone of {cone:.4f}")
    times = punch_times(judged.shot) if said and punched else None
    early, gone = number(details.get("shot_punch_early_ms", "")), number(details.get("shot_punch_gone_ms", ""))
    if times is not None and early is not None and gone is not None:
        at, clean, zero = times
        want_early, want_gone = (clean - at) * PUNCH_TICK_MS, zero * PUNCH_TICK_MS
        ok = (abs(early - want_early) <= PUNCH_MS_TOLERANCE + 0.005 and
              abs(gone - want_gone) <= PUNCH_MS_TOLERANCE + 0.005)
        tallies["punch time"].add(ok, ok)
        if not ok:
            note(mismatches, "punch time", f"{label}: HUD clean in {early} ms, gone {gone} ms; reference "
                                           f"{want_early:.2f} and {want_gone:.2f}")


def check_game_shot(label, verdict, details, judged, rules, tallies, mismatches, unmeasured):
    """The checks of one shot of the log against the reference's record of it (judged, None without one): its verdict
    source, Rule F's call and cause, Rule P's mark."""
    if details is None:
        unmeasured["shots without details"] = unmeasured.get("shots without details", 0) + 1
        return
    check_source("shot source", label, details.get("shot_source", ""), judged, rules, tallies, mismatches)
    if judged is None:
        return
    check_fresh(label, verdict, judged, tallies, mismatches)
    check_cause("shot cause", label, verdict, details.get("shot_cause", ""), details.get("shot_cause_ms", ""), judged,
                rules.interval, tallies, mismatches)
    check_punch(label, details, judged, tallies, mismatches)


def compare_shots(shot_rows, eligible_ticks, reference, shots, tallies, mismatches, limits, unmeasured, rules=None):
    """The shot checks for one log. shot_rows: {steamid: [(server tick, verdict, details), ...]}, one per shot
    (details: shot_details); eligible_ticks: {steamid: {server tick, ...}} where the HUD showed a gun and the tick
    counts. limits: the reference's own thresholds (load_limits). rules: GameRules for a log that judges shots by the
    game's record; None, the speed rule."""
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

        game = sorted(shot_rows.get(steamid, []), key=lambda g: (g[0], g[1]))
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
            if not found:
                note(mismatches, "shots found", f"server tick {tick}: reference shot, none in the HUD")
        for i, (tick, *_) in enumerate(game):
            if not inside(tick):
                continue
            real = i in paired_game
            tallies["shots real"].add(real, i in same_tick_game)
            if not real:
                note(mismatches, "shots real", f"server tick {tick}: HUD shot, none in the reference")

        for i, j in pairs:
            tick, verdict, details = game[i]
            if not inside(tick):
                continue
            ref_tick = expected[j]
            ref = reference.get(steamid, ref_tick)
            if ref is None or ref.airborne is None:
                continue
            judged = None
            if rules is not None:
                judged = rules.at(steamid, ref_tick)
                if verdict != "unknown":
                    check_game_shot(f"server tick {ref_tick}", verdict, details, judged, rules, tallies, mismatches,
                                    unmeasured)
                verdicts = rules.verdicts(steamid, ref_tick)
            else:
                verdicts = reference_verdicts(reference, steamid, ref_tick, limits)
            if verdicts is None:
                unmeasured["shots"] += 1
                continue
            if len(verdicts) != 1:
                continue
            if verdict == "unknown":
                unmeasured["unknown"] += 1
                continue
            if rules is not None:
                ok = verdict in verdicts
                tallies["shot verdict"].add(ok, ok)
                if not ok:
                    note(mismatches, "shot verdict",
                         f"server tick {ref_tick}: HUD {verdict}, reference {next(iter(verdicts))} by "
                         + ("its record" if judged is not None and judged.exact else "the speed rule")
                         + f" (speed {ref.speed:.1f}, airborne {int(ref.airborne)})")
                continue
            threshold = reference_shot_limit(reference, steamid, ref_tick, limits)
            tallies["shot verdict"].add(verdict in verdicts, verdict == reference_verdict(ref, threshold))
            if verdict not in verdicts:
                note(mismatches, "shot verdict",
                     f"server tick {ref_tick}: HUD {verdict}, reference {reference_verdict(ref, threshold)} "
                     f"(speed {ref.speed:.1f}, threshold {threshold:.1f}, airborne {int(ref.airborne)})")


def compare(rows, reference, offset, key_offset, limits, shots=None, hurts=None, rules=None, attacks=None):
    """Tallies every check for one log. key_offset None skips the keys. limits: the reference's own thresholds
    (load_limits). shots None skips the shot checks; hurts (load_hurts) None the hit cause check. rules: GameRules, for
    a log that judges shots by the game's record (judges_by_record). attacks (load_attacks) None skips "connected"."""
    tallies = {name: Tally() for name in CHECKS}
    unmeasured = {"ticks": 0, "shots": 0, "unknown": 0}
    scope = Tally()
    spikes = []
    mismatches = defaultdict(list)
    has_button_validity = bool(rows) and "buttons_valid" in rows[0]
    has_shots = shots is not None and bool(rows) and "shots" in rows[0]
    shot_rows = defaultdict(list)
    eligible_ticks = defaultdict(set)
    eligible = 0
    has_hits = bool(rows) and "is_hit" in rows[0]
    has_slowed = bool(rows) and "shown_modifier" in rows[0]
    game_hits = set()      # (steamid, server tick) the HUD marked
    reference_drops = []   # (steamid, server tick) of the reference's drops on ticks the log checks

    for r in rows:
        if r["paused"] != "0" or r["skipping"] != "0" or r["alive"] != "1" or not r["settled"]:
            continue
        steamid, tick = r["steamid"], r["shown"] + offset
        # Shots before the reference-row test: the parser now and then reads two ticks in one frame and has no row
        # for the first, and a shot the HUD shows on that tick still has its partner a tick away.
        limit = number(r["threshold"])
        # A tick with a shot limit counts for the shot checks (shot_threshold, logs since 4 Nov 2026: the tick
        # before's; a shot with a record is judged by its mode's, finding 49).
        shot_limit = number(r["shot_threshold"]) if "shot_threshold" in r else \
            (limit if r["shows_threshold"] == "1" else None)
        if has_shots and r["shows_threshold"] == "1" and limit is not None:
            eligible_ticks[steamid].add(tick)
        if has_shots and "shot_ticks" in r:
            # Each shot on its own tick, which can be before the row's when the game skipped ticks (logs since G15).
            if shot_limit is not None:
                eligible_ticks[steamid].add(tick)
            entries = r["shot_ticks"].split()
            for entry, details in zip(entries, shot_details(r, len(entries))):
                shot_tick, verdict = entry.split(":")
                # On the row's shown clock: the HUD logs a shot as the frame's demo tick minus its ticks before
                # the tick shown.
                shot_rows[steamid].append((int(shot_tick) + r["shift"] + offset, verdict, details))
        elif has_shots and shot_limit is not None:
            eligible_ticks[steamid].add(tick)
            count = int(r["shots"] or 0)
            for details in shot_details(r, count):
                shot_rows[steamid].append((tick, r["shot_verdict"], details))

        if attacks is not None and r.get("shot_hits_enemy") in ("0", "1") and int(r["shots"] or 0) > 0:
            # One answer for the row's shots (the shot row's, by the record of their tick): checked when they're on
            # one tick.
            if "shot_ticks" in r and r["shot_ticks"].split():
                shot_ticks = {int(entry.split(":")[0]) + r["shift"] + offset for entry in r["shot_ticks"].split()}
            else:
                shot_ticks = {tick}
            if len(shot_ticks) == 1:
                shot_tick = shot_ticks.pop()
                damage = attacks.get(steamid, [])
                shown = r["shot_hits_enemy"] == "1"
                near = any(shot_tick - JITTER <= t <= shot_tick + JITTER for t in damage)
                tallies["connected"].add(shown == near, shown == (shot_tick in damage))
                if shown != near:
                    note(mismatches, "connected", f"tick {r['tick']} (server {shot_tick}): HUD "
                                                  f"{'a line' if shown else 'no line'}, the reference "
                                                  f"{'has' if near else 'has no'} gun damage to an enemy by the shooter")

        if "live_state" in r and r["live_state"] and limit is not None:
            # At full speed the panel draws the tick's own speed; the per-frame blend is the glide check's.
            if float(r["timescale"] or 1) > 0.5:
                ok, word, line = panel_text_matches(r["live_state"], r["distance_text"], r["shows_threshold"] == "1",
                                                    ground_state(r["on_ground"]), float(r["speed"]), limit)
                tallies["panel text"].add(ok, ok)
                if not ok:
                    note(mismatches, "panel text", f"tick {r['tick']}: HUD {r['live_state']} '{r['distance_text']}', "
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
                if not ok:
                    note(mismatches, "hits real", f"tick {r['tick']} (server {tick}): HUD hit, no drop of the "
                                                  f"reference's modifier within {JITTER}")
                if hurts is not None:
                    events = hurts.get(steamid, [])
                    ok = any(tick - HIT_CAUSE_TICKS - JITTER <= t <= tick + JITTER for t in events)
                    strict = any(tick - HIT_CAUSE_TICKS <= t <= tick for t in events)
                    tallies["hit cause"].add(ok, strict)
                    if not ok:
                        note(mismatches, "hit cause", f"tick {r['tick']} (server {tick}): HUD hit, no player_hurt "
                                                      f"0-{HIT_CAUSE_TICKS} ticks before")
            if reference_hit(reference, steamid, tick):
                reference_drops.append((steamid, tick))

        shown = number(r["shown_modifier"]) if has_slowed else None
        if shown is not None and ref.modifier is not None and min(shown, ref.modifier) < SLOWED_BELOW:
            def same(x):
                return x is not None and x.modifier is not None and abs(x.modifier - shown) <= SLOWED_TOLERANCE

            ok = any(same(reference.get(steamid, tick + d)) for d in range(-JITTER, JITTER + 1))
            tallies["slowed"].add(ok, same(ref))
            if not ok:
                note(mismatches, "slowed", f"tick {r['tick']} (server {tick}): HUD {shown:.4f} "
                                           f"'{slowed_text(shown) or 'not slowed'}', reference {ref.modifier:.4f} "
                                           f"'{slowed_text(ref.modifier) or 'not slowed'}'")

        near = window(reference, steamid, tick, JITTER)
        game_speed = float(r["speed"])
        source = r["speed_source"]
        if source in ("networked", "delta"):
            ok = speed_matches(game_speed, source, near)
            tallies["speed"].add(ok, speed_matches(game_speed, source, [ref]))
            if not ok:
                note(mismatches, "speed", f"tick {r['tick']}: HUD {game_speed:.1f} ({source}), reference "
                                          f"{ref.speed:.1f}")
        # A spike is a speed the player didn't have: landing from a fall can be one (410 u/s on MM_1, in the
        # reference too), and the speed check judges that.
        if game_speed > SPIKE_SPEED and not speed_matches(game_speed, source, near):
            spikes.append(r["tick"])

        if r["shows_threshold"] == "1" and r.get("on_ground") == "-1":
            unmeasured["unknown ticks"] = unmeasured.get("unknown ticks", 0) + 1

        if r["shows_threshold"] == "1" and limit is not None:
            # The HUD's threshold against the reference's, away from weapon and scope switches.
            ref_limits = {reference_limit(x, limits) for x in window(reference, steamid, tick, JITTER + 2)}
            if None in ref_limits:
                unmeasured["ticks"] += 1
            elif len(ref_limits) == 1:
                ref_limit = ref_limits.pop()
                ok = abs(limit - ref_limit) <= LIMIT_TOLERANCE
                tallies["limit"].add(ok, ok)
                if not ok:
                    note(mismatches, "limit", f"tick {r['tick']}: HUD {limit:.2f}, reference {ref_limit:.2f} "
                                              f"(weapon {ref.weapon_def}, mode {ref.weapon_mode or '-'}, "
                                              f"scoped {int(ref.scoped)})")

        if r["shows_threshold"] == "1" and limit is not None:
            around = window(reference, steamid, tick, JITTER + 1)
            ref_limits = [reference_limit(x, limits) for x in around]
            if all(x is not None for x in around) and None not in ref_limits:
                states = {x.speed > (x_limit + THRESHOLD_SLACK) for x, x_limit in zip(around, ref_limits)}
                if len(states) == 1:
                    game_above = r["above_threshold"] == "1"
                    ref_limit = ref_limits[len(around) // 2]
                    tallies["threshold"].add(game_above in states,
                                             game_above == (ref.speed > (ref_limit + THRESHOLD_SLACK)))
                    if game_above not in states:
                        note(mismatches, "threshold", f"tick {r['tick']}: HUD {'above' if game_above else 'below'} "
                                                      f"{limit:.1f} at {game_speed:.1f}, reference {ref.speed:.1f} "
                                                      f"against {ref_limit:.1f}")

        around = window(reference, steamid, tick, JITTER + 2)
        definitions = {x.weapon_def for x in around if x is not None}
        if len(definitions) == 1 and ref.weapon_def and int(r["weapon_def"] or 0) > 0:
            ok = r["weapon_def"] == ref.weapon_def
            tallies["weapon"].add(ok, ok)
            if not ok:
                note(mismatches, "weapon", f"tick {r['tick']}: HUD {r['weapon_def']}, reference {ref.weapon_def}")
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
                if game_on_ground not in states:
                    note(mismatches, "ground", f"tick {r['tick']}: HUD "
                                               f"{'on the ground' if game_on_ground else 'in the air'}, reference "
                                               f"{'in the air' if ref.airborne else 'on the ground'}")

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
        if not ok:
            note(mismatches, "hits found", f"server tick {tick}: the reference's modifier drops, no HUD hit within "
                                           f"{JITTER}")
    if has_shots:
        compare_shots(shot_rows, eligible_ticks, reference, shots, tallies, mismatches, limits, unmeasured, rules)
    if rows and "burst_tick" in rows[0]:
        compare_timing(rows, reference, offset, shots, limits, tallies, mismatches, rules)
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
        if unmeasured.get("shots without details"):
            lines.append(f"  {'shot details':<13} {'info':<7} {unmeasured['shots without details']} shots logged "
                         "several on a row without per-shot values, not in the source, cause and punch checks")
        n = unmeasured.get("rows left out")
        if n:
            lines.append(f"  {'left out':<13} {'info':<7} {n} {'row' if n == 1 else 'rows'} of the logs not read: a "
                         "wrong number of fields (cut off when the game closed)")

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
    weapons = load_weapon_recovery()

    games = []
    left_out = Counter()  # {log: rows left out of it and the files next to it}
    for path in args.game:
        rows, left_out[path] = load_game(path)
        games.append((path, rows))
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
            tally_shots[path], n = load_tally_shots(shots_path)
            left_out[path] += n
            first, last = rows[0]["tick"], max(r["tick"] for r in rows)
            for steamid in {r["steamid"] for r in tally_shots[path]} - {"0"}:
                low, high = wanted.get(steamid, (first, last))
                wanted[steamid] = (min(low, first), max(high, last))
    # Rule F looks back to a player's last shot with the gun, or FRESH_EVENT_LOOKBACK_TICKS.
    margin = MAX_OFFSET + MAX_KEY_SHIFT + ALIVE_TICKS + JITTER + 3 + FRESH_EVENT_LOOKBACK_TICKS
    wanted = {steamid: (low - margin, high + margin) for steamid, (low, high) in wanted.items()}
    reference = Reference.load(args.reference, wanted)
    shots = None
    rules = None
    if args.shots:
        shots, source = load_shots(args.shots, wanted)
        names = {"fire_bullets": "the game's FireBullets records", "game_event": "weapon_fire game events",
                 "last_shot_time": "m_fLastShotTime changes"}
        print(f"Reference shots: {sum(len(t) for t in shots.values())} in range, from {names[source]}")
        rules = GameRules(reference, load_fire_bullets(args.shots, set(wanted)), limits, weapons)

    rounds = load_rounds(args.rounds) if args.rounds else None
    hurts = load_hurts(args.hurts, wanted) if args.hurts else None
    attacks = load_attacks(args.hurts, wanted) if args.hurts else None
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
        log_rules = rules if judges_by_record(rows) else None
        result = compare(rows, reference, offset, key_offset, limits, shots, hurts, log_rules, attacks)
        frames_path = path.with_name(path.stem + ".frames.csv")
        if frames_path.exists():
            settled = {r["tick"] for r in rows if r["settled"]}
            frames, n = load_frames(frames_path)
            left_out[path] += n
            compare_glide(frames, settled, reference, offset, limits, result["tallies"], result["mismatches"])
        undrawn_path = path.with_name(path.stem + ".undrawn.csv")
        if undrawn_path.exists() and key_offset is not None:
            undrawn, n = load_undrawn(undrawn_path)
            left_out[path] += n
            result["unmeasured"]["undrawn without keys"] = compare_undrawn(
                undrawn, reference, key_offset, result["tallies"], result["mismatches"], shown_lead(rows))
        # The tally and the round counter keep the demo's own tick counter.
        demo_offset = offset
        if args.offset is None and path in tally_shots and shots is not None:
            demo_offset = find_demo_offset(tally_shots[path], shots, offset)
        if rounds is not None:
            compare_rounds(rows, rounds, demo_offset, result["tallies"], result["mismatches"])
        if path in tally_shots and shots is not None:
            tally_rules = rules if judges_by_record(tally_shots[path]) else None
            compare_tally_shots(tally_shots[path], watched_stretches(rows), reference, shots, demo_offset, limits,
                                result["tallies"], result["mismatches"], result["unmeasured"], tally_rules)
        if rounds is not None and shots is not None:
            compare_first_shots(rows, reference, shots, rounds, demo_offset, limits, result["tallies"],
                                result["mismatches"], tally_shots.get(path), log_rules, weapons)
        if left_out[path]:
            result["unmeasured"]["rows left out"] = left_out[path]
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
            "file": str(path), "rows": len(rows), "eligible": result["eligible"], "offset": offset,
            "demo_offset": demo_offset,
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
        }, indent=2) + "\n", encoding="utf-8", newline="\n")
    return 0 if verdict == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
