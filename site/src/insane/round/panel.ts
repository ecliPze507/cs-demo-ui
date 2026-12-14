import { accurateSpeed, LIMIT, MAX_SPEED, RED_FRACTION, timingText } from "../../lib/trace";
import { TICK } from "../../lib/movement";
import { BAD, INK, OK, WARN } from "../contract";
import type { RoundGame } from "./game";

export const PANEL_W = 360;
export const PANEL_H = 246;
const LANES = ["W", "A", "S", "D", "WALK", "DUCK"];
const LEFT = 54;
const RIGHT = PANEL_W - 12;
const WIDTH = RIGHT - LEFT;
const STEPS = Math.round(2 / TICK) - 1;
const DX = WIDTH / STEPS;
const TOP = 82;
const BASE = 132;
const DIM = "#cacaca";
const GRID = "#ffffff30";
const y = (speed: number) => BASE - Math.min(1, speed / MAX_SPEED) * (BASE - TOP);
const tone = (speed: number) => speed >= MAX_SPEED * RED_FRACTION ? BAD : accurateSpeed(speed) ? INK : WARN;

export function drawPanel(ctx: CanvasRenderingContext2D, game: RoundGame) {
  const { speeds, inputs, shots, markers } = game;
  const now = speeds.length - 1;
  const first = Math.max(0, now - STEPS);
  const x = (tick: number) => RIGHT - (now - tick) * DX;
  const speed = speeds[now];
  const ok = accurateSpeed(speed);
  const color = ok ? OK : tone(speed);
  const shown = Math.round(speed);
  const limit = Math.round(LIMIT);
  const gap = Math.abs(limit - shown);

  function label(text: string, right: number, baseline: number, size: number, ink = DIM, weight = 600) {
    ctx.font = `${weight} ${size}px "Saira Semi Condensed", sans-serif`;
    ctx.fillStyle = ink;
    ctx.fillText(text, right, baseline);
  }
  function line(a: number, b: number, c: number, d: number, ink: string, width = 1) {
    ctx.strokeStyle = ink;
    ctx.lineWidth = width;
    ctx.beginPath();
    ctx.moveTo(a, b);
    ctx.lineTo(c, d);
    ctx.stroke();
  }

  ctx.clearRect(0, 0, PANEL_W, PANEL_H);
  ctx.textAlign = "right";
  label(`AK-47  ·  limit ${limit}`, RIGHT, 15, 12);
  label(ok ? "✓  ACCURATE" : "✕  MOVING", 224, 35, 16, color, 700);
  label(`${gap || "just"} ${ok ? "under" : "over"} limit`, 224, 54, 13, INK);
  label(String(shown), RIGHT - 30, 55, 43, color, 700);
  label("U/S", RIGHT, 54, 12);
  ctx.fillStyle = GRID;
  ctx.fillRect(LEFT, 66, WIDTH, 5);
  ctx.fillStyle = color;
  ctx.fillRect(LEFT, 66, WIDTH * Math.min(1, speed / MAX_SPEED), 5);
  ctx.fillStyle = INK;
  ctx.fillRect(LEFT + WIDTH * LIMIT / MAX_SPEED - 1, 62, 2, 13);

  // The graph uses white below the limit, reserving green for hits.
  ctx.fillStyle = "#ffffff12";
  ctx.beginPath();
  ctx.moveTo(x(first), BASE);
  for (let t = first; t <= now; t++) ctx.lineTo(x(t), y(speeds[t]));
  ctx.lineTo(RIGHT, BASE);
  ctx.fill();
  ctx.setLineDash([3, 3]);
  line(LEFT, y(LIMIT), RIGHT, y(LIMIT), "#ffffff88");
  ctx.setLineDash([]);
  for (let t = Math.ceil(first / 50) * 50; t <= now; t += 50) {
    line(x(t), TOP, x(t), 188, GRID);
    if (RIGHT - x(t) > 31) label(String(t), x(t) + 6, 201, 11);
  }
  label(String(now), RIGHT, 201, 11, INK);
  ctx.lineCap = "round";
  for (let t = first + 1; t <= now; t++) {
    line(x(t - 1), y(speeds[t - 1]), x(t), y(speeds[t]), tone(speeds[t]), 2);
  }

  ctx.lineCap = "butt";
  for (let row = 0; row < LANES.length; row++) {
    const cy = 140 + row * 9;
    const mask = 1 << row;
    const down = inputs[now] & mask;
    if (down) {
      ctx.fillStyle = INK;
      const width = row < 4 ? 15 : 34;
      ctx.fillRect(LEFT - 5 - width, cy - 4.5, width, 9);
    }
    label(LANES[row], LEFT - 9, cy + 3.5, 10, down ? "#111" : DIM, 700);
    line(LEFT, cy, RIGHT, cy, GRID);
    ctx.fillStyle = "#ffffffce";
    for (let t = first; t <= now; t++) {
      if (!(inputs[t] & mask)) continue;
      const start = t;
      while (t < now && inputs[t + 1] & mask) t++;
      ctx.fillRect(x(start), cy - 3, x(t) - x(start) + DX, 6);
    }
  }

  for (let i = markers.length - 1; i >= 0; i--) {
    const { tick, hit } = markers[i];
    if (tick < first) break;
    const cx = x(tick);
    const cy = y(speeds[tick]);
    const ink = hit ? OK : INK;
    line(cx, cy, cx, 188, "#ffffff44");
    if (accurateSpeed(speeds[tick])) {
      ctx.beginPath();
      ctx.arc(cx, cy, 4, 0, Math.PI * 2);
      ctx.strokeStyle = "#111";
      ctx.lineWidth = 3;
      ctx.stroke();
      ctx.fillStyle = ink;
      ctx.fill();
    } else {
      for (const width of [4, 2]) {
        const stroke = width === 4 ? "#111" : ink;
        line(cx - 3, cy - 3, cx + 3, cy + 3, stroke, width);
        line(cx + 3, cy - 3, cx - 3, cy + 3, stroke, width);
      }
    }
  }

  const shot = shots.at(-1);
  if (!shot) return;
  const j = shot.judgement;
  const age = (now - shot.tick) * TICK;
  const when = age < 0.1 ? "just now" : `${age.toFixed(1)} s ago`;
  const burst = game.burstSize === 1 ? "single shot" : `1st of ${game.burstSize}`;
  label(`${j?.accurate ? "✓" : "✕"}  ${j ? timingText(j) : "MOVING"}`, RIGHT, 222, 17, j?.accurate ? OK : WARN, 700);
  label(`${Math.round(shot.speed)} u/s  ·  ${burst}  ·  ${when}`, RIGHT, 239, 13);
}
