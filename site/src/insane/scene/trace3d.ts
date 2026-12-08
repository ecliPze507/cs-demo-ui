// KSCERATO's real speed trace as a glowing ribbon (x = tick, y = speed), the limit line, and the crosshair.
import * as THREE from "three";
import { mergeGeometries } from "three/examples/jsm/utils/BufferGeometryUtils.js";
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

const RIBBON_VERT = /* glsl */ `
attribute float aSpeed;
attribute float aIdx;
attribute float aSide;
varying float vSpeed;
varying float vIdx;
varying float vSide;
#include <fog_pars_vertex>
void main() {
  vSpeed = aSpeed;
  vIdx = aIdx;
  vSide = aSide;
  vec4 mvPosition = modelViewMatrix * vec4(position, 1.0);
  gl_Position = projectionMatrix * mvPosition;
  #include <fog_vertex>
}
`;

const RIBBON_FRAG = /* glsl */ `
uniform float uHead, uGreen, uLimit, uMax, uAlpha, uGain, uMode;
varying float vSpeed;
varying float vIdx;
varying float vSide;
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
  float a;
  if (uMode < 0.5) {
    // Core line.
    a = 1.0 - smoothstep(0.55, 1.0, abs(vSide));
    col *= 1.3 + head * 2.0;
  } else if (uMode < 1.5) {
    // Wide soft glow.
    float k = 1.0 - abs(vSide);
    a = k * k * 0.14;
    col *= 0.7 + head * 1.0;
  } else {
    // Fill under the curve: vSide is 0 at the baseline, 1 on the curve.
    a = 0.015 + 0.07 * vSide * vSide;
    col *= 1.0 + head;
  }
  gl_FragColor = vec4(col * a * uAlpha * uGain, 1.0);
  ${FOG_ADDITIVE}
}
`;

export interface Trace3D {
  group: THREE.Group;
  cross: THREE.Group;
  /** Head of the drawn trace, an index into SPEED (fractional). */
  head: number;
  update(o: { green: number; alpha: number; shot: number; crossShow: number; crossSpin: number }): void;
  /** Local position of the trace at a fractional index. */
  pointAt(idx: number, out: THREE.Vector3): THREE.Vector3;
  refresh(): void;
}

function strip(width: number, mode: number) {
  const pos: number[] = [];
  const spd: number[] = [];
  const idx: number[] = [];
  const side: number[] = [];
  const index: number[] = [];
  const p = (i: number) => new THREE.Vector2(tickX(i), speedY(SPEED[i]));
  for (let i = 0; i < N; i++) {
    const a = p(Math.max(0, i - 1));
    const b = p(Math.min(N - 1, i + 1));
    const t = b.sub(a).normalize();
    const nrm = new THREE.Vector2(-t.y, t.x).multiplyScalar(width / 2);
    const c = p(i);
    if (mode === 2) {
      pos.push(c.x, 0, 0, c.x, c.y, 0);
      side.push(0, 1);
    } else {
      pos.push(c.x + nrm.x, c.y + nrm.y, 0, c.x - nrm.x, c.y - nrm.y, 0);
      side.push(1, -1);
    }
    spd.push(SPEED[i], SPEED[i]);
    idx.push(i, i);
    if (i > 0) {
      const k = i * 2;
      index.push(k - 2, k - 1, k, k - 1, k + 1, k);
    }
  }
  const g = new THREE.BufferGeometry();
  g.setAttribute("position", new THREE.Float32BufferAttribute(pos, 3));
  g.setAttribute("aSpeed", new THREE.Float32BufferAttribute(spd, 1));
  g.setAttribute("aIdx", new THREE.Float32BufferAttribute(idx, 1));
  g.setAttribute("aSide", new THREE.Float32BufferAttribute(side, 1));
  g.setIndex(index);
  return g;
}

