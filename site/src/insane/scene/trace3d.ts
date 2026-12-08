// KSCERATO's real speed trace as a glowing ribbon (x = tick, y = speed), the limit line, and the crosshair.
import * as THREE from "three";
import { FIRST, LIMIT, MAX_SPEED, SPEED } from "../../lib/trace";
import { OK } from "../contract";
import { FOG_ADDITIVE, fogUniforms } from "./shared";
import { glow, label } from "./textures";

export const TRACE_W = 26;
export const TRACE_H = 10;
const N = SPEED.length;
export const SHOT_INDEX = -FIRST;
export const tickX = (i: number) => -TRACE_W / 2 + (i / (N - 1)) * TRACE_W;
export const speedY = (s: number) => (s / MAX_SPEED) * TRACE_H;

/** Coverage of a line of half width `hw` at distance `d`, `px` being one pixel. Lines under a pixel stay one
 * pixel wide and get dimmer instead, so they neither break up nor shimmer. */
const COVER = /* glsl */ `
float cover(float d, float hw, float px) {
  float w = max(hw, 0.6 * px);
  return clamp((w - d) / px + 0.5, 0.0, 1.0) * hw / w;
}
`;

/** Fades a colour into the fog by its alpha: right for additive and normal blending alike. */
const FOG_ALPHA = /* glsl */ `
#ifdef USE_FOG
#ifdef FOG_EXP2
  gl_FragColor.a *= exp(-fogDensity * fogDensity * vFogDepth * vFogDepth);
#endif
#endif
`;

// With BILLBOARD the shape faces the camera square and upright, like a HUD element, turned by uRoll.
const SHAPE_VERT = /* glsl */ `
attribute vec4 aShape;
uniform float uRoll;
varying vec4 vShape;
#include <fog_pars_vertex>
void main() {
  vShape = aShape;
#ifdef BILLBOARD
  float c = cos(uRoll);
  float s = sin(uRoll);
  vec4 mvPosition = modelViewMatrix * vec4(0.0, 0.0, position.z, 1.0);
  mvPosition.xy += mat2(c, s, -s, c) * position.xy * length(modelMatrix[0].xyz);
#else
  vec4 mvPosition = modelViewMatrix * vec4(position, 1.0);
#endif
  gl_Position = projectionMatrix * mvPosition;
  #include <fog_vertex>
}
`;

// aShape: (x, y) in the shape's own frame; a box has its half size in (z, w), a ring its radius in z and minus its
// half width in w. With OUTLINE, the box's edge is drawn as a line of half width uLine. With GLOW, a box is a
// vertical line like the trace: a core of half width z, a soft glow uLine to each side, and ends that fade out.
const SHAPE_FRAG = /* glsl */ `
uniform vec3 diffuse;
uniform float opacity;
uniform float uLine;
varying vec4 vShape;
#include <fog_pars_fragment>
${COVER}
void main() {
  vec2 p = vShape.xy;
  vec2 fw = max(fwidth(p), vec2(1e-6));
  float px = length(fw) * 0.7071;
  float a;
#if defined(OUTLINE)
  vec2 q = abs(p) - vShape.zw;
  float sd = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
  a = cover(abs(sd), uLine, px);
#elif defined(GLOW)
  float k = max(0.0, 1.0 - max(abs(p.x) - vShape.z, 0.0) / uLine);
  a = (cover(abs(p.x), vShape.z, fw.x) + 0.075 * k * k) * (1.0 - smoothstep(vShape.w - 1.0, vShape.w, abs(p.y)));
#else
  if (vShape.w < 0.0) a = cover(abs(length(p) - vShape.z), -vShape.w, px);
  else a = cover(abs(p.x), vShape.z, fw.x) * cover(abs(p.y), vShape.w, fw.y);
#endif
  if (a < 0.002) discard;
  gl_FragColor = vec4(diffuse, a * opacity);
  #include <tonemapping_fragment>
  #include <colorspace_fragment>
  ${FOG_ALPHA}
}
`;

/** A box: centre, half size, rotation. */
export type Box = [cx: number, cy: number, hx: number, hy: number, rot?: number];

