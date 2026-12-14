// Round mode's rules, apart from React and the scene: the player's movement tick by tick, the bomb, health, and the
// panel's judgement of every first shot. Three accurate first-shot kills in a row defuse the bomb.
import { AK_SPEED, TICK, moveTick2 } from "../../lib/movement";
import type { Vec2 } from "../../lib/movement";
import { accurateSpeed, judgeSpeeds, milliseconds } from "../../lib/trace";
import type { Judgement } from "../../lib/trace";
import { BOUNDS, EYE, UNIT } from "../scene/round";
import type { Rect } from "../scene/tower";

export const BOMB_SECONDS = 40;
export const STREAK_TO_DEFUSE = 3;
export const HIT_DAMAGE = 27; // an AK-47 body shot into armour
export const MAX_HP = 100;
const HULL = 16; // half the player's 32 u width
/** CS's m_yaw and m_pitch: degrees per mouse count, times the sensitivity. */
const DEG_PER_COUNT = 0.022;
export const DEFAULT_SENSITIVITY = 1.25; // CS2's default
export const MIN_SENSITIVITY = 0.1;
export const MAX_SENSITIVITY = 10;
const SPAWN: Vec2 = { x: EYE.x / UNIT, z: EYE.z / UNIT };
const PITCH_LIMIT = (89 * Math.PI) / 180;

export type Mode = "defuse" | "rush";
export const MAX_MULTIPLIER = 5;
export type Status = "ready" | "live" | "won" | "lost";
export type Ending = "defused" | "dead" | "exploded" | "finished";

export interface FirstShot {
  /** Index into `speeds`: the tick the shot went on. */
  tick: number;
  speed: number;
  kill: boolean;
  head: boolean;
  /** Null until the panel can tell: a shot on the move waits up to 0.5 s for the stop. */
  judgement: Judgement | null;
}

export interface Summary {
  score: number;
  longest: number;
  ending: Ending;
  seconds: number;
  hp: number;
  firstShots: number;
  accurate: number;
  kills: number;
  heads: number;
  /** The accurate first shot closest to its stop, in ms; null without one. */
  best: number | null;
  /** The mean of "N ms too early" over the shots that stopped within 0.5 s. */
  early: number | null;
}

export interface GameEvents {
  /** A first shot's judgement is known. */
  judged(shot: FirstShot): void;
  /** Health, streak, clock seconds or status changed. */
  changed(): void;
  ended(ending: Ending): void;
  beep(): void;
}

export class RoundGame {
  mode: Mode = "defuse";
  score = 0;
  longest = 0;
  /** Active cutout relative to the player, in scene units. */
  radar = { x: 0, y: 0, visible: false };
  status: Status = "ready";
  ending: Ending | null = null;
  hp = MAX_HP;
  streak = 0;
  kills = 0;
  heads = 0;
  time = 0;
  /** Speed per tick since the round began, |v| in u/s. */
  speeds: number[] = [];
  shots: FirstShot[] = [];
  /** WASD, walk and duck bitmask at the same tick indices as speeds. */
  inputs: number[] = [];
  markers: { tick: number; hit: boolean }[] = [];
  burstSize = 0;
  readonly keys = { w: false, a: false, s: false, d: false, walk: false, duck: false };
  /** 0 standing, 1 fully crouched. */
  duckAmount = 0;

  releaseKeys() {
    this.keys.w = this.keys.a = this.keys.s = this.keys.d = this.keys.walk = this.keys.duck = false;
  }

  /** Radians: yaw 0 faces the throne, positive turns left; pitch positive looks up. */
  yaw = 0;
  pitch = 0;
  sensitivity = DEFAULT_SENSITIVITY;
  /** While the mouse isn't captured the round holds still, and the keys do nothing. */
  paused = false;
  aiming = false;

  private v: Vec2 = { x: 0, z: 0 };
  private pos: Vec2 = { ...SPAWN };
  private prev: Vec2 = { ...SPAWN };
  private readonly view: Vec2 = { ...SPAWN };
  private readonly wish: Vec2 = { x: 0, z: 0 };
  /** What the player walks into, in u, grown by the hull. */
  private solids: Rect[] = [];
  private acc = 0;
  private nextBeep = 0;
  private shownSeconds = BOMB_SECONDS;

  constructor(private readonly on: GameEvents) {}

  get speed(): number {
    return Math.hypot(this.v.x, this.v.z);
  }

