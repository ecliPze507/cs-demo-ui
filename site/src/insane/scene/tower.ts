// The throne: crates, a tower of CRT monitors, the planted bomb on its seat, and the voxel word at its foot.
import * as THREE from "three";
import { crtBox, type Props } from "./props";
import { mergeGeometries } from "three/examples/jsm/utils/BufferGeometryUtils.js";
import type { Screen } from "../contract";
import type { Frame, Part } from "./shared";
import { fogUniforms } from "./shared";
import { GLSL_NOISE, rng } from "./util";
import {
  ATLAS_COLS,
  ATLAS_ROWS,
  PANEL_TILES,
  TILE_ANSWER,
  TILE_COPE,
  TILE_DATA,
  TILE_QUESTION,
  TILE_SHEET,
  TILE_SHEET_PAD,
  TILE_STATIC,
  TILE_H,
  bombPanel,
  glow,
  monitorAtlas,
  paintMonitorAtlas,
  wordMask,
} from "./textures";

export interface Tower extends Part {
  group: THREE.Group;
  /** World position of the bomb's LED. */
  led: THREE.Vector3;
  /** Repaint text textures after the fonts load. */
  refresh(): void;
  /** The monitor a ray hits first, if any. */
  hitTest(raycaster: THREE.Raycaster): MonitorHit | null;
  /** Breaks the screen at `uv` (a fresh break) or knocks a dead set again. The "?" set answers instead of breaking,
   *  the first time. `screen` names a set with a joke on it. */
  breakMonitor(hit: MonitorHit, time: number): { fresh: boolean; screen: Screen | null };
  /** "DATA IS SEXY" blinks on a working set for a few seconds. False if none is left. */
  dataIsSexy(): boolean;
  /** Round mode: cover and the breakable monitors, which also stop shots. */
  solids: THREE.Object3D[];
  monitors: THREE.Object3D[];
  /** Round mode: ground plans of the crates, low monitors and voxel word, to walk into. */
  footprints(): Rect[];
}

/** A ground plan on the x-z plane. */
export interface Rect {
  x0: number;
  x1: number;
  z0: number;
  z1: number;
}

export interface MonitorHit {
  index: number;
  point: THREE.Vector3;
  /** World normal of the face that was hit. */
  normal: THREE.Vector3;
  /** Where on the screen, 0..1; the screen's centre for a hit on the case. */
  uv: THREE.Vector2;
}

const SCREEN_VERT = /* glsl */ `
attribute float aTile;
attribute float aSeed;
attribute float aOrder;
attribute vec3 aBreak;
uniform float uPower;
// One value per set, not interpolated: interpolation wobbles them from pixel to pixel, and mod() and the hashes
// turned that into speckle (tiles mixed with their neighbours, glitches and shards breaking into dots).
flat varying vec3 vBreak;
varying vec2 vUv;
flat varying float vTile;
flat varying float vSeed;
flat varying float vOn;
#include <fog_pars_vertex>
void main() {
  vUv = uv;
  vTile = aTile;
  vSeed = aSeed;
  vBreak = aBreak;
  vOn = smoothstep(aOrder, aOrder + 0.03, uPower);
  vec4 p = vec4(position, 1.0);
  #ifdef USE_INSTANCING
  p = instanceMatrix * p;
  #endif
  vec4 mvPosition = modelViewMatrix * p;
  gl_Position = projectionMatrix * mvPosition;
  #include <fog_vertex>
}
`;

