// Every texture in the scene, painted with canvas 2D. Numbers come from trace.ts or from real panel screenshots.
import * as THREE from "three";
import type { CardDef } from "../contract";
import { BAD, OK, WARN } from "../contract";
import { FIRST, LIMIT, MAX_SPEED, SPEED, judge, milliseconds, speedAt, timingText } from "../../lib/trace";
import { FONT_HEAD, FONT_MONO, FONT_STENCIL, canvas2d, fontsReady, rng } from "./util";

type Ctx = CanvasRenderingContext2D;

function tex(c: HTMLCanvasElement, srgb = true): THREE.CanvasTexture {
  const t = new THREE.CanvasTexture(c);
  if (srgb) t.colorSpace = THREE.SRGBColorSpace;
  t.anisotropy = 4;
  return t;
}

/** Paints now, and again once the web fonts have loaded: textures made at start-up would keep the fallback font. */
function repaintWithFonts(c: HTMLCanvasElement, paint: () => void): THREE.CanvasTexture {
  paint();
  const t = tex(c);
  void fontsReady().then(() => {
    paint();
    t.needsUpdate = true;
  });
  return t;
}

function spaced(ctx: Ctx, px: number) {
  ctx.letterSpacing = `${px}px`;
}

/** The real speed trace as a 2D graph: amber above the limit, green under it, the shot at tick 0. */
export function drawTrace(
  ctx: Ctx,
  x: number,
  y: number,
  w: number,
  h: number,
  opts: { line?: number; fill?: boolean; shot?: boolean; limitLabel?: boolean } = {},
) {
  const n = SPEED.length;
  const px = (i: number) => x + (i / (n - 1)) * w;
  const py = (s: number) => y + h - (s / MAX_SPEED) * h;
  if (opts.fill !== false) {
    ctx.beginPath();
    ctx.moveTo(px(0), y + h);
    for (let i = 0; i < n; i++) ctx.lineTo(px(i), py(SPEED[i]));
    ctx.lineTo(px(n - 1), y + h);
    ctx.closePath();
    const g = ctx.createLinearGradient(0, y, 0, y + h);
    g.addColorStop(0, "rgba(255,255,255,0.22)");
    g.addColorStop(1, "rgba(255,255,255,0.03)");
    ctx.fillStyle = g;
    ctx.fill();
  }
  // Limit, dashed like the panel.
  ctx.save();
  ctx.setLineDash([6, 5]);
  ctx.strokeStyle = "rgba(220,220,220,0.55)";
  ctx.lineWidth = 1.5;
  ctx.beginPath();
  ctx.moveTo(x, py(LIMIT));
  ctx.lineTo(x + w, py(LIMIT));
  ctx.stroke();
  ctx.restore();
  ctx.lineWidth = opts.line ?? 3;
  ctx.lineJoin = "round";
  ctx.lineCap = "round";
  for (let i = 1; i < n; i++) {
    ctx.strokeStyle = SPEED[i] >= LIMIT ? WARN : OK;
    ctx.beginPath();
    ctx.moveTo(px(i - 1), py(SPEED[i - 1]));
    ctx.lineTo(px(i), py(SPEED[i]));
    ctx.stroke();
  }
  if (opts.shot !== false) {
    const si = -FIRST;
    ctx.fillStyle = "rgba(163,227,91,0.25)";
    ctx.fillRect(px(si) - 4, y, 8, h);
    ctx.fillStyle = OK;
    ctx.beginPath();
    ctx.arc(px(si), py(SPEED[si]), 5, 0, Math.PI * 2);
    ctx.fill();
  }
  if (opts.limitLabel) {
    ctx.font = `500 13px ${FONT_MONO}`;
    ctx.fillStyle = "rgba(230,230,230,0.8)";
    ctx.textAlign = "left";
    ctx.fillText(`limit ${Math.round(LIMIT)}`, x + 4, py(LIMIT) - 6);
  }
}

function check(ctx: Ctx, x: number, y: number, s: number, color: string, lw = 4) {
  ctx.strokeStyle = color;
  ctx.lineWidth = lw;
  ctx.lineCap = "round";
  ctx.lineJoin = "round";
  ctx.beginPath();
  ctx.moveTo(x, y + s * 0.5);
  ctx.lineTo(x + s * 0.38, y + s * 0.88);
  ctx.lineTo(x + s, y + s * 0.1);
  ctx.stroke();
}

function cross(ctx: Ctx, x: number, y: number, s: number, color: string, lw = 4) {
  ctx.strokeStyle = color;
  ctx.lineWidth = lw;
  ctx.lineCap = "round";
  ctx.beginPath();
  ctx.moveTo(x, y);
  ctx.lineTo(x + s, y + s);
  ctx.moveTo(x + s, y);
  ctx.lineTo(x, y + s);
  ctx.stroke();
}

function header(ctx: Ctx, x: number, y: number, ok: boolean, label: string, size = 26) {
  const color = ok ? OK : WARN;
  if (ok) check(ctx, x, y - size * 0.78, size * 0.7, color, size * 0.16);
  else cross(ctx, x + 2, y - size * 0.72, size * 0.6, color, size * 0.16);
  ctx.font = `700 ${size}px ${FONT_HEAD}`;
  spaced(ctx, size * 0.16);
  ctx.fillStyle = color;
  ctx.textAlign = "left";
  ctx.fillText(label, x + size * 1.05, y);
  spaced(ctx, 0);
}

export const TILE_W = 320;
export const TILE_H = 240;
export const ATLAS_COLS = 4;
export const ATLAS_ROWS = 4;
/** Tiles 0..7 are the panel's states; the rest are one-off screens. */
export const PANEL_TILES = 8;
export const TILE_COPE = 8;
export const TILE_QUESTION = 9;
export const TILE_ANSWER = 10;
export const TILE_SHEET = 11;
export const TILE_DATA = 12;
export const TILE_STATIC = ATLAS_COLS * ATLAS_ROWS - 1;
/** Texels at the top and bottom of the spreadsheet tile that its scroll leaves out. */
export const TILE_SHEET_PAD = 12;

