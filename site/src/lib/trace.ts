// KSCERATO's speed (u/s) and keys per tick, FURIA vs NaVi, Nuke, round 22, AK-47.
// Ticks -90 to +12 around his shot at demo tick 195303 of the HLTV demo, read with tools/reference.
// The panel shows "stopped 31 ms before" for this shot.

export const SPEED = [
  174.4, 178.1, 178.2, 170.4, 162.3, 156.9, 153.7, 152.3, 152.5, 153.7, 155.8, 154.7, 147.7, 143.4, 141.3, 141.2,
  142.5, 136.4, 129.3, 125.3, 123.9, 124.7, 127.2, 130.8, 135.1, 139.8, 144.7, 149.6, 154.5, 159.2, 163.8, 168.2,
  172.4, 176.4, 180.1, 183.6, 182.5, 186.1, 189.5, 192.5, 195.3, 197.9, 200.3, 202.5, 204.5, 206.3, 208.1, 209.6,
  211.1, 212.4, 213.6, 214.8, 215.0, 185.7, 186.7, 187.5, 188.3, 189.1, 178.7, 173.9, 159.7, 137.3, 114.2, 95.1, 80.4,
  71.0, 66.6, 67.2, 71.7, 79.0, 87.9, 97.3, 106.6, 115.6, 124.1, 132.1, 139.6, 146.5, 152.9, 158.8, 164.3, 169.4,
  174.0, 178.3, 182.3, 185.9, 177.2, 144.3, 50.6, 25.8, 2.2, 14.2, 26.2, 38.1, 44.9, 45.7, 46.5, 47.3, 48.1, 48.9,
  49.1, 46.1, 43.0,
];

export const BUTTONS = [
  512, 528, 528, 16, 16, 16, 16, 16, 16, 16, 16, 1040, 1040, 1040, 1040, 1040, 1040, 1024, 1024, 1024, 1024, 1024,
  1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024,
  1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1536,
  1536, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512,
  512, 512, 512, 1024, 1024, 1024, 1024, 1025, 1025, 1025, 1025, 1029, 1029, 1029, 1029, 1029, 1029, 1029, 1029, 1029,
];

export const FIRST = -90;
export const LAST = FIRST + SPEED.length - 1;
export const LIMIT = 73.1; // 34% of the AK-47's 215
export const MAX_SPEED = 215;
export const RED_FRACTION = 0.95; // kHudFullInaccuracyFraction
const SLACK = 0.05; // kHudThresholdSlack
const LATE_STOP_TICKS = 32; // kHudLateStopTicks: 0.5 s
export const TICK_MS = 15.625;

export const KEYS: [string, number][] = [
  ["W", 8],
  ["A", 512],
  ["S", 16],
  ["D", 1024],
];

export const speedAt = (tick: number) => SPEED[tick - FIRST];

export interface Judgement {
  accurate: boolean;
  /** Ticks since the accurate stretch began, or until it begins; -1 for no stop within 0.5 s. */
  ticks: number;
  from: number;
  to: number;
}

// The panel's rule (hud_shots.cpp): accurate on the ground under the limit; the timing is whole ticks since the
// accurate stretch began, or until it begins, up to 0.5 s.
export function judge(tick: number): Judgement {
  const j = judgeSpeeds(SPEED, tick - FIRST)!;
  return { ...j, from: j.from + FIRST, to: j.to + FIRST };
}

export const accurateSpeed = (speed: number) => speed < LIMIT - SLACK;

/** The same rule over any run of speeds, one per tick, by index. While `final` is false more ticks may come, and a
 *  shot that is still waiting for its stop gets null. */
export function judgeSpeeds(speeds: ArrayLike<number>, i: number, final = true): Judgement | null {
  const ok = (j: number) => accurateSpeed(speeds[j]);
  if (ok(i)) {
    let start = i;
    while (start - 1 >= 0 && ok(start - 1)) start--;
    return { accurate: true, ticks: i - start, from: start, to: i };
  }
  for (let j = i + 1; j - i <= LATE_STOP_TICKS; j++) {
    if (j >= speeds.length) {
      if (final) break;
      return null;
    }
    if (ok(j)) return { accurate: false, ticks: j - i, from: i, to: j };
  }
  return { accurate: false, ticks: -1, from: i, to: i };
}

export const milliseconds = (ticks: number) => Math.round(ticks * TICK_MS);

export function timingText(j: Judgement): string {
  if (j.accurate) return j.ticks === 0 ? "stopped just before" : `stopped ${milliseconds(j.ticks)} ms before`;
  return j.ticks < 0 ? "no stop within 0.5 s" : `${milliseconds(j.ticks)} ms too early`;
}

export const clampTick = (tick: number) => Math.max(FIRST, Math.min(LAST, Math.round(tick)));