const SCREEN_FRAG = /* glsl */ `
uniform sampler2D uAtlas;
uniform float uTime, uStatic, uBright, uReveal, uBoot;
varying vec2 vUv;
flat varying float vTile;
flat varying float vSeed;
flat varying float vOn;
flat varying vec3 vBreak;
#include <fog_pars_fragment>
${GLSL_NOISE}

// A shot screen: a white flash, the picture collapsing to a line, then dead glass with cracks around the hole.
vec3 broken(vec2 uv, vec2 c, float t, vec3 picture) {
  vec2 d = (uv - vBreak.yz) * vec2(1.28, 1.0);
  float len = length(d);
  // One pixel, in the units of d. Lines thinner than that widen to it and dim instead of breaking up.
  float px = max(fwidth(d.x), fwidth(d.y));
  float ang = atan(d.y, d.x) / 6.2831853;
  // Noise on the direction rather than the angle, so it has no seam where atan() wraps.
  float jag = vnoise(vec2(len * 9.0, 0.0) + d / max(len, 1e-4) * 2.07 + vSeed * 40.0);
  // Long cracks out to the frame, short ones near the hole, two jagged rings.
  float sector = ang * 9.0 + jag * 0.45 + vSeed * 3.0;
  float spokes = abs(fract(sector) - 0.5) * len;
  float sw = 0.007 + 0.012 * len;
  float swa = max(sw, px * 1.43);
  float crack = (1.0 - smoothstep(0.0, swa, spokes)) * (sw / swa) * (1.0 - smoothstep(0.6, 1.3, len + jag * 0.4));
  float fine = abs(fract(ang * 23.0 + jag * 0.8 + vSeed * 5.0) - 0.5) * len;
  float fwa = max(0.003, px * 3.66);
  crack = max(crack, (1.0 - smoothstep(0.0, fwa, fine)) * (0.003 / fwa) * smoothstep(0.32, 0.1, len) * 0.7);
  float ringPos = len * 8.0 + jag * 0.7;
  float rwa = max(0.035, px * 8.0);
  float rings = (1.0 - smoothstep(0.0, rwa, 0.5 - abs(fract(ringPos) - 0.5))) * (0.035 / rwa);
  rings *= smoothstep(0.04, 0.06, len) * smoothstep(0.22, 0.18, len);
  // Each shard of glass between the cracks tilts a little and catches the light its own way. mod() keeps the
  // shard across the atan() wrap whole.
  float facet = hash12(vec2(mod(floor(sector), 9.0), floor(ringPos)) + vSeed * 13.0);
  float grit = mix(step(0.5, hash12(floor(uv * vec2(90.0, 70.0)) + vSeed * 9.0)), 0.5, smoothstep(0.006, 0.012, px));
  float crushed = smoothstep(0.065, 0.035, len) * grit + smoothstep(0.2, 0.05, len) * 0.25;
  float hw = max(0.005, px);
  float hole = 1.0 - smoothstep(0.031 - hw, 0.031 + hw, len);
  float rim = smoothstep(0.031 - hw, 0.031 + hw, len) * (1.0 - smoothstep(0.043 - hw, 0.043 + hw, len));
  vec3 glass = vec3(0.05, 0.06, 0.065) * facet * facet * smoothstep(0.78, 0.72, len);
  // Some shards keep the picture for a moment, flickering as the tube dies.
  float alive = step(0.55, facet) * smoothstep(0.08, 0.2, len) * exp(-t * 1.4);
  float fl = 0.55 + 0.45 * step(0.35, hash12(vec2(floor(uTime * 22.0), facet * 61.0)));
  glass += picture * alive * fl * 0.85;
  // A last green flicker along the cracks now and then.
  float spark = step(0.94, hash12(vec2(floor(uTime * 18.0), vSeed * 77.0))) * exp(-t * 0.3);
  glass += vec3(0.2, 0.9, 0.35) * spark * (crack + rings) * 0.8;
  // Cracked glass catching the scene's light.
  glass += vec3(0.62, 0.7, 0.72) * (crack + rings * 0.8 + crushed * 0.35 + rim * 0.6);
  // The break runs out from the hole in about a quarter of a second; ahead of it the tube is dark, so the set doesn't
  // light up as a flat card at the hit.
  float spread = smoothstep(len - 0.12, len, t * 4.5);
  vec3 col = vec3(0.01, 0.012, 0.014) + glass * spread;
  // The flash of the tube going, brightest at the hole, then the picture collapsing to a line.
  col += vec3(1.1, 1.3, 1.15) * exp(-t * 30.0) * (0.12 + 1.4 * exp(-len * 7.0));
  float squash = smoothstep(0.45, 0.06, t);
  float line = exp(-abs(c.y) * (40.0 + t * 400.0)) * (1.0 - smoothstep(0.0, 0.25, abs(c.x) - (0.5 - t) * 2.0));
  col += vec3(0.6, 1.4, 0.8) * line * squash;
  col = mix(col, vec3(0.0), hole);
  return col;
}

void main() {
  vec2 c = vUv * 2.0 - 1.0;
  vec2 uv = c * (1.0 + 0.07 * dot(c, c)) * 0.5 + 0.5;
  float edge = smoothstep(0.0, 0.05, min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y)));
  float tile = floor(vTile + 0.5);
  float row = floor((tile + 0.5) / ${ATLAS_COLS}.0);
  float col = tile - row * ${ATLAS_COLS}.0;
  float ty = clamp(uv.y, 0.0, 1.0);
  // The spreadsheet scrolls, for ever, inside its tile's margin.
  float ys = 1.0;
  if (abs(tile - ${TILE_SHEET}.0) < 0.5) {
    ys = ${(1 - (2 * TILE_SHEET_PAD) / TILE_H).toFixed(5)};
    ty = ${(TILE_SHEET_PAD / TILE_H).toFixed(5)} + fract(ty - uTime * 0.06) * ys;
  }
  vec2 auv = vec2((col + clamp(uv.x, 0.0, 1.0)) / ${ATLAS_COLS}.0, 1.0 - (row + 1.0 - ty) / ${ATLAS_ROWS}.0);
  // Mip level from the unwrapped coordinates (fract() would pick the smallest mip along the sheet's wrap), a little
  // sharper than the default for the text.
  vec2 guv = uv * vec2(1.0, ys) / vec2(${ATLAS_COLS}.0, ${ATLAS_ROWS}.0);
  vec3 content = textureGrad(uAtlas, auv, dFdx(guv) * 0.8, dFdy(guv) * 0.8).rgb;
  content = content * vec3(0.9, 1.05, 0.92) * 1.6 + vec3(0.01, 0.03, 0.015);
  // Green static.
  float n = hash12(floor(uv * vec2(140.0, 100.0)) + floor(uTime * 24.0) * 17.0 + vSeed * 311.0);
  vec3 stat = vec3(0.25, 1.0, 0.45) * (n * n) * 1.6;
  float glitch = step(0.975, hash12(vec2(vSeed * 91.0, floor(uTime * 2.5 + vSeed * 7.0))));
  float s = max(uStatic, max(glitch, step(${TILE_STATIC}.0 - 0.5, tile)));
  vec3 lit = mix(content, stat, s);
  // The beige set boots with the reveal: a white line that opens into the picture.
  if (abs(tile - ${TILE_COPE}.0) < 0.5) {
    float b = clamp((uBoot - 0.15) / 0.4, 0.0, 1.0);
    float ow = fwidth(c.y) * 0.5;
    float oh = b * b * 1.05 + 0.015;
    float open = (1.0 - smoothstep(oh - ow, oh + ow, abs(c.y))) * step(0.0, uBoot);
    lit = (lit * b + vec3(1.4, 1.45, 1.4) * (1.0 - b)) * open;
  }
  if (abs(tile - ${TILE_DATA}.0) < 0.5) lit *= 0.2 + 0.8 * step(0.3, fract(uTime * 1.6));
  // Rolling bar, scanlines, flicker.
  lit *= 1.0 + 0.35 * smoothstep(0.92, 1.0, fract(uv.y * 0.7 - uTime * 0.25 + vSeed));
  // Scanlines fade out where they are finer than the pixels, so they don't beat into the picture.
  float scanFine = 1.0 - smoothstep(0.2, 0.4, fwidth(uv.y) * 520.0 / 6.2831853);
  lit *= 0.72 + 0.28 * sin(uv.y * 520.0) * scanFine;
  lit *= 0.9 + 0.1 * sin(uTime * 53.0 + vSeed * 40.0);
  vec3 off = vec3(0.012, 0.016, 0.018) + vec3(0.03, 0.03, 0.04) * smoothstep(0.2, 1.0, uv.y) * (1.0 - uv.x);
  vec3 outC = mix(off, lit * uBright, vOn) * edge;
  if (vBreak.x >= 0.0) outC = broken(uv, c, max(0.0, uTime - vBreak.x), lit * uBright) * edge;
  // A cool reflection along the glass shoulder, clear of the picture centre.
  float rim = smoothstep(0.52, 1.0, dot(c, c));
  outC += vec3(0.055, 0.082, 0.11) * rim * edge * smoothstep(0.35, 0.9, uv.y);
  gl_FragColor = vec4(outC, 1.0);
  #include <fog_fragment>
}
`;