/** The CRT screens: each tile is one of the panel's real states. */
export function paintMonitorAtlas(c: HTMLCanvasElement) {
  const ctx = c.getContext("2d");
  if (!ctx) return;
  c.width = TILE_W * ATLAS_COLS;
  c.height = TILE_H * ATLAS_ROWS;
  const shot = judge(0);
  const tiles: ((x: number, y: number) => void)[] = [
    // 0: the panel after KSCERATO's shot.
    (x, y) => {
      header(ctx, x + 18, y + 42, true, "ACCURATE", 24);
      ctx.font = `700 54px ${FONT_HEAD}`;
      ctx.fillStyle = OK;
      ctx.textAlign = "right";
      ctx.fillText(String(Math.round(speedAt(0))), x + 270, y + 58);
      ctx.font = `600 14px ${FONT_HEAD}`;
      ctx.fillStyle = "#cfcfcf";
      ctx.fillText("U/S", x + 302, y + 58);
      ctx.textAlign = "left";
      ctx.font = `500 13px ${FONT_MONO}`;
      ctx.fillStyle = "#9a9a9a";
      ctx.fillText(`AK-47 · limit ${Math.round(LIMIT)}`, x + 18, y + 70);
      drawTrace(ctx, x + 18, y + 86, 284, 100, { line: 2.5 });
      ctx.font = `600 19px ${FONT_HEAD}`;
      ctx.fillStyle = "#eaeaea";
      ctx.fillText(timingText(shot), x + 18, y + 220);
    },
    // 1: the speed graph alone.
    (x, y) => {
      ctx.font = `600 15px ${FONT_HEAD}`;
      spaced(ctx, 2);
      ctx.fillStyle = "#bdbdbd";
      ctx.textAlign = "left";
      ctx.fillText("SPEED", x + 16, y + 28);
      spaced(ctx, 0);
      ctx.strokeStyle = "rgba(255,255,255,0.12)";
      ctx.lineWidth = 1;
      for (let i = 0; i <= 4; i++) {
        ctx.beginPath();
        ctx.moveTo(x + 16, y + 44 + i * 40);
        ctx.lineTo(x + 304, y + 44 + i * 40);
        ctx.stroke();
      }
      drawTrace(ctx, x + 16, y + 44, 288, 160, { line: 3.5, limitLabel: true });
      ctx.font = `600 16px ${FONT_HEAD}`;
      ctx.fillStyle = OK;
      ctx.fillText(timingText(shot), x + 16, y + 228);
    },
    // 2: MOVING 152 u/s (panel-moving.png).
    (x, y) => {
      header(ctx, x + 18, y + 46, false, "MOVING", 26);
      ctx.font = `700 104px ${FONT_HEAD}`;
      ctx.fillStyle = WARN;
      ctx.textAlign = "left";
      ctx.fillText("152", x + 22, y + 160);
      ctx.font = `600 24px ${FONT_HEAD}`;
      ctx.fillStyle = "#d6d6d6";
      ctx.fillText("U/S", x + 222, y + 160);
      ctx.fillStyle = "rgba(255,255,255,0.15)";
      ctx.fillRect(x + 22, y + 192, 276, 10);
      ctx.fillStyle = WARN;
      ctx.fillRect(x + 22, y + 192, 186, 10);
    },
    // 3: 94 ms too early (panel-too-early.png).
    (x, y) => {
      header(ctx, x + 18, y + 46, false, "MOVING", 26);
      ctx.font = `700 92px ${FONT_HEAD}`;
      ctx.fillStyle = WARN;
      ctx.textAlign = "left";
      ctx.fillText("94", x + 22, y + 150);
      ctx.font = `700 40px ${FONT_HEAD}`;
      ctx.fillText("MS", x + 132, y + 150);
      ctx.font = `700 30px ${FONT_HEAD}`;
      spaced(ctx, 4);
      ctx.fillStyle = BAD;
      ctx.fillText("TOO EARLY", x + 22, y + 200);
      spaced(ctx, 0);
    },
    // 4: stopped 31 ms before.
    (x, y) => {
      header(ctx, x + 18, y + 46, true, "ACCURATE", 26);
      ctx.font = `700 92px ${FONT_HEAD}`;
      ctx.fillStyle = OK;
      ctx.textAlign = "left";
      ctx.fillText(String(milliseconds(shot.ticks)), x + 22, y + 150);
      ctx.font = `700 40px ${FONT_HEAD}`;
      ctx.fillText("MS", x + 132, y + 150);
      ctx.font = `600 26px ${FONT_HEAD}`;
      ctx.fillStyle = "#eaeaea";
      ctx.fillText(timingText(shot), x + 22, y + 200);
    },
    // 5: the keys, as in the screenshots.
    (x, y) => {
      const key = (kx: number, ky: number, kw: number, label: string, on: boolean) => {
        ctx.fillStyle = on ? OK : "rgba(30,30,30,0.9)";
        ctx.fillRect(kx, ky, kw, 46);
        ctx.strokeStyle = on ? OK : "rgba(255,255,255,0.4)";
        ctx.lineWidth = 2;
        ctx.strokeRect(kx + 1, ky + 1, kw - 2, 44);
        ctx.fillStyle = on ? "#10160a" : "#e6e6e6";
        ctx.font = `700 ${label.length > 1 ? 16 : 22}px ${FONT_HEAD}`;
        ctx.textAlign = "center";
        ctx.fillText(label, kx + kw / 2, ky + 31);
      };
      key(x + 135, y + 22, 50, "W", false);
      key(x + 78, y + 78, 50, "A", false);
      key(x + 135, y + 78, 50, "S", true);
      key(x + 192, y + 78, 50, "D", true);
      key(x + 40, y + 140, 76, "WALK", false);
      key(x + 122, y + 140, 76, "DUCK", true);
      key(x + 204, y + 140, 76, "JUMP", false);
      ctx.textAlign = "left";
    },
    // 6: the word.
    (x, y) => {
      check(ctx, x + 128, y + 30, 64, OK, 10);
      ctx.font = `64px ${FONT_STENCIL}`;
      ctx.fillStyle = OK;
      ctx.textAlign = "center";
      ctx.fillText("ACCURATE", x + 160, y + 170);
      ctx.font = `600 18px ${FONT_HEAD}`;
      ctx.fillStyle = "#e0e0e0";
      ctx.fillText(timingText(shot), x + 160, y + 208);
      ctx.textAlign = "left";
    },
    // 7: crosshair with the limit.
    (x, y) => {
      const cx = x + 160;
      const cy = y + 110;
      ctx.fillStyle = OK;
      const gap = 12;
      const len = 40;
      const t = 7;
      ctx.fillRect(cx - t / 2, cy - gap - len, t, len);
      ctx.fillRect(cx - t / 2, cy + gap, t, len);
      ctx.fillRect(cx - gap - len, cy - t / 2, len, t);
      ctx.fillRect(cx + gap, cy - t / 2, len, t);
      ctx.font = `500 16px ${FONT_MONO}`;
      ctx.fillStyle = "#cfcfcf";
      ctx.textAlign = "center";
      ctx.fillText(`under ${Math.round(LIMIT)} u/s`, cx, y + 222);
      ctx.textAlign = "left";
    },
    // 8: the name, on the beige set.
    (x, y) => {
      ctx.font = `92px ${FONT_STENCIL}`;
      ctx.fillStyle = OK;
      ctx.textAlign = "center";
      ctx.fillText("COPE", x + 160, y + 140);
      ctx.font = `600 15px ${FONT_HEAD}`;
      spaced(ctx, 2);
      ctx.fillStyle = "#d8d8d8";
      ctx.fillText("CHECKER OF PLAYERS' EXCUSES", x + 160, y + 182);
      spaced(ctx, 0);
      ctx.textAlign = "left";
    },
    // 9: a question, before the answer.
    (x, y) => {
      ctx.font = `700 170px ${FONT_HEAD}`;
      ctx.fillStyle = "#eaeaea";
      ctx.textAlign = "center";
      ctx.fillText("?", x + 160, y + 182);
      ctx.textAlign = "left";
    },
    // 10: the answer: KSCERATO's stop.
    (x, y) => {
      ctx.textAlign = "center";
      ctx.font = `700 110px ${FONT_HEAD}`;
      ctx.fillStyle = OK;
      ctx.fillText(`${milliseconds(shot.ticks)}`, x + 130, y + 140);
      ctx.font = `700 40px ${FONT_HEAD}`;
      ctx.fillText("MS", x + 250, y + 140);
      ctx.font = `600 20px ${FONT_HEAD}`;
      ctx.fillStyle = "#eaeaea";
      ctx.fillText(timingText(shot), x + 160, y + 192);
      ctx.textAlign = "left";
    },
    // 11: a spreadsheet, counted by hand. Eight rows that repeat past the tile's margin: the scroll stays inside the
    // margin, so neither its wrap nor the smaller mips reach the next tile.
    (x, y) => {
      const r = rng(31);
      ctx.fillStyle = "#969b96";
      ctx.fillRect(x, y, TILE_W, TILE_H);
      const cols = [0, 92, 210, 320];
      const rowH = (TILE_H - 2 * TILE_SHEET_PAD) / 8;
      const rows = Array.from({ length: 8 }, () => {
        const accurate = r() < 0.55;
        return {
          accurate,
          cells: [
            String(1000 + Math.floor(r() * 9000)),
            String(accurate ? Math.floor(r() * 70) : 80 + Math.floor(r() * 140)),
            accurate ? "yes" : "no",
          ],
        };
      });
      ctx.font = `700 19px ${FONT_MONO}`;
      for (let row = -1; row <= 8; row++) {
        const ry = y + TILE_SHEET_PAD + row * rowH;
        const { accurate, cells } = rows[(row + 8) % 8];
        cells.forEach((text, k) => {
          ctx.fillStyle = k === 2 ? (accurate ? "#2f7a1e" : "#a3271e") : "#262826";
          ctx.fillText(text, x + cols[k] + 10, ry + 20);
        });
        ctx.fillStyle = "#62675f";
        ctx.fillRect(x, ry, TILE_W, 2);
      }
      ctx.fillStyle = "#62675f";
      for (const cx of cols.slice(1, -1)) ctx.fillRect(x + cx, y, 2, TILE_H);
    },
    // 12: after ten accurate first shots in a row.
    (x, y) => {
      ctx.font = `76px ${FONT_STENCIL}`;
      ctx.fillStyle = OK;
      ctx.textAlign = "center";
      ctx.fillText("DATA", x + 160, y + 106);
      ctx.fillText("IS SEXY", x + 160, y + 186);
      ctx.textAlign = "left";
    },
  ];
  ctx.fillStyle = "#000";
  ctx.fillRect(0, 0, c.width, c.height);
  tiles.forEach((paint, i) => {
    const x = (i % ATLAS_COLS) * TILE_W;
    const y = Math.floor(i / ATLAS_COLS) * TILE_H;
    const g = ctx.createLinearGradient(x, y, x, y + TILE_H);
    g.addColorStop(0, "#1d2320");
    g.addColorStop(1, "#0d100e");
    ctx.fillStyle = g;
    ctx.fillRect(x, y, TILE_W, TILE_H);
    ctx.save();
    ctx.beginPath();
    ctx.rect(x, y, TILE_W, TILE_H);
    ctx.clip();
    paint(x, y);
    ctx.restore();
  });
}

