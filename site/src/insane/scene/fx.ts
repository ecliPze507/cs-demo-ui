// Moving light: embers, sand dust, fire columns with sparks, smoke, tracers, lightning, flashbangs.
import * as THREE from "three";
import type { Frame, Part } from "./shared";
import { FOG_ADDITIVE, fogUniforms } from "./shared";
import { GLSL_NOISE, clamp, lerp, rng, smooth } from "./util";
import { glow, smokePuff } from "./textures";

export interface Fx extends Part {
  group: THREE.Group;
  drums: THREE.InstancedMesh;
  /** A tracer from `from` toward `to`. */
  shoot(from: THREE.Vector3, to: THREE.Vector3): void;
  /** Lightning flash for the sky, 0..1. */
  flash: number;
  setPixelRatio(pr: number): void;
}

const POINTS_VERT = /* glsl */ `
attribute vec4 aSeed;
uniform float uTime, uPR, uKind, uOn;
uniform vec3 uBox;
varying float vAlpha;
varying vec3 vColor;
#include <fog_pars_vertex>
void main() {
  vec3 p = position;
  float t = uTime;
  float s = aSeed.x;
  float size = 1.0;
  if (uKind < 0.5) {
    // Embers: rise, wobble, flicker.
    float life = fract(t * (0.035 + aSeed.y * 0.05) + s);
    p.y = life * uBox.y;
    p.x += sin(t * 0.7 + s * 30.0) * 1.8 + t * 0.6;
    p.z += cos(t * 0.5 + s * 20.0) * 1.8;
    p.x = mod(p.x + uBox.x * 0.5, uBox.x) - uBox.x * 0.5;
    vAlpha = smoothstep(0.0, 0.1, life) * (1.0 - smoothstep(0.6, 1.0, life));
    vAlpha *= 0.55 + 0.45 * sin(t * (6.0 + aSeed.z * 10.0) + s * 50.0);
    vColor = mix(vec3(1.3, 0.28, 0.04), vec3(1.6, 0.7, 0.15), aSeed.z);
    size = 0.9 + aSeed.w * 1.6;
  } else if (uKind < 1.5) {
    // Dust: drifts with the wind.
    p.x = mod(p.x + t * (2.0 + aSeed.y * 3.0) + uBox.x * 0.5, uBox.x) - uBox.x * 0.5;
    p.y += sin(t * 0.4 + s * 40.0) * 0.6;
    p.z += sin(t * 0.3 + s * 17.0) * 0.8;
    vAlpha = 0.35 + 0.25 * aSeed.z;
    vColor = vec3(0.75, 0.62, 0.48) * 0.5;
    size = 0.6 + aSeed.w * 1.2;
  } else if (uKind < 2.5) {
    // Sparks from a fire column: shoot up and fall.
    float life = fract(t * (0.5 + aSeed.y * 0.7) + s);
    float a = s * 6.2831;
    float sp = 1.5 + aSeed.z * 3.5;
    p += vec3(cos(a) * sp * life, (8.0 + aSeed.w * 14.0) * life - 6.0 * life * life, sin(a) * sp * life);
    p.x += sin(t * 3.0 + s * 9.0) * 0.4 * life;
    vAlpha = (1.0 - life) * smoothstep(0.0, 0.05, life);
    vColor = mix(vec3(2.4, 1.7, 0.7), vec3(1.6, 0.4, 0.08), life);
    size = 0.7 + aSeed.w;
  } else if (uKind > 3.5) {
    // Bokeh: big soft out-of-focus embers drifting near the camera.
    p.x += sin(t * 0.13 + s * 30.0) * 3.0;
    p.y += sin(t * 0.17 + s * 11.0) * 2.0 + t * 0.15;
    p.y = mod(p.y, uBox.y) + 1.0;
    vAlpha = (0.12 + 0.12 * aSeed.z) * (0.6 + 0.4 * sin(t * 1.3 + s * 20.0));
    vColor = mix(vec3(1.0, 0.35, 0.08), vec3(1.0, 0.55, 0.22), step(0.7, aSeed.y));
    size = 0.35 + aSeed.w * 0.5;
  } else {
    // Flames: blobs rising from the drum, hot at the root, dark red at the top.
    float life = fract(t * (0.75 + aSeed.y * 0.5) + s);
    float a = s * 6.2831 + t * 0.6;
    float rad = (0.15 + aSeed.z * 0.9) * (1.0 - life * 0.6);
    p += vec3(cos(a) * rad, life * (6.0 + aSeed.w * 7.0), sin(a) * rad);
    p.x += sin(t * 2.3 + s * 12.0 + life * 5.0) * 0.6 * life;
    p.z += cos(t * 1.9 + s * 7.0 + life * 4.0) * 0.4 * life;
    vAlpha = smoothstep(0.0, 0.12, life) * (1.0 - life) * 0.13;
    vColor = mix(vec3(1.5, 0.62, 0.16), vec3(1.4, 0.25, 0.02), smoothstep(0.05, 0.4, life));
    vColor = mix(vColor, vec3(0.35, 0.03, 0.0), smoothstep(0.55, 1.0, life));
    size = (2.2 + aSeed.w * 2.4) * (1.0 - life * 0.45);
  }
  vAlpha *= uOn;
  vec4 mvPosition = modelViewMatrix * vec4(p, 1.0);
  gl_Position = projectionMatrix * mvPosition;
  float dist = -mvPosition.z;
  gl_PointSize = uKind > 2.5 ? min(size * uPR * 900.0 / max(dist, 1.0), 320.0 * uPR) : min(size * uPR * 120.0 / max(dist, 1.0), 14.0 * uPR);
  if (uKind < 3.5) vAlpha *= smoothstep(4.0, 14.0, dist);
  else vAlpha *= smoothstep(1.5, 5.0, dist);
  #include <fog_vertex>
}
`;

