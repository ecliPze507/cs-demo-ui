"""G2 ground truth: what the game's own per-shot accuracy log says about the HUD's model.

Joins the server's FireBullets lines (stdout.txt, from weapon_accuracy_logging) with the demo's state at each shot
(shots.csv, from match.exe) by the shot's time, then answers:

  1. Speed: which speed the game judges a shot by: the demo's horizontal speed at the shot's tick, at the tick
     before, or something between them for a shot between ticks.
  2. Threshold: up to what fraction of the weapon's max speed moving adds no inaccuracy (the HUD: 0.34).
  3. Curve: how the movement inaccuracy grows above it, walking and running.
  4. Verdicts: the HUD's rule (on the ground and under 0.34 x max speed by more than 0.05 u/s; within 0.05 u/s
     either way borderline, on the shot's tick) against the game's own answer (no movement or air inaccuracy in the
     shot), and the rule before finding 32 (0.342 x max).

Without movement, the logged inaccuracy is the weapon's m_fAccuracyPenalty of the tick before, less what it has
recovered by the shot's moment (a Glock right after a shot recovers up to 0.0025 in a tick). Movement and air only
add to it, so a shot has a movement term when its inaccuracy is above the tick before's penalty.

Usage: python tools/g2/analyze.py <run dir>...   (each with stdout.txt and shots.csv)
"""

import csv
import math
import os
import re
import sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
TABLE = os.path.join(HERE, '..', '..', 'plugin', 'cs2-server-plugin', 'hud_weapon_speeds.generated.h')

FIRE = re.compile(r'FireBullets @\s*([\d.]+) \[ (.*?) \]: inaccuracy=([\d.]+)\s+spread=([\d.]+)\s+'
                  r'max dispersion=([\d.]+)\s+mode=\s*(\d+)\s+vel=\s*([\d.]+)\s+seed=\s*(-?\d+)\s*(.*)$')

TICK = 1 / 64
# The HUD's rule, hud_weapon.h: accurate under 0.34 of max speed by more than 0.05 u/s, borderline within 0.05 u/s
# either way (finding 33). Before finding 32 the slack was 0.002 of the max speed, all of it counted accurate.
HUD_FRACTION = 0.34
HUD_SLACK = 0.05
OLD_SLACK_FRACTION = 0.002
# A rise above the tick before's penalty smaller than this counts as none (the log prints 6 decimals).
ZERO = 0.00001
# The same speed: the demo's quantised velocity against the server's float.
SAME_SPEED = 0.05


def max_speeds():
    speeds = {}
    for line in open(TABLE, encoding='utf-8'):
        m = re.match(r'\s*\{(\d+), "(\w+)", ([\d.]+)f, ([\d.]+)f', line)
        if m:
            speeds[int(m.group(1))] = (m.group(2), float(m.group(3)), float(m.group(4)))
    return speeds


def read_fires(path):
    fires = []
    for line in open(path, encoding='utf-8', errors='replace'):
        m = FIRE.search(line)
        if m:
            fires.append({'time': float(m.group(1)), 'label': m.group(2), 'inaccuracy': float(m.group(3)),
                          'spread': float(m.group(4)), 'mode': int(m.group(6)), 'vel': float(m.group(7)),
                          'state': m.group(9).strip()})
    return fires


def read_shots(path):
    rows = list(csv.DictReader(open(path, encoding='utf-8')))
    for r in rows:
        for k, v in r.items():
            if k not in ('player', 'weapon'):
                r[k] = float(v)
    return rows


def join(fires, shots):
    """Each logged shot with the demo row of the same time."""
    by_time = defaultdict(list)
    for s in shots:
        by_time[round(s['shot_time'], 3)].append(s)
    joined, unmatched, ambiguous = [], 0, 0
    for fire in fires:
        cands = [s for s in by_time.get(round(fire['time'], 3), []) if abs(s['shot_time'] - fire['time']) < 2e-6]
        if len(cands) == 1:
            joined.append((fire, cands[0]))
        elif cands:
            ambiguous += 1
        else:
            unmatched += 1
    return joined, unmatched, ambiguous