/** Quads for boxes and rings, each with `margin` of room around it for the edge's anti-aliasing. */
export function shapeGeometry(boxes: Box[], rings: [r: number, hw: number][] = [], margin = 0.1): THREE.BufferGeometry {
  const pos: number[] = [];
  const shape: number[] = [];
  const index: number[] = [];
  const quad = (pts: [number, number, number, number][]) => {
    const k = pos.length / 3;
    for (const [x, y, sx, sy] of pts) {
      pos.push(x, y, 0);
      shape.push(sx, sy, 0, 0);
    }
    index.push(k, k + 1, k + 2, k, k + 2, k + 3);
  };
  for (const [cx, cy, hx, hy, rot = 0] of boxes) {
    const c = Math.cos(rot);
    const s = Math.sin(rot);
    const k = shape.length;
    const ex = hx + margin;
    const ey = hy + margin;
    quad(
      ([[-ex, -ey], [ex, -ey], [ex, ey], [-ex, ey]] as const).map(([x, y]) => [cx + x * c - y * s, cy + x * s + y * c, x, y]),
    );
    for (let i = k; i < shape.length; i += 4) {
      shape[i + 2] = hx;
      shape[i + 3] = hy;
    }
  }
  for (const [r, hw] of rings) {
    const seg = 160;
    const r0 = r - hw - margin;
    const r1 = r + hw + margin;
    for (let i = 0; i < seg; i++) {
      const a0 = (i / seg) * Math.PI * 2;
      const a1 = ((i + 1) / seg) * Math.PI * 2;
      // The outer edge sits on the circle's tangents, so the quads cover the whole ring.
      const o = r1 / Math.cos(Math.PI / seg);
      const k = shape.length;
      quad([
        [Math.cos(a0) * r0, Math.sin(a0) * r0, Math.cos(a0) * r0, Math.sin(a0) * r0],
        [Math.cos(a0) * o, Math.sin(a0) * o, Math.cos(a0) * o, Math.sin(a0) * o],
        [Math.cos(a1) * o, Math.sin(a1) * o, Math.cos(a1) * o, Math.sin(a1) * o],
        [Math.cos(a1) * r0, Math.sin(a1) * r0, Math.cos(a1) * r0, Math.sin(a1) * r0],
      ]);
      for (let j = k; j < shape.length; j += 4) {
        shape[j + 2] = r;
        shape[j + 3] = -hw;
      }
    }
  }
  const g = new THREE.BufferGeometry();
  g.setAttribute("position", new THREE.Float32BufferAttribute(pos, 3));
  g.setAttribute("aShape", new THREE.Float32BufferAttribute(shape, 4));
  g.setIndex(index);
  return g;
}

/** Anti-aliased flat shapes (see shapeGeometry), drawn in one colour. */
export function shapeMaterial(o: {
  color: THREE.Color;
  opacity?: number;
  additive?: boolean;
  outline?: number;
  glow?: number;
  billboard?: boolean;
}): THREE.ShaderMaterial {
  const defines: Record<string, string> = {};
  if (o.outline !== undefined) defines.OUTLINE = "";
  else if (o.glow !== undefined) defines.GLOW = "";
  if (o.billboard) defines.BILLBOARD = "";
  return new THREE.ShaderMaterial({
    vertexShader: SHAPE_VERT,
    fragmentShader: SHAPE_FRAG,
    uniforms: {
      ...fogUniforms(),
      diffuse: { value: o.color },
      opacity: { value: o.opacity ?? 1 },
      uLine: { value: o.outline ?? o.glow ?? 0 },
      uRoll: { value: 0 },
    },
    defines,
    blending: o.additive ? THREE.AdditiveBlending : THREE.NormalBlending,
    transparent: true,
    depthWrite: false,
    side: THREE.DoubleSide,
    fog: true,
  });
}

// The ribbon is drawn from its distance to the polyline of the real samples, so joins are round, the edge is
// anti-aliased, and the glow never folds over itself at a sharp turn.
const RIBBON_VERT = /* glsl */ `
varying vec2 vPos;
#include <fog_pars_vertex>
void main() {
  vPos = position.xy;
  vec4 mvPosition = modelViewMatrix * vec4(position, 1.0);
  gl_Position = projectionMatrix * mvPosition;
  #include <fog_vertex>
}
`;