const POINTS_FRAG = /* glsl */ `
varying float vAlpha;
varying vec3 vColor;
#include <fog_pars_fragment>
void main() {
  vec2 c = gl_PointCoord - 0.5;
  float d = length(c);
  float a = smoothstep(0.5, 0.0, d);
  gl_FragColor = vec4(vColor * a * a * vAlpha, 1.0);
  ${FOG_ADDITIVE}
}
`;

const FIRE_VERT = /* glsl */ `
varying vec2 vUv;
varying vec3 vN;
varying vec3 vView;
#include <fog_pars_vertex>
void main() {
  vUv = uv;
  vec4 mvPosition = modelViewMatrix * vec4(position, 1.0);
  vN = normalize(normalMatrix * normal);
  vView = normalize(-mvPosition.xyz);
  gl_Position = projectionMatrix * mvPosition;
  #include <fog_vertex>
}
`;

const FIRE_FRAG = /* glsl */ `
uniform float uTime, uOn, uSeed, uSpeed;
varying vec2 vUv;
varying vec3 vN;
varying vec3 vView;
#include <fog_pars_fragment>
${GLSL_NOISE}
// Noise that wraps around the cylinder: the last stretch blends into the start, so u = 1 meets u = 0.
float seamless(vec2 p, float period, float u) {
  return mix(fbm(p), fbm(p - vec2(period, 0.0)), smoothstep(0.7, 1.0, u));
}
void main() {
  float y = vUv.y;
  vec2 p = vec2(vUv.x * 6.0 + uSeed, y * 2.2 - uTime * uSpeed);
  float n = seamless(p, 6.0, vUv.x);
  float n2 = seamless(p * 2.3 + vec2(3.0, -uTime * 1.3), 13.8, vUv.x);
  // Tongues: the noise outweighs the height falloff, so the column breaks into flames toward its top.
  float f = n * 1.25 + n2 * 0.7 + (1.0 - y) * 0.9 - 1.25;
  // Rooted in the drum: nothing at the very bottom of the cone.
  f = clamp(f * 3.2, 0.0, 1.0) * smoothstep(0.0, 0.1, y);
  vec3 col = mix(vec3(0.45, 0.03, 0.0), vec3(1.0, 0.3, 0.02), smoothstep(0.0, 0.5, f));
  col = mix(col, vec3(1.0, 0.58, 0.16), smoothstep(0.7, 1.0, f));
  float rim = pow(abs(dot(normalize(vN), normalize(vView))), 1.6);
  gl_FragColor = vec4(col * f * rim * 0.4 * uOn, 1.0);
  ${FOG_ADDITIVE}
}
`;

