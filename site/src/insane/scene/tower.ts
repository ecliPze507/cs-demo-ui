// The throne: crates, a tower of CRT monitors, the planted bomb on its seat, and the voxel word at its foot.
import * as THREE from "three";
import { mergeGeometries } from "three/examples/jsm/utils/BufferGeometryUtils.js";
import type { Frame, Part } from "./shared";
import { fogUniforms } from "./shared";
import { GLSL_NOISE, rng } from "./util";
import { ATLAS_COLS, ATLAS_ROWS, TILE_COUNT, bombPanel, glow, metalCrate, monitorAtlas, paintMonitorAtlas, woodCrate, wordMask } from "./textures";

export interface Tower extends Part {
  group: THREE.Group;
  /** World position of the bomb's LED. */
  led: THREE.Vector3;
  /** Repaint text textures after the fonts load. */
  refresh(): void;
}

const SCREEN_VERT = /* glsl */ `
attribute float aTile;
attribute float aSeed;
attribute float aOrder;
uniform float uPower;
varying vec2 vUv;
varying float vTile;
varying float vSeed;
varying float vOn;
#include <fog_pars_vertex>
void main() {
  vUv = uv;
  vTile = aTile;
  vSeed = aSeed;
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
uniform float uTime, uStatic, uBright, uReveal;
varying vec2 vUv;
varying float vTile;
varying float vSeed;
varying float vOn;
#include <fog_pars_fragment>
${GLSL_NOISE}
void main() {
  vec2 c = vUv * 2.0 - 1.0;
  vec2 uv = c * (1.0 + 0.07 * dot(c, c)) * 0.5 + 0.5;
  float edge = smoothstep(0.0, 0.05, min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y)));
  float tile = vTile;
  float col = mod(tile, ${ATLAS_COLS}.0);
  float row = floor(tile / ${ATLAS_COLS}.0);
  vec2 auv = vec2((col + clamp(uv.x, 0.0, 1.0)) / ${ATLAS_COLS}.0, 1.0 - (row + 1.0 - clamp(uv.y, 0.0, 1.0)) / ${ATLAS_ROWS}.0);
  vec3 content = texture2D(uAtlas, auv).rgb;
  content = content * vec3(0.9, 1.05, 0.92) * 1.6 + vec3(0.01, 0.03, 0.015);
  // Green static.
  float n = hash12(floor(uv * vec2(140.0, 100.0)) + floor(uTime * 24.0) * 17.0 + vSeed * 311.0);
  vec3 stat = vec3(0.25, 1.0, 0.45) * (n * n) * 1.6;
  float glitch = step(0.975, hash12(vec2(vSeed * 91.0, floor(uTime * 2.5 + vSeed * 7.0))));
  float s = max(uStatic, max(glitch, step(${TILE_COUNT}.0 - 0.5, tile)));
  vec3 lit = mix(content, stat, s);
  // Rolling bar, scanlines, flicker.
  lit *= 1.0 + 0.35 * smoothstep(0.92, 1.0, fract(uv.y * 0.7 - uTime * 0.25 + vSeed));
  lit *= 0.72 + 0.28 * sin(uv.y * 520.0);
  lit *= 0.9 + 0.1 * sin(uTime * 53.0 + vSeed * 40.0);
  vec3 off = vec3(0.012, 0.016, 0.018) + vec3(0.03, 0.03, 0.04) * smoothstep(0.2, 1.0, uv.y) * (1.0 - uv.x);
  vec3 outC = mix(off, lit * uBright, vOn) * edge;
  gl_FragColor = vec4(outC, 1.0);
  #include <fog_fragment>
}
`;

const WORD_VERT = /* glsl */ `
attribute float aCol;
varying vec3 vN;
varying vec2 vUv;
varying float vCol;
#include <fog_pars_vertex>
void main() {
  vN = normal;
  vUv = uv;
  vCol = aCol;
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
  vec2 e = min(vUv, 1.0 - vUv);
  float cell = smoothstep(0.0, 0.14, min(e.x, e.y));
  float sweep = smoothstep(0.9, 1.0, sin(vCol * 0.06 - uTime * 2.2) * 0.5 + 0.5);
  vec3 face = green * (0.5 + sweep * 1.3) * (0.2 + 0.8 * cell);
  vec3 side = green * 0.12 + vec3(0.02);
  vec3 col = mix(side, face, front) * uGlow + vec3(0.01) * (1.0 - uGlow);
  gl_FragColor = vec4(col, 1.0);
  #include <fog_fragment>
}
`;