const RIBBON_FRAG = /* glsl */ `
uniform float uHead, uGreen, uLimit, uMax, uAlpha, uGain, uCore, uGlow;
uniform float uX0, uDX, uKY;
uniform vec4 uSpeed[${Math.ceil(N / 4)}];
varying vec2 vPos;
#include <fog_pars_fragment>
${COVER}
float spd(int i) { return uSpeed[i >> 2][i & 3]; }
vec2 at(int i) { return vec2(uX0 + float(i) * uDX, spd(i) * uKY); }
void main() {
  if (uHead <= 0.0) discard;
  float px = length(fwidth(vPos)) * 0.7071;
  float reach = max(uCore, uGlow) + px;
  int lo = max(0, int(floor((vPos.x - uX0 - reach) / uDX)));
  int hi = min(int(ceil(uHead)), int(ceil((vPos.x - uX0 + reach) / uDX)));
  hi = min(hi, ${N - 1});
  float d = 1e9;
  float idx = 0.0;
  for (int k = 0; k < 16; k++) {
    int i = lo + k;
    if (i >= hi) break;
    float end = min(float(i + 1), uHead) - float(i);
    vec2 a = at(i);
    vec2 ab = (at(i + 1) - a) * end;
    float h = clamp(dot(vPos - a, ab) / max(dot(ab, ab), 1e-8), 0.0, 1.0);
    float di = length(vPos - a - ab * h);
    if (di < d) {
      d = di;
      idx = float(i) + h * end;
    }
  }
  if (d > reach) discard;
  int i0 = int(floor(idx));
  float speed = mix(spd(i0), spd(min(i0 + 1, ${N - 1})), idx - float(i0));
  float over = smoothstep(uLimit - 0.5, uLimit + 0.5, speed);
  vec3 amber = vec3(1.0, 0.5, 0.06);
  vec3 red = vec3(1.0, 0.1, 0.05);
  vec3 green = vec3(0.42, 1.0, 0.18);
  vec3 hot = mix(amber, red, smoothstep(uLimit + 40.0, uMax, speed));
  vec3 col = mix(green, hot, over * (1.0 - uGreen));
  float head = exp(-(uHead - idx) * 0.35);
  // Core: solid to about half its width, then soft; never under a pixel.
  float w = max(uCore, 0.75 * px);
  float core = (1.0 - smoothstep(w * 0.55 - 0.5 * px, w + 0.5 * px, d)) * uCore / w;
  float k = uGlow > 0.0 ? max(0.0, 1.0 - d / uGlow) : 0.0;
  vec3 rgb = col * (core * (1.3 + head * 2.0) + k * k * 0.14 * (0.7 + head));
  gl_FragColor = vec4(rgb * uAlpha * uGain, 1.0);
  ${FOG_ADDITIVE}
}
`;

const FILL_VERT = /* glsl */ `
attribute float aIdx;
attribute float aSpeed;
varying float vIdx;
varying float vSpeed;
varying float vSide;
varying float vY;
#include <fog_pars_vertex>
void main() {
  vIdx = aIdx;
  vSpeed = aSpeed;
  vSide = position.y > 0.0 ? 1.0 : 0.0;
  vY = position.y;
  vec4 mvPosition = modelViewMatrix * vec4(position, 1.0);
  gl_Position = projectionMatrix * mvPosition;
  #include <fog_vertex>
}
`;

// The fill under the curve, in the trace's colour, fading out toward the baseline.
const FILL_FRAG = /* glsl */ `
uniform float uHead, uGreen, uLimit, uMax, uAlpha;
varying float vIdx;
varying float vSpeed;
varying float vSide;
varying float vY;
#include <fog_pars_fragment>
void main() {
  if (vIdx > uHead) discard;
  float over = smoothstep(uLimit - 0.5, uLimit + 0.5, vSpeed);
  vec3 amber = vec3(1.0, 0.5, 0.06);
  vec3 red = vec3(1.0, 0.1, 0.05);
  vec3 green = vec3(0.42, 1.0, 0.18);
  vec3 hot = mix(amber, red, smoothstep(uLimit + 40.0, uMax, vSpeed));
  vec3 col = mix(green, hot, over * (1.0 - uGreen));
  float head = exp(-(uHead - vIdx) * 0.35);
  // Soft at the start, behind the head and toward the baseline, so it never reads as a box.
  float edge = smoothstep(0.0, 6.0, vIdx) * smoothstep(0.0, 8.0, uHead - vIdx) * smoothstep(0.0, 3.0, vY);
  float a = (0.015 + 0.07 * vSide * vSide) * edge;
  gl_FragColor = vec4(col * a * (1.0 + head) * uAlpha, 1.0);
  ${FOG_ADDITIVE}
}
`;

export interface Trace3D {
  group: THREE.Group;
  cross: THREE.Group;
  /** Head of the drawn trace, an index into SPEED (fractional). */
  head: number;
  /** `layout`: 0 in the intro, 1 in the reveal sky. */
  update(o: { green: number; alpha: number; shot: number; crossShow: number; crossSpin: number; layout: number }): void;
  /** Local position of the trace at a fractional index. */
  pointAt(idx: number, out: THREE.Vector3): THREE.Vector3;
  refresh(): void;
}

