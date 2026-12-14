import type { Mode } from "./round/game";

export type Stage = "dark" | "reveal";

export const OK = "#a3e35b";
export const WARN = "#f2b33d";
export const BAD = "#ef4b3f";
export const INK = "#f2f2f2";
export const GOLD = "#ffc21a";
/** Game volume until the visitor picks one: quiet, for a page that may start playing sound. */
export const DEFAULT_VOLUME = 0.1;

export interface SceneOptions {
  reducedMotion: boolean;
  /** Round mode: a first-person eye, cutouts that pop up and fire back. */
  round?: boolean;
  /** Round mode: a cutout fired at the player; `hit` if the round hit. */
  onEnemyFire?: (hit: boolean) => void;
  /** The WebGL context was lost (false) or came back (true). */
  onContext?: (ok: boolean) => void;
}

/** A monitor with a joke on it: the beige COPE set, the "?" set, the spreadsheet. */
export type Screen = "cope" | "question" | "sheet";

/** What a round hit: "break" for a fresh break, "hit" for a dead set (or the "?" answering), "baguette"; in round
 *  mode also "enemy" (a cutout, which falls) and "cover". */
export interface Shot {
  kind: "break" | "hit" | "baguette" | "enemy" | "cover";
  screen: Screen | null;
  /** A cutout hit in its CRT head. */
  head?: boolean;
}

export interface FlightInput {
  keys: Set<string>;
  dx: number;
  dy: number;
}

export interface SceneHandle {
  setStage(stage: Stage): void;
  cardAt(x: number, y: number): Mode | null;
  focusCard(mode: Mode | null): void;
  /** Pointer in normalized device coordinates, -1..1, y up. */
  setPointer(x: number, y: number): void;
  /** Muzzle flash, camera kick and tracer. */
  fire(): void;
  /** Speed (u/s) shown by the live round and trace. */
  setSpeed(speed: number): void;
  /** One round of a spray at a screen point (normalized device coordinates): a small flash and kick, a tracer,
   *  and a monitor that breaks. Null for a miss. */
  shoot(x: number, y: number): Shot | null;
  /** "DATA IS SEXY" blinks on a monitor. */
  dataIsSexy(): void;
  /** The Eiffel Tower's lights sparkle for a few seconds. */
  sparkle(): void;
  /** Easter egg: everything spins and the colours go wrong. */
  setChaos(on: boolean): void;
  /** Console command: manual free camera. Pass null to restore the normal view. */
  setNoclip(input: FlightInput | null): void;
  /** Round mode: the player's eye, in u on the ground plane, yaw and pitch in radians (yaw 0 faces the throne). */
  setView(x: number, z: number, yaw: number, pitch: number, duckAmount?: number): void;
  /** The active cutout in courtyard coordinates, or null between appearances. */
  roundTarget(): { x: number; z: number } | null;
  /** Round mode: cutouts pop up, freeze, or all go down. */
  setRound(state: "live" | "paused" | "off", rush?: boolean): void;
  /** Round mode: ground plans of what the player walks into, in scene units. */
  roundSolids(): { x0: number; x1: number; z0: number; z1: number }[];
  /** 0..1, how far the page has scrolled past the hero; the scene dims and sinks. */
  setScroll(progress: number): void;
  resize(width: number, height: number): void;
  dispose(): void;
}

export interface AudioEngine {
  /** Must be called from a user gesture. Resolves when sound can play. */
  unlock(): Promise<void>;
  readonly unlocked: boolean;
  /** 0-1. Muting keeps it, for unmuting. */
  volume: number;
  setMuted(muted: boolean): void;
  readonly muted: boolean;
  /** The tab is hidden or the scene scrolled away: the context sleeps and nothing is scheduled. UI sounds still
   *  play. */
  setAway(away: boolean): void;
  /** Ambient bed per stage: wind and a low drone, tension rising through the intro, a groove in the reveal. */
  ambient(stage: Stage): void;
  /** Footsteps that slow with speed (u/s); 0 stops them. */
  steps(speed: number): void;
  gunshot(): void;
  /** A CRT shot out: glass bursting, the tube popping, a crackle. `fresh` false for a set already dead. */
  shatter(fresh: boolean): void;
  /** Big impact for a title slam. */
  slam(): void;
  /** The planted-bomb beep. */
  beep(): void;
  combo(count: number): void;
  /** Radio squelch before a line of text. */
  radio(): void;
  hover(): void;
  click(): void;
  /** Console keystroke. */
  key(): void;
  /** Rising flash-bang ring, 0..1 intensity. */
  flashbang(): void;
  dispose(): void;
}