def load(dirs):
    speeds = max_speeds()
    rows = []
    for d in dirs:
        fires = read_fires(os.path.join(d, 'stdout.txt'))
        shots = read_shots(os.path.join(d, 'shots.csv'))
        joined, unmatched, ambiguous = join(fires, shots)
        print(f'{d}: {len(fires)} logged shots, {len(shots)} demo shots, {len(joined)} joined, '
              f'{unmatched} without a demo row, {ambiguous} ambiguous')
        for fire, shot in joined:
            item = int(shot['item'])
            if item not in speeds:
                continue
            name, run, alt = speeds[item]
            top = alt if fire['mode'] == 1 else run
            rows.append(dict(fire=fire, shot=shot, name=name, max=top, frac=fire['vel'] / top,
                             extra=fire['inaccuracy'] - shot['penalty_prev'],
                             walking=shot['walking'] == 1, run=d))
    return rows


def speed_section(rows):
    print('\n1. The speed the game judges a shot by')
    print(f"   states logged: {dict(Counter(r['fire']['state'] for r in rows))}")
    n = len(rows)
    tick = sum(1 for r in rows if abs(r['fire']['vel'] - r['shot']['speed']) <= SAME_SPEED)
    prev = sum(1 for r in rows if abs(r['fire']['vel'] - r['shot']['speed_prev']) <= SAME_SPEED)
    print(f'   logged speed = the shot tick\'s ({SAME_SPEED} u/s): {tick} of {n}; = the tick before\'s: {prev}')
    differ = [r for r in rows if abs(r['shot']['speed'] - r['shot']['speed_prev']) > 2 * SAME_SPEED]
    on = [r for r in differ if abs(r['fire']['time'] / TICK - round(r['fire']['time'] / TICK)) < 1e-3]
    between = [r for r in differ if r not in on]
    for label, group in (('on a tick', on), ('between ticks', between)):
        t = sum(1 for r in group if abs(r['fire']['vel'] - r['shot']['speed']) <= SAME_SPEED)
        p = sum(1 for r in group if abs(r['fire']['vel'] - r['shot']['speed_prev']) <= SAME_SPEED)
        print(f'   where the two ticks differ, shots {label} ({len(group)}): the tick\'s {t}, the tick before\'s {p}, '
              f'neither {len(group) - t - p}')
    odd = [r for r in differ if abs(r['fire']['vel'] - r['shot']['speed']) > SAME_SPEED
           and abs(r['fire']['vel'] - r['shot']['speed_prev']) > SAME_SPEED]
    for r in odd[:8]:
        s = r['shot']
        part = r['fire']['time'] / TICK - math.floor(r['fire']['time'] / TICK)
        where = (r['fire']['vel'] - s['speed_prev']) / (s['speed'] - s['speed_prev'])
        print(f"     t={r['fire']['time']:.6f} ({part:.2f} into the tick) logged {r['fire']['vel']:.2f}, tick before "
              f"{s['speed_prev']:.2f}, tick {s['speed']:.2f}: {where:.2f} of the way")