  /** Ground plans in scene units. */
  setSolids(rects: Rect[]) {
    this.solids = rects.map((r) => ({
      x0: r.x0 / UNIT - HULL,
      x1: r.x1 / UNIT + HULL,
      z0: r.z0 / UNIT - HULL,
      z1: r.z1 / UNIT + HULL,
    }));
  }

  track(target: Vec2 | null) {
    this.radar.visible = !!target;
    if (!target) return;
    const dx = target.x - this.view.x * UNIT;
    const dz = target.z - this.view.z * UNIT;
    const cos = Math.cos(this.yaw);
    const sin = Math.sin(this.yaw);
    this.radar.x = dx * cos - dz * sin;
    this.radar.y = dx * sin + dz * cos;
  }

  /** Mouse counts. */
  look(dx: number, dy: number) {
    const k = ((DEG_PER_COUNT * this.sensitivity) / 180) * Math.PI;
    this.yaw -= dx * k;
    this.pitch = Math.max(-PITCH_LIMIT, Math.min(PITCH_LIMIT, this.pitch - dy * k));
  }
  /** First shots this round fired over the limit. */
  get moving(): number {
    return this.shots.filter((s) => !accurateSpeed(s.speed)).length;
  }
  get bombLeft(): number {
    return Math.max(0, BOMB_SECONDS - this.time);
  }
  get seconds(): number {
    return Math.ceil(this.bombLeft);
  }

  select(mode: Mode) {
    if (this.status === "live") return;
    this.mode = mode;
    this.status = "ready";
    this.on.changed();
  }

  start() {
    this.status = "live";
    this.ending = null;
    this.score = this.longest = this.acc = 0;
    this.releaseKeys();
    this.duckAmount = 0;
    this.inputs = [0];
    this.markers = [];
    this.burstSize = 0;
    this.radar.visible = false;
    this.hp = MAX_HP;
    this.streak = 0;
    this.kills = 0;
    this.heads = 0;
    this.time = 0;
    this.pos = { ...SPAWN };
    this.prev = { ...SPAWN };
    this.v = { x: 0, z: 0 };
    this.yaw = 0;
    this.pitch = 0;
    this.paused = false;
    this.speeds = [this.speed];
    this.shots = [];
    this.nextBeep = 0;
    this.shownSeconds = BOMB_SECONDS;
    this.on.changed();
  }

  /** Advances real time; returns the position to draw in u, between the last two ticks. */
  frame(dt: number): Vec2 {
    if (this.paused) return this.view;
    this.acc += dt;
    while (this.acc >= TICK) {
      this.acc -= TICK;
      this.tick();
    }
    if (this.status === "live") {
      this.time += dt;
      const left = this.bombLeft * 1000;
      if (left <= 10000) {
        this.nextBeep -= dt * 1000;
        if (this.nextBeep <= 0) {
          this.on.beep();
          this.nextBeep = left > 5000 ? 1000 : left > 2000 ? 500 : 220;
        }
      }
      if (this.seconds !== this.shownSeconds) {
        this.shownSeconds = this.seconds;
        this.on.changed();
      }
      if (this.bombLeft <= 0) this.end(this.mode === "rush" ? "finished" : "exploded");
    }
    const f = this.acc / TICK;
    this.view.x = this.prev.x + (this.pos.x - this.prev.x) * f;
    this.view.z = this.prev.z + (this.pos.z - this.prev.z) * f;
    return this.view;
  }

  private tick() {
    const k = this.keys;
    const on = this.aiming;
    const fwd = on ? (k.w ? 1 : 0) - (k.s ? 1 : 0) : 0;
    const side = on ? (k.d ? 1 : 0) - (k.a ? 1 : 0) : 0;
    // Forward is (-sin yaw, -cos yaw), right (cos yaw, -sin yaw).
    const sin = Math.sin(this.yaw);
    const cos = Math.cos(this.yaw);
    let wx = -sin * fwd + cos * side;
    let wz = -cos * fwd - sin * side;
    const len = Math.hypot(wx, wz);
    if (len > 0) {
      wx /= len;
      wz /= len;
    }
    this.wish.x = wx;
    this.wish.z = wz;
    this.prev.x = this.pos.x;
    this.prev.z = this.pos.z;
    // Approximate the stance transition over 0.2 s. Friction bleeds off excess speed.
    this.duckAmount = Math.max(0, Math.min(1, this.duckAmount + (on && k.duck ? 5 : -5) * TICK));
    const pace = Math.min(on && k.walk ? 0.52 : 1, 1 - this.duckAmount * (2 / 3));
    // Keep acceleration independent of the cap so crouched movement beats stop friction.
    moveTick2(this.v, this.wish, AK_SPEED * pace, AK_SPEED);
    // One axis at a time, so a wall stops the move into it and the player slides along it.
    const nx = this.pos.x + this.v.x * TICK;
    if (this.blocked(nx, this.pos.z)) this.v.x = 0;
    else this.pos.x = nx;
    const nz = this.pos.z + this.v.z * TICK;
    if (this.blocked(this.pos.x, nz)) this.v.z = 0;
    else this.pos.z = nz;

    if (this.status !== "live") return;
    this.speeds.push(this.speed);
    const directions = +k.w | (+k.a << 1) | (+k.s << 2) | (+k.d << 3);
    this.inputs.push(on ? directions | (+k.walk << 4) | (+k.duck << 5) : 0);
    for (const s of this.shots) if (!s.judgement) this.judge(s);
  }

