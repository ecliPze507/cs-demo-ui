// Round mode's rules, apart from React and the scene: the player's movement tick by tick, the bomb, health, and the
// panel's judgement of every first shot. Three accurate first-shot kills in a row defuse the bomb.
import { AK_SPEED, TICK, moveTick } from "../../lib/movement";
import { accurateSpeed, judgeSpeeds, milliseconds } from "../../lib/trace";
import type { Judgement } from "../../lib/trace";
import { STRAFE_LIMIT } from "../scene/round";

export const BOMB_SECONDS = 40;
export const STREAK_TO_DEFUSE = 3;
export const HIT_DAMAGE = 27; // an AK-47 body shot into armour
export const MAX_HP = 100;
export const RECENT = 96; // 1.5 s

export type Status = "ready" | "live" | "won" | "lost";
export type Ending = "defused" | "dead" | "exploded";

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
  /** The last RECENT ticks' speeds, in and out of a round, for the HUD's graph. */
  readonly recent: number[] = [];
  readonly keys = { a: false, d: false };

  private v = 0;
  private x = 0;
  private prevX = 0;
  private acc = 0;
  private nextBeep = 0;
  private shownSeconds = BOMB_SECONDS;

  constructor(private readonly on: GameEvents) {}

  get speed(): number {
    return Math.abs(this.v);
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

  start() {
    this.status = "live";
    this.ending = null;
    this.hp = MAX_HP;
    this.streak = 0;
    this.kills = 0;
    this.heads = 0;
    this.time = 0;
    this.speeds = [this.speed];
    this.shots = [];
    this.nextBeep = 0;
    this.shownSeconds = BOMB_SECONDS;
    this.on.changed();
  }

  /** Advances real time; returns the position to draw, between the last two ticks. */
  frame(dt: number): number {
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
      if (this.bombLeft <= 0) this.end("exploded");
    }
    return this.prevX + (this.x - this.prevX) * (this.acc / TICK);
  }

  private tick() {
    const wish = (this.keys.d ? 1 : 0) - (this.keys.a ? 1 : 0);
    this.prevX = this.x;
    this.v = moveTick(this.v, wish, AK_SPEED);
    this.x += this.v * TICK;
    if (Math.abs(this.x) > STRAFE_LIMIT) {
      // A wall: the move stops there.
      this.x = Math.sign(this.x) * STRAFE_LIMIT;
      this.v = 0;
    }
    this.recent.push(this.speed);
    if (this.recent.length > RECENT) this.recent.shift();
    if (this.status !== "live") return;
    this.speeds.push(this.speed);
    for (const s of this.shots) if (!s.judgement) this.judge(s);
  }

  private judge(s: FirstShot) {
    s.judgement = judgeSpeeds(this.speeds, s.tick, this.status !== "live");
    if (s.judgement) this.on.judged(s);
  }

  /** The first round of a burst. Returns the shot; its judgement may still be null. */
  firstShot(kill: boolean, head: boolean): FirstShot | null {
    if (this.status !== "live") return null;
    const shot: FirstShot = { tick: this.speeds.length - 1, speed: this.speed, kill, head, judgement: null };
    this.shots.push(shot);
    if (kill) this.addKill(head);
    // Whether it was accurate is known at once; only the timing of a moving shot waits for the stop.
    if (!accurateSpeed(shot.speed)) this.streak = 0;
    else if (kill) this.streak++;
    this.judge(shot);
    this.on.changed();
    if (this.streak >= STREAK_TO_DEFUSE) this.end("defused");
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
    this.hp = Math.max(0, this.hp - HIT_DAMAGE);
    this.on.changed();
    if (this.hp <= 0) this.end("dead");
  }

  private end(ending: Ending) {
    if (this.status !== "live") return;
    this.status = ending === "defused" ? "won" : "lost";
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