const SMOKE_VERT = /* glsl */ `
attribute vec3 iPos;
attribute vec4 iData;
uniform float uTime;
varying vec2 vUv;
varying float vAlpha;
varying vec3 vColor;
#include <fog_pars_vertex>
void main() {
  vUv = uv;
  float s = iData.w;
  vec3 c = iPos + vec3(sin(uTime * 0.07 + s * 20.0) * 2.5 + uTime * 0.25, sin(uTime * 0.11 + s * 9.0) * 0.6, cos(uTime * 0.05 + s * 13.0) * 2.0);
  c.x = mod(c.x + 70.0, 140.0) - 70.0;
  vec4 mvPosition = modelViewMatrix * vec4(c, 1.0);
  float rot = iData.y + uTime * 0.04 * (s - 0.5);
  float size = iData.x * (1.0 + 0.08 * sin(uTime * 0.3 + s * 6.0));
  vec2 q = mat2(cos(rot), -sin(rot), sin(rot), cos(rot)) * position.xy * size;
  mvPosition.xy += q;
  gl_Position = projectionMatrix * mvPosition;
  vAlpha = iData.z * smoothstep(1.0, 6.0, -mvPosition.z);
  // Warm where it drifts past a fire column, cool elsewhere.
  float warm = max(0.0, 1.0 - min(abs(c.x - 30.0), abs(c.x + 30.0)) / 14.0);
  vColor = mix(vec3(0.3, 0.3, 0.46), vec3(0.95, 0.45, 0.35), warm * 0.6);
  #include <fog_vertex>
}
`;

const SMOKE_FRAG = /* glsl */ `
uniform sampler2D uMap;
uniform float uLight;
varying vec2 vUv;
varying float vAlpha;
varying vec3 vColor;
#include <fog_pars_fragment>
void main() {
  float a = texture2D(uMap, vUv).a * vAlpha;
  gl_FragColor = vec4(vColor * uLight, a);
  #include <fog_fragment>
}
`;

// Tracers: each instance is a ribbon from its head (local z 0) back to its tail (local z -1), turned to face the
// camera and at least 3.5 px wide; a thinner one is dimmed to match. instanceColor carries the alpha and the
// distances of head and tail from the muzzle, to hide the part next to the gun.
const TRACER_VERT = /* glsl */ `
uniform float uPR;
varying vec2 vQ;
varying float vAlpha;
varying float vDist;
void main() {
  mat4 mv = modelViewMatrix * instanceMatrix;
  vec4 hc = projectionMatrix * (mv * vec4(0.0, 0.0, 0.0, 1.0));
  vec4 tc = projectionMatrix * (mv * vec4(0.0, 0.0, -1.0, 1.0));
  vec4 c = mix(hc, tc, position.y);
  vec2 res = vec2(900.0 * uPR * projectionMatrix[1][1] / projectionMatrix[0][0], 900.0 * uPR);
  vec2 dir = (hc.xy / hc.w - tc.xy / tc.w) * res;
  float dl = length(dir);
  dir = dl > 1e-4 ? dir / dl : vec2(1.0, 0.0);
  float px = length(instanceMatrix[0].xyz) * projectionMatrix[1][1] / c.w * res.y * 0.5;
  float w = max(px, 3.5);
  c.xy += vec2(-dir.y, dir.x) * position.x * w / res * c.w;
  gl_Position = c;
  vQ = position.xy;
  vAlpha = instanceColor.x * px / w;
  vDist = mix(instanceColor.y, instanceColor.z, position.y);
}
`;