/** A strip around the trace, tall enough to hold everything within `reach` of the curve. Columns share their
 * vertices, so there are no cracks between them. */
function envelope(reach: number) {
  const pos: number[] = [];
  const index: number[] = [];
  const span = Math.ceil(reach / (TRACE_W / (N - 1))) + 2;
  for (let i = 0; i < N; i++) {
    let lo = Infinity;
    let hi = -Infinity;
    for (let j = Math.max(0, i - span); j <= Math.min(N - 1, i + span); j++) {
      lo = Math.min(lo, speedY(SPEED[j]));
      hi = Math.max(hi, speedY(SPEED[j]));
    }
    const x = tickX(i) + (i === 0 ? -reach : i === N - 1 ? reach : 0);
    pos.push(x, lo - reach, 0, x, hi + reach, 0);
    if (i > 0) {
      const k = i * 2;
      index.push(k - 2, k, k + 1, k - 2, k + 1, k - 1);
    }
  }
  const g = new THREE.BufferGeometry();
  g.setAttribute("position", new THREE.Float32BufferAttribute(pos, 3));
  g.setIndex(index);
  return g;
}

/** The area under the curve, from the baseline up. */
function fillStrip() {
  const pos: number[] = [];
  const idx: number[] = [];
  const spd: number[] = [];
  const index: number[] = [];
  for (let i = 0; i < N; i++) {
    pos.push(tickX(i), 0, 0, tickX(i), speedY(SPEED[i]), 0);
    idx.push(i, i);
    spd.push(SPEED[i], SPEED[i]);
    if (i > 0) {
      const k = i * 2;
      index.push(k - 2, k - 1, k, k - 1, k + 1, k);
    }
  }
  const g = new THREE.BufferGeometry();
  g.setAttribute("position", new THREE.Float32BufferAttribute(pos, 3));
  g.setAttribute("aIdx", new THREE.Float32BufferAttribute(idx, 1));
  g.setAttribute("aSpeed", new THREE.Float32BufferAttribute(spd, 1));
  g.setIndex(index);
  return g;
}