export function createTrace3D(): Trace3D {
  const group = new THREE.Group();
  const shared = {
    uHead: { value: 0 },
    uGreen: { value: 0 },
    uLimit: { value: LIMIT },
    uMax: { value: MAX_SPEED },
    uAlpha: { value: 1 },
  };
  const layer = (geo: THREE.BufferGeometry, mode: number, gain: number, z: number) => {
    const mat = new THREE.ShaderMaterial({
      vertexShader: RIBBON_VERT,
      fragmentShader: RIBBON_FRAG,
      uniforms: { ...fogUniforms(), ...shared, uMode: { value: mode }, uGain: { value: gain } },
      blending: THREE.AdditiveBlending,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      fog: true,
    });
    const m = new THREE.Mesh(geo, mat);
    m.position.z = z;
    m.frustumCulled = false;
    group.add(m);
    return m;
  };
  layer(strip(0, 2), 2, 1, -0.02);
  layer(strip(1.6, 1), 1, 1, 0.01);
  layer(strip(0.2, 0), 0, 1, 0.03);
  // A second, thinner copy behind for depth.
  layer(strip(0.08, 0), 0, 0.5, -1.2);

  const glowTex = glow();
  // The limit: a bright line and a faint plane receding behind it.
  const limitY = speedY(LIMIT);
  const limitMat = new THREE.MeshBasicMaterial({
    color: new THREE.Color(0.6, 1.8, 0.35),
    blending: THREE.AdditiveBlending,
    transparent: true,
    depthWrite: false,
  });
  const limitLine = new THREE.Mesh(new THREE.PlaneGeometry(TRACE_W + 2, 0.06), limitMat);
  limitLine.position.set(0, limitY, 0.05);
  group.add(limitLine);
  const planeMat = new THREE.MeshBasicMaterial({
    color: new THREE.Color(0.25, 0.9, 0.12),
    blending: THREE.AdditiveBlending,
    transparent: true,
    depthWrite: false,
    opacity: 0.1,
    side: THREE.DoubleSide,
  });
  const plane = new THREE.Mesh(new THREE.PlaneGeometry(TRACE_W + 2, 8), planeMat);
  plane.rotation.x = -Math.PI / 2;
  plane.position.set(0, limitY, -3.9);
  group.add(plane);
  const grid = new THREE.GridHelper(TRACE_W + 2, 14, 0x3f8f2a, 0x3f8f2a);
  (grid.material as THREE.Material).transparent = true;
  (grid.material as THREE.Material).opacity = 0.25;
  (grid.material as THREE.LineBasicMaterial).blending = THREE.AdditiveBlending;
  (grid.material as THREE.Material).depthWrite = false;
  grid.scale.set(1, 1, 8 / (TRACE_W + 2));
  grid.position.set(0, limitY, -3.9);
  group.add(grid);
  let limitTex = label(`limit ${Math.round(LIMIT)} u/s`, OK);
  const limitLabelMat = new THREE.MeshBasicMaterial({ map: limitTex, transparent: true, depthWrite: false, color: new THREE.Color(1.4, 1.4, 1.4) });
  const limitLabel = new THREE.Mesh(new THREE.PlaneGeometry(4, 0.75), limitLabelMat);
  limitLabel.position.set(-TRACE_W / 2 + 2.0, limitY + 0.55, 0.05);
  group.add(limitLabel);

  // Shot marker at tick 0.
  const shotMat = new THREE.MeshBasicMaterial({
    color: new THREE.Color(1.5, 4, 1),
    blending: THREE.AdditiveBlending,
    transparent: true,
    depthWrite: false,
    opacity: 0,
  });
  const shotLine = new THREE.Mesh(new THREE.PlaneGeometry(0.12, TRACE_H + 1), shotMat);
  shotLine.position.set(tickX(SHOT_INDEX), (TRACE_H + 1) / 2 - 0.5, 0.06);
  group.add(shotLine);

  // The head: a bright dot riding the trace.
  const headMat = new THREE.SpriteMaterial({ map: glowTex, color: 0xffffff, blending: THREE.AdditiveBlending, depthWrite: false });
  const headDot = new THREE.Sprite(headMat);
  headDot.scale.setScalar(1.6);
  group.add(headDot);

  // Crosshair: four bars and a gap, CS style.
  const cross = new THREE.Group();
  const crossMat = new THREE.MeshBasicMaterial({
    color: new THREE.Color(0.6, 2.0, 0.3),
    transparent: true,
    depthWrite: false,
    blending: THREE.AdditiveBlending,
  });
  const outlineMat = new THREE.MeshBasicMaterial({ color: 0x000000, transparent: true, opacity: 0.6, depthWrite: false });
  const GAP = 0.9;
  const LEN = 2.1;
  const TH = 0.22;
  for (const [x, y, w, h] of [
    [0, GAP + LEN / 2, TH, LEN],
    [0, -GAP - LEN / 2, TH, LEN],
    [GAP + LEN / 2, 0, LEN, TH],
    [-GAP - LEN / 2, 0, LEN, TH],
  ]) {
    const o = new THREE.Mesh(new THREE.PlaneGeometry(w + 0.12, h + 0.12), outlineMat);
    o.position.set(x, y, -0.01);
    cross.add(o);
    const b = new THREE.Mesh(new THREE.PlaneGeometry(w, h), crossMat);
    b.position.set(x, y, 0);
    cross.add(b);
  }
  const ring = new THREE.Mesh(
    new THREE.RingGeometry(3.6, 3.66, 96),
    new THREE.MeshBasicMaterial({ color: new THREE.Color(0.5, 1.8, 0.3), transparent: true, opacity: 0.5, blending: THREE.AdditiveBlending, depthWrite: false }),
  );
  cross.add(ring);
  const tickGeos: THREE.BufferGeometry[] = [];
  for (let i = 0; i < 36; i++) {
    const a = (i / 36) * Math.PI * 2;
    const g = new THREE.PlaneGeometry(0.05, i % 9 === 0 ? 0.6 : 0.25);
    g.rotateZ(a - Math.PI / 2);
    g.translate(Math.cos(a) * 4.05, Math.sin(a) * 4.05, 0);
    tickGeos.push(g);
  }
  const ticks = new THREE.Mesh(mergeGeometries(tickGeos), ring.material);
  tickGeos.forEach((g) => g.dispose());
  cross.add(ticks);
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
      limitTex = label(`limit ${Math.round(LIMIT)} u/s`, OK);
      limitLabelMat.map = limitTex;
      limitLabelMat.needsUpdate = true;
    },
    update(o) {
      shared.uHead.value = api.head;
      shared.uGreen.value = o.green;
      shared.uAlpha.value = o.alpha;
      group.visible = o.alpha > 0.002;
      limitMat.opacity = o.alpha;
      planeMat.opacity = 0.1 * o.alpha;
      (grid.material as THREE.Material).opacity = 0.25 * o.alpha;
      limitLabelMat.opacity = o.alpha;
      shotMat.opacity = o.shot * o.alpha;
      api.pointAt(api.head, tmp);
      headDot.position.copy(tmp);
      const s = SPEED[Math.min(N - 1, Math.round(api.head))];
      const hot = s >= LIMIT && o.green < 0.5;
      headMat.color.setRGB(hot ? 3 : 1.2, hot ? 1.6 : 3, hot ? 0.4 : 0.6);
      headMat.opacity = o.alpha * (api.head > 0.5 ? 1 : 0);
      cross.visible = o.crossShow > 0.002;
      const pop = o.crossShow;
      cross.scale.setScalar(Math.max(0.001, pop * (1 + (1 - pop) * 0.6)));
      crossMat.opacity = pop;
      outlineMat.opacity = 0.6 * pop;
      ticks.rotation.z = o.crossSpin;
      ring.rotation.z = -o.crossSpin * 0.5;
    },
  };
  return api;
}