export function monitorAtlas(): THREE.CanvasTexture {
  const [c] = canvas2d(TILE_W * ATLAS_COLS, TILE_H * ATLAS_ROWS);
  paintMonitorAtlas(c);
  return tex(c);
}

// Two halves of one monochrome moulding map. The material tints it for each set.
export function crtCase(): THREE.CanvasTexture {
  const [canvas, g] = canvas2d(512, 256);
  const shade = g.createLinearGradient(0, 0, 0, 256);
  shade.addColorStop(0, "#fafafa");
  shade.addColorStop(0.3, "#ddd");
  shade.addColorStop(1, "#929292");
  g.fillStyle = shade;
  g.fillRect(0, 0, 512, 256);
  g.fillStyle = "#fff";
  g.fillRect(2, 1, 252, 4);
  g.fillStyle = "#454545";
  g.fillRect(0, 251, 256, 5);
  // Raised lower lip, recessed glass and a row of switches.
  for (const [y, color] of [[15, "#fff"], [11, "#292929"], [16, "#545454"]] as const) {
    g.fillStyle = color;
    g.beginPath();
    g.roundRect(13, y, 230, y === 15 ? 226 : 220, 14);
    g.fill();
  }
  g.fillStyle = "#191919";
  for (let x = 26; x < 82; x += 5) g.fillRect(x, 237, 3, 10);
  for (let x = 166; x < 212; x += 13) g.fillRect(x, 238, 9, 8);
  g.fillStyle = "#e7efd7";
  g.fillRect(219, 238, 12, 7);
  // Vents and a stamped service plate on the sides and rear.
  g.fillStyle = "#363636";
  for (let y = 28; y < 91; y += 9) {
    for (let x = 280; x < 480; x += 53) g.fillRect(x, y, 47, 5);
  }
  g.fillRect(282, 169, 92, 48);
  g.fillStyle = "#ccc";
  for (let x = 289; x < 367; x += 5) g.fillRect(x, 177, 2 + x % 3, 15);
  g.fillRect(289, 199, 48, 5);
  return tex(canvas);
}