export function createTrace3D(): Trace3D {
  const group = new THREE.Group();
  const speeds: THREE.Vector4[] = [];
  for (let i = 0; i < N; i += 4) speeds.push(new THREE.Vector4(SPEED[i], SPEED[i + 1] ?? 0, SPEED[i + 2] ?? 0, SPEED[i + 3] ?? 0));
  const shared = {
    uHead: { value: 0 },
    uGreen: { value: 0 },
    uLimit: { value: LIMIT },
    uMax: { value: MAX_SPEED },
    uAlpha: { value: 1 },
    uX0: { value: tickX(0) },
    uDX: { value: TRACE_W / (N - 1) },
    uKY: { value: TRACE_H / MAX_SPEED },
    uSpeed: { value: speeds },
  };
  const ribbon = (core: number, glowW: number, gain: number, z: number) => {
    const mat = new THREE.ShaderMaterial({
      vertexShader: RIBBON_VERT,
      fragmentShader: RIBBON_FRAG,
      uniforms: { ...fogUniforms(), ...shared, uCore: { value: core }, uGlow: { value: glowW }, uGain: { value: gain } },
      blending: THREE.AdditiveBlending,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      fog: true,
    });
    // Room for a few pixels of edge at the smallest size the trace is seen at.
    const m = new THREE.Mesh(envelope(Math.max(core, glowW) + 0.15), mat);
    m.position.z = z;
    m.frustumCulled = false;
    group.add(m);
    return m;
  };
  const fill = new THREE.Mesh(
    fillStrip(),
    new THREE.ShaderMaterial({
      vertexShader: FILL_VERT,
      fragmentShader: FILL_FRAG,
      uniforms: { ...fogUniforms(), uHead: shared.uHead, uGreen: shared.uGreen, uAlpha: shared.uAlpha, uLimit: shared.uLimit, uMax: shared.uMax },
      blending: THREE.AdditiveBlending,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      fog: true,
    }),
  );
  fill.position.z = -0.02;
  fill.frustumCulled = false;
  group.add(fill);
  // The line and its glow.
  ribbon(0.1, 0.8, 1, 0.02);

  const glowTex = glow();
  // The limit: a bright line and a faint gridded plane receding behind it, fading out toward its edges.
  const limitY = speedY(LIMIT);
  const limitMat = shapeMaterial({ color: new THREE.Color(0.42, 1.15, 0.2), additive: true });
  const limitLine = new THREE.Mesh(shapeGeometry([[0, 0, TRACE_W / 2 + 1, 0.03]], [], 0.15), limitMat);
  limitLine.position.set(0, limitY, 0.05);
  group.add(limitLine);
  const planeMat = new THREE.ShaderMaterial({
    vertexShader: /* glsl */ `
      varying vec2 vGrid;
      #include <fog_pars_vertex>
      void main() {
        vGrid = uv * 14.0;
        vec4 mvPosition = modelViewMatrix * vec4(position, 1.0);
        gl_Position = projectionMatrix * mvPosition;
        #include <fog_vertex>
      }
    `,
    // A 14 x 14 grid of one-pixel lines; where lines get denser than a few pixels apart they fade to their average,
    // so the far edge doesn't break into moire.
    fragmentShader: /* glsl */ `
      uniform vec3 uFill, uLine;
      uniform float uFillA, uLineA, uAlpha;
      varying vec2 vGrid;
      #include <fog_pars_fragment>
      void main() {
        vec2 fw = max(fwidth(vGrid), vec2(1e-5));
        vec2 dist = abs(fract(vGrid + 0.5) - 0.5) / fw;
        vec2 line = clamp(1.0 - dist, 0.0, 1.0);
        vec2 far = smoothstep(0.12, 0.4, fw);
        line = mix(line, min(fw, vec2(1.0)), far);
        float g = max(line.x, line.y) * uLineA;
        // One colour and alpha that add up to the fill plus the lines.
        float a = uFillA + g;
        vec2 uv = vGrid / 14.0;
        float edge = smoothstep(0.0, 0.12, min(uv.x, 1.0 - uv.x)) * smoothstep(0.0, 0.03, uv.y)
          * (1.0 - smoothstep(0.25, 1.0, uv.y));
        gl_FragColor = vec4((uFill * uFillA + uLine * g) / a, a * edge * uAlpha);
        #include <tonemapping_fragment>
        #include <colorspace_fragment>
        ${FOG_ALPHA}
      }
    `,
    uniforms: {
      ...fogUniforms(),
      uFill: { value: new THREE.Color(0.25, 0.9, 0.12) },
      uFillA: { value: 0.1 },
      uLine: { value: new THREE.Color(0x3f8f2a) },
      uLineA: { value: 0.25 },
      uAlpha: { value: 1 },
    },
    blending: THREE.AdditiveBlending,
    transparent: true,
    depthWrite: false,
    side: THREE.DoubleSide,
    fog: true,
  });
  const plane = new THREE.Mesh(new THREE.PlaneGeometry(TRACE_W + 2, 8), planeMat);
  plane.rotation.x = -Math.PI / 2;
  plane.position.set(0, limitY, -3.9);
  group.add(plane);
  let limitTex = label(`limit ${Math.round(LIMIT)} u/s`);
  // Under the bloom threshold, so the text stays sharp.
  const limitLabelMat = new THREE.MeshBasicMaterial({ alphaMap: limitTex, transparent: true, depthWrite: false, color: new THREE.Color(OK) });
  const limitLabel = new THREE.Mesh(new THREE.PlaneGeometry(4, 0.75), limitLabelMat);
  const LABEL_X = -TRACE_W / 2 + 2.0;
  // In the sky: the text left of the crown, clear of the cards and inside a phone's view.
  const LABEL_SKY_X = -6.2;
  limitLabel.position.set(LABEL_X, limitY + 0.55, 0.05);
  group.add(limitLabel);

  // Shot marker at tick 0.
  const shotMat = shapeMaterial({ color: new THREE.Color(0.55, 1.3, 0.23), additive: true, opacity: 0, glow: 0.8 });
  // It rises from the bottom at full brightness, so it glows like the trace while it draws in.
  const shotLine = new THREE.Mesh(shapeGeometry([[0, (TRACE_H + 1) / 2, 0.06, (TRACE_H + 1) / 2]], [], 0.95), shotMat);
  shotLine.position.set(tickX(SHOT_INDEX), -0.5, 0.06);
  group.add(shotLine);

  // The head: a bright dot riding the trace.
  const headMat = new THREE.SpriteMaterial({ map: glowTex, color: 0xffffff, blending: THREE.AdditiveBlending, depthWrite: false });
  const headDot = new THREE.Sprite(headMat);
  headDot.scale.setScalar(1.6);
  group.add(headDot);

  // Crosshair: four bars and a gap, CS style, with a black outline; a ring with ticks around it.
  const cross = new THREE.Group();
  const GAP = 0.9;
  const LEN = 2.1;
  const TH = 0.22;
  const bars: Box[] = [
    [0, GAP + LEN / 2, TH / 2, LEN / 2],
    [0, -GAP - LEN / 2, TH / 2, LEN / 2],
    [GAP + LEN / 2, 0, LEN / 2, TH / 2],
    [-GAP - LEN / 2, 0, LEN / 2, TH / 2],
  ];
  // Billboards: seen from below over the crown, a flat reticle would lean and shear.
  const crossMat = shapeMaterial({ color: new THREE.Color(0.5, 1.4, 0.22), additive: true, billboard: true });
  const outlineMat = shapeMaterial({ color: new THREE.Color(0, 0, 0), opacity: 0.6, billboard: true });
  const outline = new THREE.Mesh(shapeGeometry(bars.map(([x, y, hx, hy]) => [x, y, hx + 0.06, hy + 0.06] as Box), [], 0.12), outlineMat);
  outline.position.z = -0.01;
  cross.add(outline);
  cross.add(new THREE.Mesh(shapeGeometry(bars, [], 0.12), crossMat));
  const ticks: Box[] = [];
  for (let i = 0; i < 36; i++) {
    const a = (i / 36) * Math.PI * 2;
    ticks.push([Math.cos(a) * 4.05, Math.sin(a) * 4.05, 0.025, i % 9 === 0 ? 0.3 : 0.125, a - Math.PI / 2]);
  }
  const ring = new THREE.Mesh(
    shapeGeometry(ticks, [[3.63, 0.03]], 0.12),
    shapeMaterial({ color: new THREE.Color(0.5, 1.8, 0.3), opacity: 0.5, additive: true, billboard: true }),
  );
  cross.add(ring);
  cross.visible = false;

  const tmp = new THREE.Vector3();
  const api: Trace3D = {
    group,
    cross,
    head: 0,
    pointAt(idx, out) {
      const i0 = Math.max(0, Math.min(N - 1, Math.floor(idx)));
      const i1 = Math.min(N - 1, i0 + 1);
      const f = Math.max(0, Math.min(1, idx - i0));
      return out.set(
        tickX(i0) + (tickX(i1) - tickX(i0)) * f,
        speedY(SPEED[i0] + (SPEED[i1] - SPEED[i0]) * f),
        0.08,
      );
    },
    refresh() {
      limitTex.dispose();
      limitTex = label(`limit ${Math.round(LIMIT)} u/s`);
      limitLabelMat.alphaMap = limitTex;
      limitLabelMat.needsUpdate = true;
    },
    update(o) {
      shared.uHead.value = api.head;
      shared.uGreen.value = o.green;
      shared.uAlpha.value = o.alpha;
      group.visible = o.alpha > 0.002;
      limitMat.uniforms.opacity.value = o.alpha;
      // In the reveal the plane is seen from below, across the throne: only a trace of it stays.
      planeMat.uniforms.uAlpha.value = o.alpha * (1 - 0.6 * o.layout);
      limitLabelMat.opacity = o.alpha;
      // In the sky the cards cover the trace's ends and a phone shows only its middle: the label moves in.
      limitLabel.position.x = LABEL_X + o.layout * (LABEL_SKY_X - LABEL_X);
      shotMat.uniforms.opacity.value = Math.min(1, o.shot * 3) * o.alpha;
      shotLine.scale.y = Math.max(0.001, o.shot);
      api.pointAt(api.head, tmp);
      headDot.position.copy(tmp);
      const s = SPEED[Math.min(N - 1, Math.round(api.head))];
      const hot = s >= LIMIT && o.green < 0.5;
      headMat.color.setRGB(hot ? 3 : 1.2, hot ? 1.6 : 3, hot ? 0.4 : 0.6);
      headMat.opacity = o.alpha * Math.min(1, api.head);
      cross.visible = o.crossShow > 0.002;
      const pop = o.crossShow;
      cross.scale.setScalar(Math.max(0.001, pop * (1 + (1 - pop) * 0.6)));
      crossMat.uniforms.opacity.value = pop;
      outlineMat.uniforms.opacity.value = 0.6 * pop;
      (ring.material as THREE.ShaderMaterial).uniforms.uRoll.value = o.crossSpin;
    },
  };
  return api;
}