  private blocked(x: number, z: number): boolean {
    const b = BOUNDS;
    if (x < b.x0 / UNIT + HULL || x > b.x1 / UNIT - HULL || z < b.z0 / UNIT + HULL || z > b.z1 / UNIT - HULL) return true;
    return this.solids.some((r) => x > r.x0 && x < r.x1 && z > r.z0 && z < r.z1);
  }

  private judge(s: FirstShot) {
    s.judgement = judgeSpeeds(this.speeds, s.tick, this.status !== "live");
    if (s.judgement) this.on.judged(s);
  }

  recordFollowUp(hit: boolean) {
    if (this.status !== "live" || !this.shots.length) return;
    this.markers.push({ tick: this.speeds.length - 1, hit });
    this.burstSize++;
  }

  /** The first round of a burst. Returns the shot; its judgement may still be null. */
  firstShot(kill: boolean, head: boolean): FirstShot | null {
    if (this.status !== "live") return null;
    const shot: FirstShot = { tick: this.speeds.length - 1, speed: this.speed, kill, head, judgement: null };
    this.shots.push(shot);
    this.markers.push({ tick: shot.tick, hit: kill });
    this.burstSize = 1;
    if (kill) this.addKill(head);
    // Whether it was accurate is known at once; only the timing of a moving shot waits for the stop.
    if (!accurateSpeed(shot.speed) || (this.mode === "rush" && !kill)) this.streak = 0;
    else if (kill) {
      this.streak++;
      this.longest = Math.max(this.longest, this.streak);
      if (this.mode === "rush") this.score += (head ? 150 : 100) * Math.min(this.streak, MAX_MULTIPLIER);
    }
    this.judge(shot);
    this.on.changed();
    if (this.mode === "defuse" && this.streak >= STREAK_TO_DEFUSE) this.end("defused");
    return shot;
  }

  /** A kill by a later round of a burst: it counts, but not toward the defuse. */
  sprayKill(head: boolean) {
    if (this.status !== "live") return;
    this.addKill(head);
    this.on.changed();
  }

  private addKill(head: boolean) {
    this.kills++;
    if (head) this.heads++;
  }

  enemyFire(hit: boolean) {
    if (this.status !== "live" || !hit) return;
    if (this.mode === "rush") {
      this.streak = 0;
      this.on.changed();
      return;
    }
    this.hp = Math.max(0, this.hp - HIT_DAMAGE);
    this.on.changed();
    if (this.hp <= 0) this.end("dead");
  }

  private end(ending: Ending) {
    if (this.status !== "live") return;
    this.status = ending === "defused" || ending === "finished" ? "won" : "lost";
    this.ending = ending;
    // Shots still waiting are judged on what there is.
    for (const s of this.shots) if (!s.judgement) this.judge(s);
    this.on.changed();
    this.on.ended(ending);
  }

  summary(): Summary {
    const judged = this.shots.filter((s) => s.judgement);
    const accurate = judged.filter((s) => s.judgement!.accurate);
    const early = judged.filter((s) => !s.judgement!.accurate && s.judgement!.ticks >= 0);
    return {
      score: this.score,
      longest: this.longest,
      ending: this.ending ?? "exploded",
      seconds: Math.round(this.time * 10) / 10,
      hp: this.hp,
      firstShots: this.shots.length,
      accurate: accurate.length,
      kills: this.kills,
      heads: this.heads,
      best: accurate.length ? milliseconds(Math.min(...accurate.map((s) => s.judgement!.ticks))) : null,
      early: early.length
        ? Math.round(early.reduce((sum, s) => sum + milliseconds(s.judgement!.ticks), 0) / early.length)
        : null,
    };
  }
}