const TRACER_FRAG = /* glsl */ `
uniform vec3 uHot, uWarm;
varying vec2 vQ;
varying float vAlpha;
varying float vDist;
void main() {
  // Clamped: with MSAA an edge pixel is shaded at its centre, outside the ribbon, where these would go negative.
  float x = min(abs(vQ.x), 1.0);
  float y = clamp(vQ.y, 0.0, 1.0);
  // A smooth bump across, so the peak barely changes as a thin line crosses pixel rows (no beads in the bloom).
  float across = (1.0 - x * x) * (1.0 - x * x);
  float a = across * pow(max(1.0 - y, 0.0), 1.3) * smoothstep(0.0, 0.05, y) * smoothstep(2.0, 10.0, vDist) * vAlpha;
  gl_FragColor = vec4(mix(uWarm, uHot, across * (1.0 - 0.7 * y)) * a, 1.0);
}
`;

function points(count: number, box: THREE.Vector3, kind: number, r: () => number, center = new THREE.Vector3()) {
  const pos = new Float32Array(count * 3);
  const seed = new Float32Array(count * 4);
  for (let i = 0; i < count; i++) {
    pos[i * 3] = center.x + (r() - 0.5) * box.x;
    pos[i * 3 + 1] = center.y + r() * box.y;
    pos[i * 3 + 2] = center.z + (r() - 0.5) * box.z;
    for (let k = 0; k < 4; k++) seed[i * 4 + k] = r();
  }
  const geo = new THREE.BufferGeometry();
  geo.setAttribute("position", new THREE.BufferAttribute(pos, 3));
  geo.setAttribute("aSeed", new THREE.BufferAttribute(seed, 4));
  const mat = new THREE.ShaderMaterial({
    vertexShader: POINTS_VERT,
    fragmentShader: POINTS_FRAG,
    uniforms: {
      ...fogUniforms(),
      uTime: { value: 0 },
      uPR: { value: 1 },
      uKind: { value: kind },
      uOn: { value: 1 },
      uBox: { value: box },
    },
    blending: THREE.AdditiveBlending,
    transparent: true,
    depthWrite: false,
    fog: true,
  });
  const p = new THREE.Points(geo, mat);
  p.frustumCulled = false;
  return p;
}

interface Tracer {
  from: THREE.Vector3;
  dir: THREE.Vector3;
  speed: number;
  len: number;
  life: number;
  /** Distance the head has travelled from `from`. */
  dist: number;
  /** Where the round stops: the head waits there while the tail catches up. */
  stop: number;
  sky: boolean;
}

/** The fire drums: x, z and radius. */
export const FIRES: [number, number, number][] = [
  [-30, -6, 1.1],
  [30, -6, 1.1],
  [-16, -30, 0.99],
  [16, -30, 0.99],
];

// Rolled lip and steel bands. Bake the warm rim into the profile, shared by every drum.
function drumGeometry() {
  const profile = [
    [1.08, 0, 0x241d22], [1.08, 0.09, 0x855047], [1.02, 0.12, 0x42282a],
    [1.02, 0.51, 0x582e22], [1.09, 0.54, 0x241d22], [1.09, 0.62, 0xa86a45],
    [1.02, 0.65, 0x562b23], [1.02, 1.14, 0x793725], [1.09, 1.17, 0x281e22],
    [1.09, 1.25, 0xbd8050], [1.02, 1.28, 0x633125], [1.02, 1.68, 0x7d4230],
    [1.1, 1.7, 0x291e1a], [1.1, 1.8, 0xffb354], [0, 1.8, 0xff7c18],
  ];
  const geo = new THREE.LatheGeometry(profile.map(([r, y]) => new THREE.Vector2(r, y)), 14);
  const colors = new THREE.BufferAttribute(new Float32Array(geo.attributes.position.count * 3), 3);
  const palette = profile.map(([, , color]) => new THREE.Color(color));
  for (let i = 0; i < colors.count; i++) {
    const c = palette[i % palette.length];
    colors.setXYZ(i, c.r, c.g, c.b);
  }
  geo.setAttribute("color", colors);
  return geo;
}