const WORD_VERT = /* glsl */ `
attribute vec3 aCells;
varying vec3 vN;
varying vec2 vUv;
varying float vCol;
#include <fog_pars_vertex>
void main() {
  vN = normal;
  vUv = uv * aCells.xy;
  vCol = aCells.z;
  vec4 p = vec4(position, 1.0);
  #ifdef USE_INSTANCING
  p = instanceMatrix * p;
  #endif
  vec4 mvPosition = modelViewMatrix * p;
  gl_Position = projectionMatrix * mvPosition;
  #include <fog_vertex>
}
`;

const WORD_FRAG = /* glsl */ `
uniform float uTime, uGlow;
varying vec3 vN;
varying vec2 vUv;
varying float vCol;
#include <fog_pars_fragment>
void main() {
  vec3 green = vec3(0.5, 1.0, 0.22);
  float front = step(0.5, vN.z);
  vec2 cellUv = fract(vUv);
  vec2 e = min(cellUv, 1.0 - cellUv);
  // The dark edge of each cell, never thinner than a pixel (and fainter when widened); where the cells are too small
  // for it, its average, so the grid doesn't beat into a moire.
  float fw = max(fwidth(vUv.x), fwidth(vUv.y));
  float lw = max(0.14, fw);
  float cell = 1.0 - (1.0 - smoothstep(0.0, lw, min(e.x, e.y))) * (0.14 / lw);
  cell = mix(cell, 0.74, smoothstep(0.3, 0.45, fw));
  float sweep = smoothstep(0.9, 1.0, sin((vCol + floor(vUv.x)) * 0.06 - uTime * 2.2) * 0.5 + 0.5);
  vec3 face = green * (0.5 + sweep * 0.9) * (0.2 + 0.8 * cell);
  vec3 side = green * 0.12 + vec3(0.02);
  vec3 col = mix(side, face, front) * uGlow + vec3(0.01) * (1.0 - uGlow);
  gl_FragColor = vec4(col, 1.0);
  #include <fog_fragment>
}
`;