def threshold_section(rows):
    ground = [r for r in rows if r['fire']['state'] in ('GROUND', 'GROUND DUCKING')]
    print('\n2. Where moving starts to cost accuracy (on the ground)')
    for label, group in (('running', [r for r in ground if not r['walking']]),
                         ('walking', [r for r in ground if r['walking']])):
        none = [r for r in group if r['extra'] <= ZERO]
        some = [r for r in group if r['extra'] > ZERO]
        print(f'   {label}: {len(none)} shots without a movement term, {len(some)} with one')
        if none:
            top = max(none, key=lambda r: r['frac'])
            print(f"     fastest without: {top['frac']:.5f} of max ({top['name']}, {top['fire']['vel']:.3f} u/s)")
        if some:
            low = min(some, key=lambda r: r['frac'])
            print(f"     slowest with:    {low['frac']:.5f} of max ({low['name']}, {low['fire']['vel']:.3f} u/s, "
                  f"+{low['extra']:.6f})")
        near = sorted((r for r in group if 0.33 <= r['frac'] <= 0.35), key=lambda r: r['frac'])
        print(f'     between 0.33 and 0.35 of max: {len(near)}')
        for r in near[:: max(1, len(near) // 12)]:
            print(f"       {r['frac']:.5f} {r['name']:18} {r['fire']['vel']:8.3f} u/s  +{max(0, r['extra']):.6f}")


def curve_section(rows):
    ground = [r for r in rows if r['fire']['state'] == 'GROUND']
    print('\n3. How the movement term grows (on the ground, standing height)')
    # Each weapon's term at full speed: the median of its shots at 0.96 of max or more.
    full = defaultdict(list)
    for r in ground:
        if r['frac'] >= 0.96 and not r['walking']:
            full[(r['name'], r['fire']['mode'])].append(r['extra'])
    move = {k: sorted(v)[len(v) // 2] for k, v in full.items() if len(v) >= 3 and sorted(v)[len(v) // 2] > 0.01}
    print(f'   weapons with a full-speed value: {len(move)}')
    for label, walking in (('running', False), ('walking', True)):
        points = []
        for r in ground:
            k = (r['name'], r['fire']['mode'])
            if r['walking'] != walking or k not in move or not 0.34 < r['frac'] < 0.95:
                continue
            line = (r['frac'] - 0.34) / (0.95 - 0.34)
            points.append((r['frac'], line, max(r['extra'], 0) / move[k]))
        fit = [(math.log(line), math.log(got)) for _, line, got in points if got > 1e-4 and line > 1e-6]
        power = sum(x * y for x, y in fit) / sum(x * x for x, _ in fit) if fit else float('nan')
        print(f'   {label}: {len(points)} shots between 0.34 and 0.95 of max; '
              f'term / full-speed term ~ line^{power:.3f}, line = (fraction - 0.34) / 0.61')
        buckets = defaultdict(list)
        for frac, line, got in points:
            buckets[math.floor(frac * 20) / 20].append((line, got))
        for b in sorted(buckets):
            v = buckets[b]
            mean_line = sum(l for l, _ in v) / len(v)
            print(f'     {b:.2f}-{b + 0.05:.2f}: {len(v):5} shots, measured {sum(g for _, g in v) / len(v):.3f}, '
                  f'line {mean_line:.3f}, line^{power:.2f} {sum(l ** power for l, _ in v) / len(v):.3f}')


def hud_accuracy(speed, threshold):
    """The HUD's rule, HudSpeedAccuracyFor in hud_weapon.h: borderline within the slack of the threshold either way."""
    if speed > threshold + HUD_SLACK:
        return 'moving'
    return 'borderline' if speed >= threshold - HUD_SLACK else 'accurate'


def verdict_section(rows):
    print("\n4. The HUD's rule against the game's own answer")
    table = Counter()
    old = Counter()
    misses = []
    for r in rows:
        s = r['shot']
        hud = hud_accuracy(s['speed'], r['max'] * HUD_FRACTION) if s['on_ground'] == 1 else 'moving'
        before = s['on_ground'] == 1 and s['speed'] <= r['max'] * (HUD_FRACTION + OLD_SLACK_FRACTION)
        game = r['fire']['state'] in ('GROUND', 'GROUND DUCKING') and r['extra'] <= ZERO
        table[(hud, game)] += 1
        old[(before, game)] += 1
        if (hud == 'accurate') != game and hud != 'borderline':
            misses.append(r)
    print(f"   the rule before finding 32: agrees on {old[(True, True)] + old[(False, False)]}, "
          f"HUD accurate but the game not {old[(True, False)]}, HUD not but the game accurate {old[(False, True)]}")
    print(f"   both accurate {table[('accurate', True)]}, both not {table[('moving', False)]}, "
          f"HUD accurate but the game not {table[('accurate', False)]}, "
          f"HUD not but the game accurate {table[('moving', True)]}")
    print(f"   borderline (the HUD doesn't say): the game accurate {table[('borderline', True)]}, "
          f"not {table[('borderline', False)]}")
    for r in misses[:30]:
        s = r['shot']
        print(f"     t={r['fire']['time']:.6f} {r['name']:16} mode {r['fire']['mode']} {r['fire']['state']:14} "
              f"logged {r['fire']['vel']:7.2f} ({r['frac']:.4f}) demo tick {s['speed']:7.2f} ground {int(s['on_ground'])} "
              f"before {s['speed_prev']:7.2f} ground {int(s['on_ground_prev'])} walking {int(r['walking'])} +{r['extra']:.6f}")


def main(dirs):
    rows = load(dirs)
    print(f'{len(rows)} shots with a known weapon')
    speed_section(rows)
    threshold_section(rows)
    curve_section(rows)
    verdict_section(rows)


if __name__ == '__main__':
    main(sys.argv[1:])