export function crateMaterials() {
  return {
    wood: new THREE.MeshLambertMaterial({ map: woodCrate(), color: 0xffe6ca }),
    metal: new THREE.MeshLambertMaterial({ map: metalCrate(), color: 0xe3f0ff }),
  };
}

/** Wooden crate: planks, a frame, a stencil marking. */
function woodCrate(): THREE.CanvasTexture {
  const s = 512;
  const [c, ctx] = canvas2d(s, s);
  return repaintWithFonts(c, () => paintWoodCrate(ctx, s));
}

function paintWoodCrate(ctx: Ctx, s: number) {
  const r = rng(7);
  ctx.fillStyle = "#6b4a2b";
  ctx.fillRect(0, 0, s, s);
  for (let i = 0; i < 6; i++) {
    const y = (i * s) / 6;
    const tone = 80 + Math.floor(r() * 40);
    ctx.fillStyle = `rgb(${tone + 30},${tone - 5},${tone - 40})`;
    ctx.fillRect(0, y + 2, s, s / 6 - 4);
    for (let k = 0; k < 40; k++) {
      ctx.strokeStyle = `rgba(40,22,8,${0.1 + r() * 0.25})`;
      ctx.lineWidth = 1 + r() * 2;
      ctx.beginPath();
      const yy = y + 6 + r() * (s / 6 - 12);
      ctx.moveTo(0, yy);
      ctx.bezierCurveTo(s * 0.3, yy + r() * 6 - 3, s * 0.6, yy + r() * 6 - 3, s, yy + r() * 4 - 2);
      ctx.stroke();
    }
    ctx.fillStyle = "rgba(20,10,4,0.8)";
    ctx.fillRect(0, y, s, 3);
  }
  const frame = 46;
  ctx.fillStyle = "#885231";
  ctx.fillRect(0, 0, s, frame);
  ctx.fillRect(0, s - frame, s, frame);
  ctx.fillRect(0, 0, frame, s);
  ctx.fillRect(s - frame, 0, frame, s);
  ctx.save();
  ctx.translate(s / 2, s / 2);
  ctx.rotate(Math.PI / 4);
  ctx.fillStyle = "#2f1e12";
  ctx.fillRect(-s * 0.64, -frame / 2, s * 1.28, frame + 8);
  ctx.fillStyle = "#a36a42";
  ctx.fillRect(-s * 0.64, -frame / 2, s * 1.28, frame);
  ctx.fillStyle = "#dea473";
  ctx.fillRect(-s * 0.64, -frame / 2, s * 1.28, 4);
  ctx.restore();
  ctx.strokeStyle = "rgba(0,0,0,0.6)";
  ctx.lineWidth = 3;
  ctx.strokeRect(frame, frame, s - frame * 2, s - frame * 2);
  ctx.strokeStyle = "#ca9462";
  ctx.strokeRect(4, 4, s - 8, s - 8);
  // Folded corner guards and recessed fasteners.
  for (const [nx, ny] of [
    [23, 23],
    [s - 23, 23],
    [23, s - 23],
    [s - 23, s - 23],
  ]) {
    ctx.save();
    ctx.translate(nx, ny);
    ctx.scale(nx < s / 2 ? 1 : -1, ny < s / 2 ? 1 : -1);
    ctx.fillStyle = "#52545a";
    ctx.fillRect(-20, -20, 98, 36);
    ctx.fillRect(-20, -20, 36, 98);
    ctx.fillStyle = "#989c93";
    ctx.fillRect(-20, -20, 98, 4);
    ctx.fillRect(-20, -20, 4, 98);
    ctx.fillStyle = "#17191e";
    ctx.fillRect(55, -4, 8, 8);
    ctx.fillRect(-4, 55, 8, 8);
    ctx.restore();
    ctx.fillStyle = "#17191e";
    ctx.beginPath();
    ctx.arc(nx, ny, 8, 0, Math.PI * 2);
    ctx.fill();
  }
  ctx.font = `46px ${FONT_STENCIL}`;
  ctx.fillStyle = "rgba(255,215,155,0.78)";
  ctx.textAlign = "center";
  ctx.fillText("FRAGILE", 179, 405);
}

/** Painted metal crate with hazard stripes and rivets. */
function metalCrate(): THREE.CanvasTexture {
  const s = 512;
  const [c, ctx] = canvas2d(s, s);
  return repaintWithFonts(c, () => paintMetalCrate(ctx, s));
}