export function createTower(): Tower {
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
  const woodMesh = new THREE.InstancedMesh(box, new THREE.MeshLambertMaterial({ map: woodCrate(), color: 0xd0c0b0 }), wood.length);
  wood.forEach((m, i) => woodMesh.setMatrixAt(i, m));
  const metalMesh = new THREE.InstancedMesh(box, new THREE.MeshLambertMaterial({ map: metalCrate(), color: 0xc0c8cc }), metal.length);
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
    if (x < 0.12) return TILE_COUNT; // static
    return Math.floor(r() * TILE_COUNT);
  };
  const mon = (x: number, y: number, z: number, ry: number, rz = 0, rx = 0, order = r()) =>
    mons.push({ m: mat(x, y, z, rx, ry, rz, 1), tile: pickTile(), order });
  const back = [6, 6, 5, 5, 4, 4, 3, 2, 1];
  back.forEach((count, lvl) => {
    for (let j = 0; j < count; j++) {
      const x = (j - (count - 1) / 2) * (MW + 0.12) + (r() - 0.5) * 0.25;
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
    const tipped = r() < 0.3;
    mon(x, tipped ? 1.2 : 1.0, z, a + Math.PI + (r() - 0.5), tipped ? (r() - 0.5) * 1.2 : 0, tipped ? -0.5 : 0, r() < 0.25 ? 2 : r());
    if (r() < 0.4) mon(x + (r() - 0.5) * 0.4, 1.0 + MH, z, a + Math.PI + (r() - 0.5) * 0.6, 0, 0);
  }
  const front = new THREE.BoxGeometry(MW, 2.0, 0.5);
  const tail = new THREE.BoxGeometry(1.8, 1.5, 1.5);
  tail.translate(0, -0.05, -0.95);
  const bodyGeo = mergeGeometries([front, tail]);
  const bodyMat = new THREE.MeshLambertMaterial({ color: 0xffffff });
  const bodies = new THREE.InstancedMesh(bodyGeo, bodyMat, mons.length);
  const tones = [0x2a2b2f, 0x3a3833, 0x8d8472, 0x1d1e22, 0x6f6a5e];
  const c = new THREE.Color();
  mons.forEach((mo, i) => {
    bodies.setMatrixAt(i, mo.m);
    bodies.setColorAt(i, c.setHex(tones[Math.floor(r() * tones.length)]));
  });
  group.add(bodies);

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
  screenGeo.setAttribute("aTile", new THREE.InstancedBufferAttribute(tileArr, 1));
  screenGeo.setAttribute("aSeed", new THREE.InstancedBufferAttribute(seedArr, 1));
  screenGeo.setAttribute("aOrder", new THREE.InstancedBufferAttribute(orderArr, 1));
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
    },
    fog: true,
  });
  const screens = new THREE.InstancedMesh(screenGeo, screenMat, mons.length);
  mons.forEach((mo, i) => screens.setMatrixAt(i, mo.m));
  group.add(screens);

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
  const ledMat = new THREE.MeshBasicMaterial({ color: new THREE.Color(6, 0.3, 0.2) });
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
  let wordMesh: THREE.InstancedMesh | null = null;
  const buildWord = () => {
    if (wordMesh) {
      word.remove(wordMesh);
      wordMesh.geometry.dispose();
    }
    const mask = wordMask("ACCURATE", 30);
    const cells: [number, number][] = [];
    for (let y = 0; y < mask.h; y++) for (let x = 0; x < mask.w; x++) if (mask.on(x, y)) cells.push([x, y]);
    const VS = 0.115;
    const geo = new THREE.BoxGeometry(VS * 0.96, VS * 0.96, 0.7);
    const cols = new Float32Array(cells.length);
    const mesh = new THREE.InstancedMesh(geo, wordMat, cells.length);
    const ox = (mask.w * VS) / 2;
    cells.forEach(([x, y], i) => {
      mesh.setMatrixAt(i, mat(x * VS - ox, (mask.h - y) * VS, 0, 0, 0, 0, 1));
      cols[i] = x;
    });
    geo.setAttribute("aCol", new THREE.InstancedBufferAttribute(cols, 1));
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
  screenLight.position.set(0, top + 7, 6);
  group.add(screenLight);

  return {
    group,
    led: ledWorld,
    refresh() {
      paintMonitorAtlas(atlas.image as HTMLCanvasElement);
      atlas.needsUpdate = true;
      buildWord();
    },
    update(f: Frame) {
      const u = screenMat.uniforms;
      u.uTime.value = f.time;
      u.uPower.value = f.power;
      u.uStatic.value = f.staticAmt;
      u.uReveal.value = f.reveal;
      u.uBright.value = 0.55 + 0.45 * f.reveal;
      wordUniforms.uTime.value = f.time;
      wordUniforms.uGlow.value = f.reveal * 0.85;
      (wordGlow.material as THREE.MeshBasicMaterial).opacity = f.reveal * 0.55;
      screenLight.intensity = f.power * (6 + 14 * f.reveal);
      // The LED: a short blink each second, a gentle pulse for reduced motion.
      const phase = (f.realTime % 1.0) / 1.0;
      const on = f.reduced ? 0.5 + 0.5 * Math.sin(f.realTime * 2.4) : phase < 0.14 ? 1 : 0.04;
      ledMat.color.setRGB(6 * on + 0.2, 0.3 * on, 0.2 * on);
      ledGlowMat.opacity = on;
      ledGlow.scale.setScalar(2.2 + on * (1.4 - f.reveal * 0.6));
      ledLight.intensity = on * 25;
    },
  };
}