export function createFx(reduced: boolean, round: boolean): Fx {
  const group = new THREE.Group();
  const r = rng(99);
  const scale = reduced ? 0.5 : 1;

  const embers = points(Math.round(700 * scale), new THREE.Vector3(110, 34, 80), 0, r);
  const dust = points(Math.round(900 * scale), new THREE.Vector3(140, 10, 100), 1, r);
  const bokeh = points(Math.round(60 * scale), new THREE.Vector3(60, 22, 26), 4, r, new THREE.Vector3(0, 0, 22));
  group.add(embers, dust, bokeh);

  // One cloud per particle kind. Each point stores its emitter in position.
  function fireCloud(kind: number, near: number, far: number, height: number) {
    const counts = FIRES.map((_, i) => Math.round((i < 2 ? near : far) * scale));
    const cloud = points(counts.reduce((sum, n) => sum + n, 0), new THREE.Vector3(), kind, r);
    const pos = cloud.geometry.getAttribute("position");
    let offset = 0;
    FIRES.forEach(([x, z, radius], i) => {
      for (let j = 0; j < counts[i]; j++) pos.setXYZ(offset++, x, height * radius / 1.1, z);
    });
    return cloud;
  }
  const sparks = [fireCloud(3, 200, 140, 1.7), fireCloud(2, 260, 120, 2)];
  const fireMats: THREE.ShaderMaterial[] = [];
  const glowTex = glow();
  const groundGlow = new THREE.MeshBasicMaterial({
    map: glowTex,
    color: new THREE.Color(0.9, 0.28, 0.07),
    blending: THREE.AdditiveBlending,
    transparent: true,
    depthWrite: false,
    opacity: 0,
  });
  const pools = new THREE.InstancedMesh(new THREE.PlaneGeometry(16, 16).rotateX(-Math.PI / 2), groundGlow, FIRES.length);
  const drums = new THREE.InstancedMesh(drumGeometry(), new THREE.MeshLambertMaterial({ vertexColors: true }), FIRES.length);
  group.add(...sparks, drums, pools);
  FIRES.forEach(([x, z, radius], idx) => {
    const k = radius / 1.1;
    const transform = new THREE.Matrix4().makeScale(k, k, k);
    drums.setMatrixAt(idx, transform.setPosition(x, 0, z));
    pools.setMatrixAt(idx, transform.setPosition(x, 0.06, z));

    // Cull the expensive noise cones individually.
    const h = idx < 2 ? 12 : 14;
    const geo = new THREE.CylinderGeometry(0.3 * k, 0.95 * k, h, 18, 1, true);
    geo.translate(0, h / 2, 0);
    const mat = new THREE.ShaderMaterial({
      vertexShader: FIRE_VERT,
      fragmentShader: FIRE_FRAG,
      uniforms: {
        ...fogUniforms(),
        uTime: { value: 0 },
        uOn: { value: 0 },
        uSeed: { value: r() * 10 },
        uSpeed: { value: 1.9 },
      },
      blending: THREE.AdditiveBlending,
      transparent: true,
      depthWrite: false,
      side: THREE.FrontSide,
      fog: true,
    });
    fireMats.push(mat);
    const m = new THREE.Mesh(geo, mat);
    m.position.set(x, 1.6 * k, z);
    group.add(m);
  });

  // Smoke clouds: instanced billboards.
  const SMOKE = reduced ? 40 : 70;
  const base = new THREE.PlaneGeometry(1, 1);
  const smokeGeo = new THREE.InstancedBufferGeometry();
  smokeGeo.index = base.index;
  smokeGeo.setAttribute("position", base.getAttribute("position"));
  smokeGeo.setAttribute("uv", base.getAttribute("uv"));
  const iPos = new Float32Array(SMOKE * 3);
  const iData = new Float32Array(SMOKE * 4);
  const clusters: [number, number, number, number][] = [
    [-28, 2, -16, 7],
    [29, 2.5, -18, 7],
    [-12, 1.5, -10, 5],
    [0, 12, -30, 16],
    [-40, 3, 2, 8],
    [40, 3, 0, 8],
  ];
  for (let i = 0; i < SMOKE; i++) {
    const cl = clusters[i % clusters.length];
    const x = cl[0] + (r() - 0.5) * cl[3] * 2;
    const y = cl[1] + r() * cl[3] * 0.6;
    const z = cl[2] + (r() - 0.5) * cl[3] * 1.4;
    iPos.set([x, y, z], i * 3);
    iData.set([6 + r() * 9, r() * 6.28, 0.1 + r() * 0.14, r()], i * 4);
  }
  smokeGeo.setAttribute("iPos", new THREE.InstancedBufferAttribute(iPos, 3));
  smokeGeo.setAttribute("iData", new THREE.InstancedBufferAttribute(iData, 4));
  smokeGeo.instanceCount = SMOKE;
  const smokeMat = new THREE.ShaderMaterial({
    vertexShader: SMOKE_VERT,
    fragmentShader: SMOKE_FRAG,
    uniforms: { ...fogUniforms(), uTime: { value: 0 }, uMap: { value: smokePuff() }, uLight: { value: 0.3 } },
    transparent: true,
    depthWrite: false,
    fog: true,
  });
  const smoke = new THREE.Mesh(smokeGeo, smokeMat);
  smoke.frustumCulled = false;
  smoke.renderOrder = 2;
  group.add(smoke);

  // Tracers.
  const MAX_T = 48;
  const tracerMat = new THREE.ShaderMaterial({
    vertexShader: TRACER_VERT,
    fragmentShader: TRACER_FRAG,
    uniforms: {
      uPR: { value: 1 },
      uHot: { value: new THREE.Color(7, 5, 2.8) },
      uWarm: { value: new THREE.Color(3, 1.2, 0.35) },
    },
    blending: THREE.AdditiveBlending,
    transparent: true,
    depthWrite: false,
    side: THREE.DoubleSide,
  });
  const tracerGeo = new THREE.PlaneGeometry(2, 1);
  tracerGeo.translate(0, 0.5, 0);
  const tracerMesh = new THREE.InstancedMesh(tracerGeo, tracerMat, MAX_T);
  const tracerData = new Float32Array(MAX_T * 3);
  tracerMesh.instanceColor = new THREE.InstancedBufferAttribute(tracerData, 3);
  tracerMesh.frustumCulled = false;
  tracerMesh.count = 0;
  group.add(tracerMesh);
  const tracers: Tracer[] = [];
  // `late`: how much of this frame had passed when it started; update() then moves it by the rest only.
  const spawnSky = (far: boolean, late: number) => {
    const side = r() < 0.5 ? -1 : 1;
    const pos = new THREE.Vector3(side * (60 + r() * 20), 14 + r() * 30, far ? -40 - r() * 60 : -10 - r() * 40);
    // Never level: a flat streak reads as another line of the trace. High ones dip, low ones climb.
    const dy = (pos.y > 26 ? -1 : 1) * (16 + r() * 24);
    const target = new THREE.Vector3(-side * (60 + r() * 20), pos.y + dy, pos.z + (r() - 0.5) * 30);
    const speed = 140 + r() * 80;
    const len = 5 + r() * 6;
    const dir = target.sub(pos).normalize();
    tracers.push({ from: pos, dir, speed, len, life: 2 + late * 0.5, dist: -late * speed, stop: Infinity, sky: true });
  };
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const sv = new THREE.Vector3();
  const sw = new THREE.Vector3();
  const zAxis = new THREE.Vector3(0, 0, 1);
  let skyTimer = 0;

  // Lightning.
  const boltMat = new THREE.MeshBasicMaterial({
    color: new THREE.Color(4, 4, 9),
    blending: THREE.AdditiveBlending,
    transparent: true,
    depthWrite: false,
    fog: false,
    side: THREE.DoubleSide,
  });
  const bolt = new THREE.Mesh(new THREE.BufferGeometry(), boltMat);
  bolt.frustumCulled = false;
  bolt.visible = false;
  group.add(bolt);
  let boltLife = 0;
  let boltTimer = 3;
  const makeBolt = () => {
    const verts: number[] = [];
    const seg = (x0: number, y0: number, x1: number, y1: number, w: number, z: number) => {
      const dx = x1 - x0;
      const dy = y1 - y0;
      const l = Math.hypot(dx, dy) || 1;
      const nx = (-dy / l) * w;
      const ny = (dx / l) * w;
      verts.push(x0 + nx, y0 + ny, z, x0 - nx, y0 - ny, z, x1 + nx, y1 + ny, z);
      verts.push(x1 + nx, y1 + ny, z, x0 - nx, y0 - ny, z, x1 - nx, y1 - ny, z);
    };
    const branch = (x: number, y: number, z: number, steps: number, w: number, drift: number) => {
      for (let i = 0; i < steps; i++) {
        const nx = x + (r() - 0.5) * 9 + drift;
        const ny = y - 3 - r() * 4;
        seg(x, y, nx, ny, w, z);
        if (w > 0.35 && r() < 0.16) branch(nx, ny, z, 4 + Math.floor(r() * 4), w * 0.5, (r() - 0.5) * 6);
        x = nx;
        y = ny;
        if (y < 2) break;
      }
    };
    const z = -150 - r() * 40;
    branch((r() - 0.5) * 200, 110, z, 26, 1.5, 0);
    bolt.geometry.dispose();
    const g = new THREE.BufferGeometry();
    g.setAttribute("position", new THREE.Float32BufferAttribute(verts, 3));
    bolt.geometry = g;
  };

  // Flashbangs: a white pop somewhere in the courtyard.
  const bangMat = new THREE.SpriteMaterial({ map: glowTex, color: 0xffffff, blending: THREE.AdditiveBlending, depthWrite: false, fog: false });
  const bang = new THREE.Sprite(bangMat);
  bang.visible = false;
  group.add(bang);
  const bangLight = new THREE.PointLight(0xffffff, 0, 60, 1.2);
  group.add(bangLight);
  let bangLife = 0;
  let bangTimer = 6;

  let flash = 0;
  const fx: Fx = {
    group,
    drums,
    get flash() {
      return flash;
    },
    set flash(v: number) {
      flash = v;
    },
    setPixelRatio(pr: number) {
      for (const p of [embers, dust, bokeh, ...sparks]) (p.material as THREE.ShaderMaterial).uniforms.uPR.value = pr;
      tracerMat.uniforms.uPR.value = pr;
    },
    shoot(from, to) {
      // No tracers with reduced motion; the muzzle flash is off there too.
      if (reduced) return;
      if (tracers.length >= MAX_T) tracers.shift();
      const dir = to.clone().sub(from);
      const stop = dir.length();
      tracers.push({ from: from.clone(), dir: dir.normalize(), speed: 260, len: 10, life: 0.6, dist: 0, stop, sky: false });
    },
    update(f: Frame) {
      for (const p of [embers, dust, bokeh]) (p.material as THREE.ShaderMaterial).uniforms.uTime.value = f.time;
      (bokeh.material as THREE.ShaderMaterial).uniforms.uOn.value = f.reveal;
      (dust.material as THREE.ShaderMaterial).uniforms.uOn.value = 0.6 + 0.4 * f.reveal;
      for (const p of sparks) {
        const u = (p.material as THREE.ShaderMaterial).uniforms;
        u.uTime.value = f.time;
        u.uOn.value = f.reveal;
      }
      for (const mat of fireMats) {
        mat.uniforms.uTime.value = f.time;
        mat.uniforms.uOn.value = f.reveal;
      }
      groundGlow.opacity = f.reveal * (0.7 + (f.reduced ? 0 : 0.15 * Math.sin(f.time * 13)));
      smokeMat.uniforms.uTime.value = f.time;
      smokeMat.uniforms.uLight.value = lerp(0.12, 0.6, f.reveal) + flash * 0.1;

      // Tracers: a few far away in the intro, many in the reveal, none with reduced motion.
      const rate = f.reduced || round ? 0 : f.reveal > 0.5 ? 5 : f.tension * 2.5;
      skyTimer -= f.dt * rate;
      while (skyTimer < 0) {
        const late = clamp(f.dt + skyTimer / rate, 0, f.dt);
        skyTimer += 0.5 + r();
        if (tracers.length < MAX_T) spawnSky(f.reveal < 0.5, late);
      }
      for (let i = tracers.length - 1; i >= 0; i--) {
        const t = tracers[i];
        t.life -= f.dt * (t.life > 1 ? 0.5 : 1);
        t.dist += t.speed * f.dt;
        const headX = t.from.x + t.dir.x * Math.min(t.dist, t.stop);
        if (t.life <= 0 || t.dist - t.len >= t.stop || Math.abs(headX) > 95) tracers.splice(i, 1);
      }
      let n = 0;
      for (const t of tracers) {
        const head = clamp(t.dist, 0, t.stop);
        const tail = clamp(t.dist - t.len, 0, t.stop);
        if (head - tail < 0.01) continue;
        // Fade out at the end of life, and sky tracers in after spawning and out before they leave the sky.
        let a = Math.min(1, t.life / 0.15);
        if (t.sky) a *= smooth(head / 20) * smooth((95 - Math.abs(t.from.x + t.dir.x * head)) / 12);
        q.setFromUnitVectors(zAxis, t.dir);
        m.compose(sv.copy(t.from).addScaledVector(t.dir, head), q, sw.set(0.13, 0.13, head - tail));
        tracerMesh.setMatrixAt(n, m);
        tracerData[n * 3] = a;
        tracerData[n * 3 + 1] = t.sky ? 1e4 : head;
        tracerData[n * 3 + 2] = t.sky ? 1e4 : tail;
        n++;
      }
      tracerMesh.count = n;
      tracerMesh.instanceMatrix.needsUpdate = true;
      if (tracerMesh.instanceColor) tracerMesh.instanceColor.needsUpdate = true;

      // Lightning and flashbangs only in the reveal, never with reduced motion.
      if (!round && !f.reduced && f.reveal > 0.6) {
        boltTimer -= f.realDt;
        if (boltTimer <= 0) {
          boltTimer = 2.5 + r() * 4.5;
          makeBolt();
          boltLife = 0.35;
        }
        bangTimer -= f.realDt;
        if (bangTimer <= 0) {
          bangTimer = 7 + r() * 6;
          const s = r() < 0.5 ? -1 : 1;
          bang.position.set(s * (14 + r() * 16), 3 + r() * 6, -6 - r() * 20);
          bangLight.position.copy(bang.position);
          bangLife = 0.7;
        }
      }
      if (boltLife > 0) {
        boltLife -= f.realDt;
        const on = boltLife > 0 && (boltLife > 0.25 || (boltLife > 0.12 && boltLife < 0.18) || boltLife < 0.06);
        bolt.visible = on;
        flash = on ? 1 : flash * Math.exp(-f.realDt * 12);
      } else {
        bolt.visible = false;
        flash *= Math.exp(-f.realDt * 8);
      }
      if (bangLife > 0) {
        bangLife -= f.realDt;
        const k = Math.max(0, bangLife / 0.7);
        bang.visible = true;
        bang.scale.setScalar(2 + (1 - k) * 9);
        bangMat.color.setScalar(1 + k * 3);
        bangMat.opacity = k;
        bangLight.intensity = k * k * 220;
      } else {
        bang.visible = false;
        bangLight.intensity = 0;
      }
    },
  };
  return fx;
}