function paintMetalCrate(ctx: Ctx, s: number) {
  const r = rng(11);
  ctx.fillStyle = "#536773";
  ctx.fillRect(0, 0, s, s);
  for (let x = 0; x < s; x += 32) {
    const g = ctx.createLinearGradient(x, 0, x + 32, 0);
    g.addColorStop(0, "rgba(255,255,255,0.06)");
    g.addColorStop(0.5, "rgba(0,0,0,0.15)");
    g.addColorStop(1, "rgba(255,255,255,0.06)");
    ctx.fillStyle = g;
    ctx.fillRect(x, 0, 32, s);
  }
  for (let i = 0; i < 400; i++) {
    ctx.fillStyle = `rgba(${120 + r() * 60},${70 + r() * 30},30,${r() * 0.18})`;
    ctx.beginPath();
    ctx.arc(r() * s, r() * s, r() * 7, 0, Math.PI * 2);
    ctx.fill();
  }
  ctx.save();
  ctx.beginPath();
  ctx.rect(0, s - 70, s, 50);
  ctx.clip();
  for (let x = -80; x < s + 80; x += 56) {
    ctx.fillStyle = "#e0b02a";
    ctx.beginPath();
    ctx.moveTo(x, s - 20);
    ctx.lineTo(x + 28, s - 20);
    ctx.lineTo(x + 78, s - 70);
    ctx.lineTo(x + 50, s - 70);
    ctx.fill();
  }
  ctx.restore();
  // Reinforced edges catch the sky. The inset steel plate casts its own shadow.
  ctx.strokeStyle = "#a3b1b5";
  ctx.lineWidth = 6;
  ctx.strokeRect(28, 28, s - 56, s - 56);
  ctx.strokeStyle = "#1d2427";
  ctx.lineWidth = 18;
  ctx.strokeRect(9, 9, s - 18, s - 18);
  ctx.fillStyle = "#9aa4a6";
  for (let i = 0; i < 8; i++) {
    for (const [x, y] of [
      [20 + i * 67, 20],
      [20 + i * 67, s - 20],
      [20, 20 + i * 67],
      [s - 20, 20 + i * 67],
    ]) {
      ctx.beginPath();
      ctx.arc(x, y, 4, 0, Math.PI * 2);
      ctx.fill();
    }
  }
  ctx.fillStyle = "#18202a";
  ctx.fillRect(106, 115, 300, 204);
  ctx.fillStyle = "#495860";
  ctx.fillRect(106, 108, 300, 198);
  ctx.fillStyle = "#aabfc4";
  ctx.fillRect(106, 108, 300, 6);
  ctx.fillStyle = "#28363e";
  ctx.fillRect(110, 211, 292, 4);
  for (const x of [125, 380]) for (const y of [125, 282]) ctx.fillRect(x, y, 8, 8);
  ctx.fillStyle = "#f4b334";
  for (const x of [84, 392]) {
    ctx.fillRect(x + 12, 370, 16, 43);
    ctx.beginPath();
    ctx.moveTo(x, 375);
    ctx.lineTo(x + 20, 349);
    ctx.lineTo(x + 40, 375);
    ctx.fill();
  }
  ctx.font = `64px ${FONT_STENCIL}`;
  ctx.fillStyle = "#f8f2d8";
  ctx.textAlign = "center";
  ctx.fillText("CARGO", s / 2, 190);
  ctx.font = `600 26px ${FONT_HEAD}`;
  ctx.fillText("THIS SIDE UP", s / 2, 268);
  ctx.fillStyle = "#131a24";
  for (let x = 154; x < 356; x += 7) ctx.fillRect(x, 358, 2 + Math.floor(r() * 5), 46);
}

/** Staggered paving blocks, tiled across the courtyard. */
export function paving(): THREE.CanvasTexture {
  const s = 512;
  const [c, ctx] = canvas2d(s, s);
  const r = rng(3);
  ctx.fillStyle = "#242831";
  ctx.fillRect(0, 0, s, s);
  for (let row = 0; row < 16; row++) {
    for (let col = -1; col < 8; col++) {
      const tone = 76 + 28 * r();
      const x = col * 64 + (row % 2) * 32;
      ctx.fillStyle = `rgb(${tone},${tone + 3},${tone + 12})`;
      ctx.fillRect(x, row * 32, 63, 31);
      ctx.fillStyle = "#c5e1ef55";
      ctx.fillRect(x, row * 32, 62, 1);
    }
  }
  // Everything wraps at the edges, so the tile repeats without seams.
  for (let i = 0; i < 9000; i++) {
    const v = r();
    ctx.fillStyle = v > 0.5 ? `rgba(255,230,190,${r() * 0.12})` : `rgba(40,25,10,${r() * 0.14})`;
    const x = r() * s;
    const y = r() * s;
    const w = 1 + r() * 2;
    const h = 1 + r() * 2;
    ctx.fillRect(x, y, w, h);
    if (x + w > s) ctx.fillRect(x - s, y, w, h);
    if (y + h > s) ctx.fillRect(x, y - s, w, h);
    if (x + w > s && y + h > s) ctx.fillRect(x - s, y - s, w, h);
  }
  for (let i = 0; i < 26; i++) {
    ctx.strokeStyle = `rgba(60,40,20,${0.05 + r() * 0.07})`;
    ctx.lineWidth = 3 + r() * 6;
    const y = r() * s;
    for (const oy of [-s, 0, s]) {
      ctx.beginPath();
      for (let x = -32; x <= s + 32; x += 16) ctx.lineTo(x, y + oy + Math.sin((x / s) * Math.PI * 4 + i) * 10);
      ctx.stroke();
    }
  }
  const t = tex(c);
  t.wrapS = t.wrapT = THREE.RepeatWrapping;
  return t;
}

/** Sandstone blocks for the courtyard walls. */
export function sandstone(): THREE.CanvasTexture {
  const s = 512;
  const [c, ctx] = canvas2d(s, s);
  const r = rng(5);
  ctx.fillStyle = "#7d6446";
  ctx.fillRect(0, 0, s, s);
  const rows = 8;
  const bh = s / rows;
  for (let row = 0; row < rows; row++) {
    const off = row % 2 ? 0 : 48;
    for (let x = -off; x < s; x += 96) {
      const tone = 100 + r() * 40;
      ctx.fillStyle = `rgb(${tone + 25},${tone},${tone - 30})`;
      ctx.fillRect(x + 2, row * bh + 2, 92, bh - 4);
      ctx.fillStyle = "rgba(255,224,182,0.32)";
      ctx.fillRect(x + 2, row * bh + 2, 92, 3);
      ctx.fillStyle = "rgba(22,13,16,0.45)";
      ctx.fillRect(x + 2, (row + 1) * bh - 6, 92, 6);
      for (let k = 0; k < 30; k++) {
        ctx.fillStyle = `rgba(30,20,10,${r() * 0.2})`;
        ctx.fillRect(x + 3 + r() * 88, row * bh + 3 + r() * (bh - 8), 2 + r() * 4, 2 + r() * 3);
      }
    }
  }
  const t = tex(c);
  t.wrapS = t.wrapT = THREE.RepeatWrapping;
  return t;
}