export function createTower(props: Props): Tower {
  const group = new THREE.Group();
  const r = rng(42);
  const v = new THREE.Vector3();
  const q = new THREE.Quaternion();
  const e = new THREE.Euler();
  const s = new THREE.Vector3();
  const mat = (x: number, y: number, z: number, rx: number, ry: number, rz: number, sx: number, sy = sx, sz = sx) =>
    new THREE.Matrix4().compose(v.set(x, y, z), q.setFromEuler(e.set(rx, ry, rz)), s.set(sx, sy, sz));

  // Crates.
  const CR = 2.6;
  const wood: THREE.Matrix4[] = [];
  const metal: THREE.Matrix4[] = [];
  const crate = (x: number, y: number, z: number, size: number, ry: number) => {
    if (y === 0) props.shade(x, z, size);
    (r() < 0.32 ? metal : wood).push(mat(x, y + size / 2, z, 0, ry, 0, size));
  };
  for (let i = 0; i < 7; i++) for (let k = 0; k < 3; k++) crate((i - 3) * (CR + 0.06), 0, (k - 1) * (CR + 0.06), CR, (r() - 0.5) * 0.12);
  for (let i = 0; i < 6; i++) for (let k = 0; k < 2; k++) crate((i - 2.5) * (CR + 0.06), CR, (k - 0.7) * (CR + 0.06), CR, (r() - 0.5) * 0.1);
  // Steps up the front, and stacks around the courtyard.
  for (const [x, z] of [
    [-5.5, 5.2],
    [5.5, 5.2],
    [-8.5, 4.4],
    [8.5, 4.4],
  ])
    crate(x, 0, z, 2.0, (r() - 0.5) * 0.5);
  const stacks: [number, number, number][] = [
    [-24, 14, 3],
    [-19, 19, 2],
    [23, 15, 3],
    [17, 21, 1],
    [-30, -10, 2],
    [32, -14, 3],
    [-14, -18, 2],
    [12, -22, 2],
    [-40, 4, 1],
    [40, 6, 2],
  ];
  for (const [x, z, h] of stacks) {
    const size = 2.2 + r() * 0.6;
    for (let k = 0; k < h; k++) crate(x + (r() - 0.5) * 0.3, k * size, z + (r() - 0.5) * 0.3, size, (r() - 0.5) * 0.4);
    if (r() < 0.7) crate(x + size + 0.1, 0, z + (r() - 0.5), size, r());
  }
  const box = new THREE.BoxGeometry(1, 1, 1);
  const woodMesh = new THREE.InstancedMesh(box, props.crates.wood, wood.length);
  wood.forEach((m, i) => woodMesh.setMatrixAt(i, m));
  const metalMesh = new THREE.InstancedMesh(box, props.crates.metal, metal.length);
  metal.forEach((m, i) => metalMesh.setMatrixAt(i, m));
  group.add(woodMesh, metalMesh);

  // Monitors.
  type Mon = { m: THREE.Matrix4; tile: number; order: number };
  const mons: Mon[] = [];
  const top = CR * 2;
  const MW = 2.4;
  const MH = 2.05;
  const pickTile = () => {
    const x = r();
    if (x < 0.12) return TILE_STATIC;
    return Math.floor(r() * PANEL_TILES);
  };
  const mon = (x: number, y: number, z: number, ry: number, rz = 0, rx = 0, order = r()) =>
    mons.push({ m: mat(x, y, z, rx, ry, rz, 1), tile: pickTile(), order });
  const back = [6, 6, 5, 5, 4, 4, 3, 2, 1];
  // The sets with a joke on them, near the top where they show; and where "DATA IS SEXY" may go, middle first.
  let cope = 0;
  let question = 0;
  let sheet = 0;
  const spots: { i: number; x: number }[] = [];
  back.forEach((count, lvl) => {
    for (let j = 0; j < count; j++) {
      const x = (j - (count - 1) / 2) * (MW + 0.12) + (r() - 0.5) * 0.25;
      if (lvl === 8) cope = mons.length;
      else if (lvl === 7 && j === 0) question = mons.length;
      else if (lvl === 6 && j === 2) sheet = mons.length;
      else if (lvl >= 4) spots.push({ i: mons.length, x });
      mon(x, top + lvl * MH + 1.0, -1.6 + (r() - 0.5) * 0.3, (r() - 0.5) * 0.18 - x * 0.02, (r() - 0.5) * 0.06);
    }
  });
  [5, 5, 4, 4, 3, 2].forEach((count, lvl) => {
    for (let j = 0; j < count; j++) {
      const x = (j - (count - 1) / 2) * (MW + 0.15);
      mon(x, top + lvl * MH + 1.0 + 0.5, -4.2, (r() - 0.5) * 0.3);
    }
  });
  // Throne arms.
  for (const sgn of [-1, 1]) {
    for (let lvl = 0; lvl < 3; lvl++) {
      mon(sgn * 6.2, top + lvl * MH + 1.0, 0.9, -sgn * 0.35 + (r() - 0.5) * 0.1, (r() - 0.5) * 0.05);
    }
    mon(sgn * 9.6, CR + 1.0, 1.0, -sgn * 0.5, 0);
    mon(sgn * 9.8, CR + 1.0 + MH, 0.6, -sgn * 0.45, (r() - 0.5) * 0.2);
  }
  // Scattered on the ground, some tipped over.
  for (let i = 0; i < 16; i++) {
    const a = (i / 16) * Math.PI * 2 + r() * 0.3;
    const rad = 11 + r() * 7;
    const x = Math.sin(a) * rad;
    const z = Math.cos(a) * rad * 0.7 - 1;
    if (Math.abs(x) < 13 && z > 2) continue;
    props.shade(x, z, MW);
    const tipped = r() < 0.3;
    mon(x, tipped ? 1.2 : 1.0, z, a + Math.PI + (r() - 0.5), tipped ? (r() - 0.5) * 1.2 : 0, tipped ? -0.5 : 0, r() < 0.25 ? 2 : r());
    if (r() < 0.4) mon(x + (r() - 0.5) * 0.4, 1.0 + MH, z, a + Math.PI + (r() - 0.5) * 0.6, 0, 0);
  }
  spots.sort((a, b) => Math.abs(a.x) - Math.abs(b.x));
  mons[cope].tile = TILE_COPE;
  mons[question].tile = TILE_QUESTION;
  mons[sheet].tile = TILE_SHEET;
  const front = crtBox(MW, 2.0, 0.5);
  const tail = crtBox(1.8, 1.5, 1.5, true);
  tail.translate(0, -0.05, -0.95);
  const bodyGeo = mergeGeometries([front, tail]);
  const bodyMat = new THREE.MeshLambertMaterial({ map: props.casing });
  const bodies = new THREE.InstancedMesh(bodyGeo, bodyMat, mons.length);
  const tones = [0x454954, 0x524f48, 0xb8ab94, 0x292c33, 0x988f7e];
  const c = new THREE.Color();
  mons.forEach((mo, i) => {
    bodies.setMatrixAt(i, mo.m);
    bodies.setColorAt(i, c.setHex(tones[Math.floor(r() * tones.length)]));
  });
  group.add(bodies);
  // The beige set: its own case, lit a little from inside so the green light doesn't drown it, and only once the
  // scene is up. Its instance among the others is hidden: a case just around it z-fought with the screen.
  const copeMat = new THREE.MeshLambertMaterial({ map: props.casing, emissiveMap: props.casing, color: 0xb8ab88, emissive: 0x857a5c, emissiveIntensity: 0 });
  const copeBody = new THREE.Mesh(bodyGeo, copeMat);
  copeBody.matrixAutoUpdate = false;
  group.add(copeBody);
  bodies.setMatrixAt(cope, new THREE.Matrix4().makeScale(0, 0, 0));

  const atlas = monitorAtlas();
  const screenGeo = new THREE.PlaneGeometry(2.05, 1.6);
  screenGeo.translate(0, 0.02, 0.255);
  const tileArr = new Float32Array(mons.length);
  const seedArr = new Float32Array(mons.length);
  const orderArr = new Float32Array(mons.length);
  mons.forEach((mo, i) => {
    tileArr[i] = mo.tile;
    seedArr[i] = r();
    orderArr[i] = mo.order;
  });
  const tileAttr = new THREE.InstancedBufferAttribute(tileArr, 1);
  tileAttr.setUsage(THREE.DynamicDrawUsage);
  screenGeo.setAttribute("aTile", tileAttr);
  screenGeo.setAttribute("aSeed", new THREE.InstancedBufferAttribute(seedArr, 1));
  screenGeo.setAttribute("aOrder", new THREE.InstancedBufferAttribute(orderArr, 1));
  const breakArr = new Float32Array(mons.length * 3).fill(-1);
  const breakAttr = new THREE.InstancedBufferAttribute(breakArr, 3);
  breakAttr.setUsage(THREE.DynamicDrawUsage);
  screenGeo.setAttribute("aBreak", breakAttr);
  const screenMat = new THREE.ShaderMaterial({
    vertexShader: SCREEN_VERT,
    fragmentShader: SCREEN_FRAG,
    uniforms: {
      ...fogUniforms(),
      uAtlas: { value: atlas },
      uTime: { value: 0 },
      uPower: { value: 0 },
      uStatic: { value: 1 },
      uBright: { value: 1 },
      uReveal: { value: 0 },
      uBoot: { value: -1 },
    },
    fog: true,
  });
  const screens = new THREE.InstancedMesh(screenGeo, screenMat, mons.length);
  mons.forEach((mo, i) => screens.setMatrixAt(i, mo.m));
  group.add(screens);

  // A beret on the beige set. It falls off when the set is shot.
  const beret = new THREE.Group();
  const beretMat = new THREE.MeshLambertMaterial({ color: 0x35384b, emissive: 0x070810 });
  const crown = new THREE.Mesh(new THREE.SphereGeometry(1.05, 16, 8), beretMat);
  crown.scale.set(1, 0.34, 1);
  const stalk = new THREE.Mesh(new THREE.CylinderGeometry(0.05, 0.07, 0.24, 8), beretMat);
  stalk.position.y = 0.44;
  beret.add(crown, stalk);
  beret.matrixAutoUpdate = false;
  group.add(beret);
  const beretOn = new THREE.Matrix4().compose(v.set(-0.55, 1.12, 0.05), q.setFromEuler(e.set(0.42, 0.3, 0.3)), s.set(1, 1, 1));
  const fall = {
    on: false,
    t0: 0,
    land: 0,
    from: new THREE.Vector3(),
    turn: new THREE.Euler(),
    vel: new THREE.Vector3(),
    spin: new THREE.Vector3(),
  };

  // The bomb, seated on the throne.
  const bomb = new THREE.Group();
  const olive = new THREE.MeshLambertMaterial({ color: 0x4a4f36 });
  const blackMat = new THREE.MeshLambertMaterial({ color: 0x15161a });
  const tapeMat = new THREE.MeshLambertMaterial({ color: 0x6d6d66 });
  const body = new THREE.Mesh(new THREE.BoxGeometry(3.4, 0.9, 2.2), olive);
  body.position.y = 0.45;
  bomb.add(body);
  const panel = new THREE.Mesh(new THREE.PlaneGeometry(2.0, 1.25), new THREE.MeshLambertMaterial({ map: bombPanel(), emissive: 0x111111 }));
  panel.rotation.x = -Math.PI / 2;
  panel.position.set(-0.55, 0.91, 0.35);
  bomb.add(panel);
  const stickGeo = new THREE.CylinderGeometry(0.3, 0.3, 3.2, 16);
  stickGeo.rotateZ(Math.PI / 2);
  const stickMat = new THREE.MeshLambertMaterial({ color: 0x8a6a3a });
  for (let i = 0; i < 3; i++) {
    const st = new THREE.Mesh(stickGeo, stickMat);
    st.position.set(0, 1.2 + (i === 1 ? 0.45 : 0), -0.75 + i * 0.36 - (i === 1 ? 0.18 : 0));
    bomb.add(st);
  }
  for (const x of [-1.1, 1.1]) {
    const strap = new THREE.Mesh(new THREE.BoxGeometry(0.35, 1.05, 1.4), tapeMat);
    strap.position.set(x, 1.25, -0.55);
    bomb.add(strap);
  }
  const wireColors = [0xd23a2a, 0x2a5ad2, 0xe0c030, 0x22aa44];
  wireColors.forEach((col, i) => {
    const curve = new THREE.CatmullRomCurve3([
      new THREE.Vector3(0.5 + i * 0.12, 0.95, 0.6),
      new THREE.Vector3(0.9 + i * 0.1, 1.6 + i * 0.1, 0.4),
      new THREE.Vector3(1.3 - i * 0.2, 1.7, -0.2),
      new THREE.Vector3(1.4 - i * 0.6, 1.5, -0.6),
    ]);
    const wire = new THREE.Mesh(new THREE.TubeGeometry(curve, 24, 0.045, 6), new THREE.MeshLambertMaterial({ color: col, emissive: col, emissiveIntensity: 0.15 }));
    bomb.add(wire);
  });
  const antenna = new THREE.Mesh(new THREE.CylinderGeometry(0.03, 0.03, 1.4, 6), blackMat);
  antenna.position.set(1.45, 1.6, 0.8);
  bomb.add(antenna);
  const ledMat = new THREE.MeshBasicMaterial({ color: new THREE.Color(2.9, 0.04, 0.03) });
  const led = new THREE.Mesh(new THREE.SphereGeometry(0.11, 12, 8), ledMat);
  led.position.set(0.9, 1.0, 0.75);
  bomb.add(led);
  const ledGlowMat = new THREE.SpriteMaterial({ map: glow(), color: 0xff2a1a, blending: THREE.AdditiveBlending, depthWrite: false, fog: false });
  const ledGlow = new THREE.Sprite(ledGlowMat);
  ledGlow.scale.setScalar(2.2);
  ledGlow.position.copy(led.position);
  bomb.add(ledGlow);
  const ledLight = new THREE.PointLight(0xff2a1a, 0, 14, 1.5);
  ledLight.position.copy(led.position).add(new THREE.Vector3(0, 0.4, 0.3));
  bomb.add(ledLight);
  bomb.position.set(0, top, 1.6);
  bomb.rotation.set(0.5, 0.1, 0);
  bomb.scale.setScalar(1.7);
  group.add(bomb);

  // The voxel word.
  const word = new THREE.Group();
  word.position.set(0, 0.25, 8.2);
  word.rotation.x = -0.12;
  group.add(word);
  const wordUniforms = { ...fogUniforms(), uTime: { value: 0 }, uGlow: { value: 0 } };
  const wordMat = new THREE.ShaderMaterial({ vertexShader: WORD_VERT, fragmentShader: WORD_FRAG, uniforms: wordUniforms, fog: true });
  // Treat the sign as one piece of cover, including the gaps between letters.
  // Raycasting thousands of voxels for each sight check is expensive.
  const sign = new THREE.Mesh(box, bodyMat);
  sign.visible = false;
  word.add(sign);
  let wordMesh: THREE.InstancedMesh | null = null;
  const buildWord = () => {
    if (wordMesh) {
      word.remove(wordMesh);
      wordMesh.geometry.dispose();
      wordMesh.dispose();
    }
    const mask = wordMask("ACCURATE", 30);
    // Pack adjacent cells into rectangular prisms. The shader draws the grid and
    // sweeps across the original columns, including at the joins between runs.
    const runs: { x: number; y: number; w: number; h: number }[] = [];
    const previous = new Map<number, typeof runs[number]>();
    for (let y = 0; y < mask.h; y++) {
      for (let x = 0; x < mask.w;) {
        if (!mask.on(x, y)) {
          x++;
          continue;
        }
        const start = x;
        while (x < mask.w && mask.on(x, y)) x++;
        const w = x - start;
        const above = previous.get(start);
        if (above && above.y + above.h === y && above.w === w) above.h++;
        else {
          const run = { x: start, y, w, h: 1 };
          runs.push(run);
          previous.set(start, run);
        }
      }
    }
    const VS = 0.115;
    const geo = new THREE.BoxGeometry(1, 1, 0.7);
    const cells = new Float32Array(runs.length * 3);
    const mesh = new THREE.InstancedMesh(geo, wordMat, runs.length);
    runs.forEach(({ x, y, w, h }, i) => {
      const cx = x + (w - 1) / 2 - mask.w / 2;
      const cy = mask.h - y - (h - 1) / 2;
      mesh.setMatrixAt(i, mat(cx * VS, cy * VS, 0, 0, 0, 0, (w + 0.02) * VS, (h + 0.02) * VS, 1));
      cells.set([w, h, x], 3 * i);
    });
    geo.setAttribute("aCells", new THREE.InstancedBufferAttribute(cells, 3));
    mesh.computeBoundingBox();
    mesh.boundingBox!.getCenter(sign.position);
    mesh.boundingBox!.getSize(sign.scale);
    word.add(mesh);
    wordMesh = mesh;
  };
  buildWord();
  // Floor glow under the word.
  const wordGlow = new THREE.Mesh(
    new THREE.PlaneGeometry(26, 7),
    new THREE.MeshBasicMaterial({ map: glow(), color: new THREE.Color(0.3, 1.0, 0.15), blending: THREE.AdditiveBlending, transparent: true, depthWrite: false, opacity: 0 }),
  );
  wordGlow.rotation.x = -Math.PI / 2;
  wordGlow.position.set(0, 0.05, 8.6);
  group.add(wordGlow);

  const ledWorld = new THREE.Vector3();
  group.updateMatrixWorld(true);
  led.getWorldPosition(ledWorld);

  // Green glow from the screens onto the crates and the bomb.
  const screenLight = new THREE.PointLight(0x58ff7a, 0, 40, 1.3);
  screenLight.position.set(0, CR, 12);
  group.add(screenLight);

  // Shot monitors rock back on their bottom edge and settle, leaning.
  type Knock = { index: number; base: THREE.Matrix4; t0: number; lean: number; twist: number };
  const knocks: Knock[] = [];
  const bases = new Map<number, THREE.Matrix4>();
  const leanOf = new Map<number, number>();
  const km = new THREE.Matrix4();
  const kr = new THREE.Matrix4();
  const kt = new THREE.Matrix4();
  const nm = new THREE.Matrix3();
  let clock = 0;
  let bootAt = -1;
  let data: { index: number; tile: number; until: number } | null = null;

  // Keep the walkable space and spawn clearance aligned with rotated crates and low CRTs.
  const footprint = (b: THREE.Box3): Rect => ({ x0: b.min.x, x1: b.max.x, z0: b.min.z, z1: b.max.z });
  box.computeBoundingBox();
  bodyGeo.computeBoundingBox();
  const rects = [...wood, ...metal].map((m) => footprint(box.boundingBox!.clone().applyMatrix4(m)));
  for (const { m } of mons) {
    const bounds = bodyGeo.boundingBox!.clone().applyMatrix4(m);
    if (bounds.min.y < 2.85) rects.push(footprint(bounds));
  }
  const monitors = [screens, bodies, copeBody];

  return {
    group,
    led: ledWorld,
    solids: [woodMesh, metalMesh, sign],
    monitors,
    footprints() {
      return [...rects, footprint(new THREE.Box3().setFromObject(sign))];
    },
    hitTest(raycaster) {
      const hit = raycaster.intersectObjects(monitors, false)[0];
      const index = hit?.object === copeBody ? cope : hit?.instanceId;
      if (!hit || index === undefined) return null;
      const normal = new THREE.Vector3(0, 0, 1);
      if (hit.face) {
        if (hit.object === copeBody) km.copy(copeBody.matrixWorld);
        else (hit.object as THREE.InstancedMesh).getMatrixAt(index, km).premultiply(hit.object.matrixWorld);
        normal.copy(hit.face.normal).applyMatrix3(nm.getNormalMatrix(km)).normalize();
      }
      const onScreen = hit.object === screens && hit.uv;
      return {
        index,
        point: hit.point.clone(),
        normal,
        uv: onScreen ? hit.uv!.clone() : new THREE.Vector2(0.5 + (Math.random() - 0.5) * 0.3, 0.5 + (Math.random() - 0.5) * 0.3),
      };
    },
    breakMonitor(hit, time) {
      const i = hit.index;
      // The "?" answers the first time.
      const asked = tileArr[i] === TILE_QUESTION;
      if (asked) {
        tileArr[i] = TILE_ANSWER;
        tileAttr.needsUpdate = true;
      }
      if (i === cope && !fall.on) {
        fall.on = true;
        fall.t0 = clock;
        beret.matrix.decompose(beret.position, beret.quaternion, beret.scale);
        beret.matrixAutoUpdate = true;
        fall.from.copy(beret.position);
        fall.turn.copy(beret.rotation);
        fall.vel.set((Math.random() - 0.5) * 3, 4, 5);
        fall.spin.set(3 + Math.random() * 3, (Math.random() - 0.5) * 6, (Math.random() - 0.5) * 4);
        // When it reaches the ground, under a gravity of 20.
        fall.land = (fall.vel.y + Math.sqrt(fall.vel.y * fall.vel.y + 40 * Math.max(0, fall.from.y - 0.25))) / 20;
      }
      const fresh = !asked && breakArr[i * 3] < 0;
      if (fresh) {
        breakArr[i * 3] = time;
        breakArr[i * 3 + 1] = hit.uv.x;
        breakArr[i * 3 + 2] = hit.uv.y;
        breakAttr.needsUpdate = true;
      }
      if (!bases.has(i)) bases.set(i, mons[i].m.clone());
      // Each hit leans it further back, up to a point.
      const lean = Math.min(0.55, (leanOf.get(i) ?? 0) + (fresh ? 0.22 : 0.09) + Math.random() * 0.06);
      leanOf.set(i, lean);
      for (let k = knocks.length - 1; k >= 0; k--) if (knocks[k].index === i) knocks.splice(k, 1);
      knocks.push({ index: i, base: bases.get(i)!, t0: clock, lean, twist: (Math.random() - 0.5) * 0.25 });
      const screen = asked ? "question" : i === sheet && fresh ? "sheet" : i === cope && fresh ? "cope" : null;
      return { fresh, screen };
    },
    dataIsSexy() {
      const spot = spots.find(({ i }) => breakArr[i * 3] < 0);
      if (!spot) return false;
      if (data) tileArr[data.index] = data.tile;
      data = { index: spot.i, tile: tileArr[spot.i], until: clock + 5 };
      tileArr[spot.i] = TILE_DATA;
      tileAttr.needsUpdate = true;
      return true;
    },

    refresh() {
      paintMonitorAtlas(atlas.image as HTMLCanvasElement);
      atlas.needsUpdate = true;
      buildWord();
    },
    update(f: Frame) {
      clock = f.realTime;
      if (data && clock > data.until) {
        tileArr[data.index] = data.tile;
        tileAttr.needsUpdate = true;
        data = null;
      }
      screens.getMatrixAt(cope, km);
      copeBody.matrix.copy(km);
      if (!fall.on) {
        beret.matrix.multiplyMatrices(km, beretOn);
      } else {
        // Tumbling to the ground, where it stays. Solved for the time since the shot, so any frame rate lands it the
        // same way.
        const t = Math.min(Math.max(0, clock - fall.t0), fall.land);
        beret.position.copy(fall.from).addScaledVector(fall.vel, t);
        beret.position.y -= 10 * t * t;
        const tr = fall.turn;
        if (t < fall.land) beret.rotation.set(tr.x + fall.spin.x * t, tr.y + fall.spin.y * t, tr.z + fall.spin.z * t);
        else beret.rotation.set(0, tr.y + fall.spin.y * t, 0);
      }
      if (f.reveal < 0.01) bootAt = -1;
      else if (bootAt < 0) bootAt = clock;
      for (let k = knocks.length - 1; k >= 0; k--) {
        const kn = knocks[k];
        const t = Math.min(1, (clock - kn.t0) / 0.6);
        // A kick past the final lean, then a damped wobble back to it.
        const a = kn.lean * (1 - Math.exp(-t * 9) * Math.cos(t * 16));
        kt.makeTranslation(0, -1.0, 0);
        kr.makeRotationX(-a).multiply(kt);
        kt.makeTranslation(0, 1.0, -a * 0.6);
        km.copy(kn.base).multiply(kt).multiply(kr);
        kr.makeRotationY(kn.twist * Math.min(1, t * 3));
        km.multiply(kr);
        if (kn.index !== cope) bodies.setMatrixAt(kn.index, km);
        screens.setMatrixAt(kn.index, km);
        bodies.instanceMatrix.needsUpdate = true;
        screens.instanceMatrix.needsUpdate = true;
        if (t >= 1) knocks.splice(k, 1);
      }
      const u = screenMat.uniforms;
      u.uTime.value = f.time;
      u.uPower.value = f.power;
      u.uStatic.value = f.staticAmt;
      u.uReveal.value = f.reveal;
      u.uBoot.value = bootAt < 0 ? -1 : clock - bootAt;
      u.uBright.value = 0.55 + 0.45 * f.reveal;
      copeMat.emissiveIntensity = f.reveal;
      // Save the verdict for the reveal, clear of the lower menu cards.
      word.visible = wordGlow.visible = f.landing < 0.999;
      word.scale.setScalar(1 - f.landing);
      wordUniforms.uTime.value = f.time;
      wordUniforms.uGlow.value = f.reveal * 0.85;
      (wordGlow.material as THREE.MeshBasicMaterial).opacity = f.reveal * 0.55 * (1 - f.landing);
      screenLight.intensity = f.power * (6 + 30 * f.reveal);
      // The LED: a short blink each second, a gentle pulse for reduced motion.
      const phase = (f.realTime % 1.0) / 1.0;
      const on = f.reduced ? 0.5 + 0.5 * Math.sin(f.realTime * 2.4) : phase < 0.14 ? 1 : 0.04;
      // Red even when lit: a brighter core tone-maps to a white bead.
      ledMat.color.setRGB(2.6 * on + 0.3, 0.04 * on, 0.03 * on);
      ledGlowMat.opacity = on;
      ledGlow.scale.setScalar(2.2 + on * (1.4 - f.reveal * 0.6));
      ledLight.intensity = on * 25;
    },
  };
}