/** Soft, lumpy puff for smoke. Grey on transparent. */
export function smokePuff(): THREE.CanvasTexture {
  const s = 256;
  const [c, ctx] = canvas2d(s, s);
  const r = rng(13);
  // Small lumps of uneven density spread wide, so the puff has billows rather than one smooth disc.
  for (let i = 0; i < 44; i++) {
    const a = r() * Math.PI * 2;
    const d = Math.sqrt(r()) * s * 0.24;
    const x = s / 2 + Math.cos(a) * d;
    const y = s / 2 + Math.sin(a) * d;
    const rad = s * (0.06 + r() * 0.12);
    const g = ctx.createRadialGradient(x, y, 0, x, y, rad);
    g.addColorStop(0, `rgba(255,255,255,${(0.12 + r() * 0.3).toFixed(3)})`);
    g.addColorStop(1, "rgba(255,255,255,0)");
    ctx.fillStyle = g;
    ctx.fillRect(0, 0, s, s);
  }
  // Fade out before the edge: the outer lumps would otherwise be cut off by the square sprite.
  const m = ctx.createRadialGradient(s / 2, s / 2, s * 0.3, s / 2, s / 2, s * 0.5);
  m.addColorStop(0, "rgba(0,0,0,1)");
  m.addColorStop(1, "rgba(0,0,0,0)");
  ctx.globalCompositeOperation = "destination-in";
  ctx.fillStyle = m;
  ctx.fillRect(0, 0, s, s);
  ctx.globalCompositeOperation = "source-over";
  return tex(c);
}

/** Radial glow, white. */
export function glow(): THREE.CanvasTexture {
  const s = 128;
  const [c, ctx] = canvas2d(s, s);
  const g = ctx.createRadialGradient(s / 2, s / 2, 0, s / 2, s / 2, s / 2);
  g.addColorStop(0, "rgba(255,255,255,1)");
  g.addColorStop(0.2, "rgba(255,255,255,0.55)");
  g.addColorStop(0.5, "rgba(255,255,255,0.12)");
  g.addColorStop(1, "rgba(255,255,255,0)");
  ctx.fillStyle = g;
  ctx.fillRect(0, 0, s, s);
  return tex(c);
}

/** Muzzle flash: a hot core with a few short, uneven flame tongues, soft at every edge. */
export function muzzleFlash(): THREE.CanvasTexture {
  const s = 256;
  const [c, ctx] = canvas2d(s, s);
  const r = rng(17);
  ctx.translate(s / 2, s / 2);
  ctx.globalCompositeOperation = "lighter";
  // A soft ellipse along +x from `x0` to `x1`, `w` wide.
  const blob = (x0: number, x1: number, w: number, inner: string, outer: string) => {
    ctx.save();
    ctx.translate((x0 + x1) / 2, 0);
    ctx.scale((x1 - x0) / 2, w / 2);
    const g = ctx.createRadialGradient(0, 0, 0, 0, 0, 1);
    g.addColorStop(0, inner);
    g.addColorStop(0.5, outer);
    g.addColorStop(1, "rgba(255,110,30,0)");
    ctx.fillStyle = g;
    ctx.fillRect(-1, -1, 2, 2);
    ctx.restore();
  };
  // Thin tongues of uneven length, so it reads as a burst of gas, not a star.
  const tongues = 8;
  for (let i = 0; i < tongues; i++) {
    const a = (i / tongues) * Math.PI * 2 + (r() - 0.5) * 0.7;
    const len = s * (0.08 + r() * r() * 0.3);
    ctx.save();
    ctx.rotate(a);
    blob(-s * 0.02, len, s * (0.025 + r() * 0.025), "rgba(255,220,155,0.6)", "rgba(255,150,60,0.16)");
    ctx.restore();
  }
  const g = ctx.createRadialGradient(0, 0, 0, 0, 0, s * 0.14);
  g.addColorStop(0, "rgba(255,226,160,1)");
  g.addColorStop(0.25, "rgba(255,195,110,0.65)");
  g.addColorStop(0.6, "rgba(255,145,50,0.15)");
  g.addColorStop(1, "rgba(255,120,30,0)");
  ctx.fillStyle = g;
  ctx.fillRect(-s / 2, -s / 2, s, s);
  return tex(c);
}

/** The bomb's top panel: keypad, an LCD and screws. Original design. */
export function bombPanel(): THREE.CanvasTexture {
  const [c, ctx] = canvas2d(512, 320);
  return repaintWithFonts(c, () => paintBombPanel(ctx, 512, 320));
}

function paintBombPanel(ctx: Ctx, w: number, h: number) {
  ctx.fillStyle = "#23261d";
  ctx.fillRect(0, 0, w, h);
  ctx.strokeStyle = "#0e100b";
  ctx.lineWidth = 8;
  ctx.strokeRect(4, 4, w - 8, h - 8);
  // LCD.
  ctx.fillStyle = "#0b1a0d";
  ctx.fillRect(30, 30, 260, 70);
  ctx.font = `600 40px ${FONT_MONO}`;
  ctx.fillStyle = "#ff4a3a";
  ctx.textAlign = "left";
  ctx.fillText("ARMED", 50, 80);
  // Keypad.
  const labels = ["1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "0", "#"];
  labels.forEach((l, i) => {
    const x = 32 + (i % 3) * 62;
    const y = 122 + Math.floor(i / 3) * 46;
    ctx.fillStyle = "#3b3f33";
    ctx.fillRect(x, y, 52, 38);
    ctx.fillStyle = "#cfd3c2";
    ctx.font = `600 22px ${FONT_MONO}`;
    ctx.textAlign = "center";
    ctx.fillText(l, x + 26, y + 27);
  });
  // Warning label.
  ctx.fillStyle = "#c8a032";
  ctx.fillRect(320, 30, 160, 70);
  ctx.fillStyle = "#1a1505";
  ctx.font = `30px ${FONT_STENCIL}`;
  ctx.textAlign = "center";
  ctx.fillText("DANGER", 400, 78);
  ctx.fillStyle = "#1a1c15";
  ctx.fillRect(320, 122, 160, 170);
  ctx.strokeStyle = "#555b48";
  ctx.lineWidth = 2;
  for (let i = 0; i < 8; i++) {
    ctx.beginPath();
    ctx.moveTo(330, 136 + i * 20);
    ctx.lineTo(470, 136 + i * 20);
    ctx.stroke();
  }
  ctx.fillStyle = "#8a8e80";
  for (const [x, y] of [
    [18, 18],
    [w - 18, 18],
    [18, h - 18],
    [w - 18, h - 18],
  ]) {
    ctx.beginPath();
    ctx.arc(x, y, 6, 0, Math.PI * 2);
    ctx.fill();
  }
}

/** A small text label as an alpha mask (white on black), e.g. the limit on the 3D trace. Used as an alphaMap with
 * the colour on the material, the text's edges keep their colour instead of filtering toward black. */
export function label(text: string, w = 512, h = 96, size = 54): THREE.CanvasTexture {
  const [c, ctx] = canvas2d(w, h);
  ctx.fillStyle = "#000";
  ctx.fillRect(0, 0, w, h);
  ctx.font = `600 ${size}px ${FONT_HEAD}`;
  spaced(ctx, size * 0.08);
  ctx.fillStyle = "#fff";
  ctx.textAlign = "left";
  ctx.textBaseline = "middle";
  ctx.fillText(text, 8, h / 2);
  return tex(c, false);
}

export const CARD_W = 400;
export const CARD_H = 520;
/** 500 × 650 covers a lifted card at 1440p and the renderer’s 1.5 pixel ratio. */
const CARD_SCALE = 1.25;
/** The cards' white: linear 0.67, under the bloom threshold, so the title and the item don't blur. */
const CARD_WHITE = "#d6d6d6";

/** CS2 rarity colour and an item-type label per card. */
const RARITY: Record<CardDef["id"], { color: string; type: string }> = {
  download: { color: "#e4ae39", type: "TOOL" },
  start: { color: "#5e98d9", type: "GUIDE" },
  timing: { color: "#eb4b4b", type: "DRILL" },
  panel: { color: "#d32ce6", type: "HUD" },
  review: { color: "#8847ff", type: "REPLAY" },
  after: { color: "#4b69ff", type: "STATS" },
};

export function rarityColor(card: CardDef): string {
  return RARITY[card.id]?.color ?? card.color;
}

/** The card's "item": flat line art, about 200 px across around (cx, cy). */
function glyph(ctx: Ctx, kind: CardDef["glyph"], cx: number, cy: number, color: string) {
  ctx.strokeStyle = color;
  ctx.fillStyle = color;
  ctx.lineWidth = 6;
  ctx.lineCap = "round";
  ctx.lineJoin = "round";
  const arrowDown = (x: number, y0: number, y1: number, head: number) => {
    ctx.beginPath();
    ctx.moveTo(x, y0);
    ctx.lineTo(x, y1);
    ctx.moveTo(x - head, y1 - head);
    ctx.lineTo(x, y1);
    ctx.lineTo(x + head, y1 - head);
    ctx.stroke();
  };
  switch (kind) {
    case "drop": {
      // A demo file with an arrow dropping onto it.
      ctx.beginPath();
      ctx.moveTo(cx - 52, cy - 30);
      ctx.lineTo(cx + 24, cy - 30);
      ctx.lineTo(cx + 52, cy - 2);
      ctx.lineTo(cx + 52, cy + 84);
      ctx.lineTo(cx - 52, cy + 84);
      ctx.closePath();
      ctx.stroke();
      ctx.beginPath();
      ctx.moveTo(cx + 24, cy - 30);
      ctx.lineTo(cx + 24, cy - 2);
      ctx.lineTo(cx + 52, cy - 2);
      ctx.stroke();
      ctx.font = `700 28px ${FONT_MONO}`;
      ctx.textAlign = "center";
      ctx.textBaseline = "alphabetic";
      ctx.fillText(".dem", cx, cy + 48);
      arrowDown(cx, cy - 104, cy - 44, 18);
      break;
    }
    case "graph": {
      // The real speed trace, as a white line over the dashed limit.
      const x = cx - 100;
      const y = cy - 66;
      const gw = 200;
      const gh = 132;
      const n = SPEED.length;
      const px = (i: number) => x + (i / (n - 1)) * gw;
      const py = (s: number) => y + gh - (s / MAX_SPEED) * gh;
      ctx.lineWidth = 3;
      ctx.beginPath();
      ctx.moveTo(x, y);
      ctx.lineTo(x, y + gh);
      ctx.lineTo(x + gw, y + gh);
      ctx.stroke();
      ctx.save();
      ctx.globalAlpha = 0.55;
      ctx.setLineDash([8, 7]);
      ctx.lineWidth = 2;
      ctx.beginPath();
      ctx.moveTo(x, py(LIMIT));
      ctx.lineTo(x + gw, py(LIMIT));
      ctx.stroke();
      ctx.restore();
      ctx.lineWidth = 6;
      ctx.beginPath();
      for (let i = 0; i < n; i++) {
        if (i === 0) ctx.moveTo(px(i), py(SPEED[i]));
        else ctx.lineTo(px(i), py(SPEED[i]));
      }
      ctx.stroke();
      const si = -FIRST;
      ctx.beginPath();
      ctx.arc(px(si), py(SPEED[si]), 8, 0, Math.PI * 2);
      ctx.fill();
      break;
    }
    case "panel": {
      ctx.lineWidth = 5;
      ctx.strokeRect(cx - 96, cy - 76, 192, 152);
      check(ctx, cx - 76, cy - 60, 34, color, 7);
      ctx.fillRect(cx - 28, cy - 50, 100, 14);
      ctx.globalAlpha = 0.5;
      ctx.fillRect(cx - 76, cy + 2, 152, 10);
      ctx.fillRect(cx - 76, cy + 26, 112, 10);
      ctx.fillRect(cx - 76, cy + 50, 132, 10);
      ctx.globalAlpha = 1;
      break;
    }
    case "step": {
      // A tick ruler with one tick picked, and step arrows.
      for (let i = -6; i <= 6; i++) {
        const x = cx + i * 15;
        ctx.globalAlpha = i === 2 ? 1 : 0.5;
        ctx.lineWidth = i === 2 ? 7 : 4;
        ctx.beginPath();
        ctx.moveTo(x, cy - (i === 2 ? 56 : i % 3 === 0 ? 30 : 18));
        ctx.lineTo(x, cy + 24);
        ctx.stroke();
      }
      ctx.globalAlpha = 1;
      ctx.lineWidth = 6;
      ctx.beginPath();
      ctx.moveTo(cx - 64, cy + 56);
      ctx.lineTo(cx - 92, cy + 74);
      ctx.lineTo(cx - 64, cy + 92);
      ctx.moveTo(cx - 98, cy + 56);
      ctx.lineTo(cx - 98, cy + 92);
      ctx.moveTo(cx + 64, cy + 56);
      ctx.lineTo(cx + 92, cy + 74);
      ctx.lineTo(cx + 64, cy + 92);
      ctx.moveTo(cx + 98, cy + 56);
      ctx.lineTo(cx + 98, cy + 92);
      ctx.stroke();
      break;
    }
    case "check": {
      ctx.lineWidth = 6;
      ctx.beginPath();
      ctx.arc(cx, cy, 76, 0, Math.PI * 2);
      ctx.stroke();
      check(ctx, cx - 42, cy - 36, 84, color, 11);
      break;
    }
    case "arrow": {
      ctx.lineWidth = 9;
      arrowDown(cx, cy - 88, cy + 34, 36);
      ctx.beginPath();
      ctx.moveTo(cx - 84, cy + 26);
      ctx.lineTo(cx - 84, cy + 76);
      ctx.lineTo(cx + 84, cy + 76);
      ctx.lineTo(cx + 84, cy + 26);
      ctx.stroke();
      break;
    }
  }
}

/** A CS2 inventory item tile: dark tile, rarity light behind the item, name and sub-label, rarity bar. */
export function paintCard(c: HTMLCanvasElement, card: CardDef, index: number) {
  const ctx = c.getContext("2d");
  if (!ctx) return;
  const w = CARD_W;
  const h = CARD_H;
  c.width = w * CARD_SCALE;
  c.height = h * CARD_SCALE;
  ctx.setTransform(CARD_SCALE, 0, 0, CARD_SCALE, 0, 0);
  const rarity = rarityColor(card);
  const type = RARITY[card.id]?.type ?? "ITEM";
  const artBottom = 364;
  const bar = 12;

  const bg = ctx.createLinearGradient(0, 0, 0, h);
  bg.addColorStop(0, "#2a2f36");
  bg.addColorStop(1, "#14171b");
  ctx.fillStyle = bg;
  ctx.fillRect(0, 0, w, h);

  // Rarity light behind the item, and a tint rising from the bottom of the art.
  const gy = 196;
  const light = ctx.createRadialGradient(w / 2, gy, 0, w / 2, gy, 210);
  light.addColorStop(0, hexA(rarity, 0.62));
  light.addColorStop(0.5, hexA(rarity, 0.24));
  light.addColorStop(1, hexA(rarity, 0));
  ctx.fillStyle = light;
  ctx.fillRect(0, 0, w, artBottom);
  const tint = ctx.createLinearGradient(0, artBottom - 110, 0, artBottom);
  tint.addColorStop(0, hexA(rarity, 0));
  tint.addColorStop(1, hexA(rarity, 0.3));
  ctx.fillStyle = tint;
  ctx.fillRect(0, artBottom - 110, w, 110);

  // The item.
  ctx.save();
  ctx.shadowColor = "rgba(0,0,0,0.45)";
  ctx.shadowBlur = 18;
  ctx.shadowOffsetY = 6;
  glyph(ctx, card.glyph, w / 2, gy, CARD_WHITE);
  ctx.restore();

  // Name plate.
  ctx.fillStyle = "rgba(0,0,0,0.22)";
  ctx.fillRect(0, artBottom, w, h - artBottom);
  ctx.fillStyle = "rgba(255,255,255,0.08)";
  ctx.fillRect(0, artBottom, w, 1);

  ctx.textBaseline = "alphabetic";
  ctx.textAlign = "left";
  let size = 44;
  ctx.font = `700 ${size}px ${FONT_HEAD}`;
  spaced(ctx, 1);
  while (ctx.measureText(card.title).width > w - 44 && size > 26) {
    size -= 2;
    ctx.font = `700 ${size}px ${FONT_HEAD}`;
  }
  ctx.fillStyle = CARD_WHITE;
  ctx.fillText(card.title.toUpperCase(), 22, artBottom + 56);
  spaced(ctx, 0);
  let sub = 22;
  ctx.font = `600 ${sub}px ${FONT_HEAD}`;
  while (ctx.measureText(card.line).width > w - 44 && sub > 14) {
    sub -= 1;
    ctx.font = `600 ${sub}px ${FONT_HEAD}`;
  }
  ctx.fillStyle = "#9aa1a9";
  ctx.fillText(card.line, 22, artBottom + 94);

  // Rarity bar.
  ctx.fillStyle = rarity;
  ctx.fillRect(0, h - bar, w, bar);

  // Index and type.
  ctx.font = `500 19px ${FONT_MONO}`;
  ctx.fillStyle = "#8a9099";
  ctx.textAlign = "left";
  ctx.fillText(`#${String(index + 1).padStart(2, "0")}`, 18, 36);
  ctx.font = `600 19px ${FONT_HEAD}`;
  spaced(ctx, 2);
  ctx.textAlign = "right";
  ctx.fillText(type, w - 16, 36);
  spaced(ctx, 0);

  // 1px light border, square corners.
  ctx.strokeStyle = "rgba(255,255,255,0.15)";
  ctx.lineWidth = 1;
  ctx.strokeRect(0.5, 0.5, w - 1, h - 1);
}

export function hexA(hex: string, a: number): string {
  const v = parseInt(hex.slice(1), 16);
  return `rgba(${(v >> 16) & 255},${(v >> 8) & 255},${v & 255},${a})`;
}

export function cardTexture(card: CardDef, index: number): THREE.CanvasTexture {
  const [c] = canvas2d(CARD_W, CARD_H);
  paintCard(c, card, index);
  const t = tex(c);
  // The cards turn away from the camera by up to 30 degrees.
  t.anisotropy = 8;
  return t;
}

/** Pixel mask of a word in the stencil font, for the voxel letters. */
export function wordMask(text: string, height: number): { w: number; h: number; on: (x: number, y: number) => boolean } {
  const fontPx = Math.round(height * 1.25);
  const [, mctx] = canvas2d(10, 10);
  mctx.font = `${fontPx}px ${FONT_STENCIL}`;
  const pad = Math.ceil(fontPx * 0.15);
  const tw = Math.ceil(mctx.measureText(text).width) + pad * 2;
  const [, ctx] = canvas2d(tw, height);
  ctx.font = `${fontPx}px ${FONT_STENCIL}`;
  ctx.fillStyle = "#fff";
  ctx.textBaseline = "alphabetic";
  ctx.fillText(text, pad, height * 0.92);
  const data = ctx.getImageData(0, 0, tw, height).data;
  return { w: tw, h: height, on: (x, y) => data[(y * tw + x) * 4 + 3] > 120 };
}
