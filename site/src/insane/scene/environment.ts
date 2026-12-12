// The dusk courtyard: sky, paving, walls, distant buildings and the lights.
import * as THREE from "three";
import type { Frame, Part } from "./shared";
import { fogUniforms } from "./shared";
import { rng, GLSL_NOISE, lerp } from "./util";
import { paving, sandstone } from "./textures";
import { clearOfEiffel } from "./paris";
import { createQuarter } from "./quarter";

export interface Environment extends Part {
  group: THREE.Group;
  walls: THREE.Object3D[];
  sky: THREE.ShaderMaterial;
  fireLights: THREE.PointLight[];
  /** Lightning flash on the sky, 0..1; set by the effects. */
  flash: { value: number };
}

const SKY_VERT = /* glsl */ `
varying vec3 vDir;
void main() {
  vDir = normalize(position);
  vec4 p = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
  gl_Position = p.xyww;
}
`;

const SKY_FRAG = /* glsl */ `
uniform float uTime, uReveal, uFlash;
uniform vec3 uFogColor;
varying vec3 vDir;
${GLSL_NOISE}
void main() {
  vec3 d = normalize(vDir);
  float h = d.y;
  // Night intro: navy and teal haze.
  vec3 darkC = mix(uFogColor * 1.6, uFogColor * 0.35, smoothstep(-0.05, 0.6, h));
  // Sunset through the haze above the roofs.
  vec3 hor = vec3(1.3, 0.26, 0.105);
  vec3 mid = vec3(0.055, 0.19, 0.32);
  vec3 zen = vec3(0.005, 0.013, 0.065);
  vec3 col = mix(hor, mid, smoothstep(0.02, 0.29, h));
  col = mix(col, zen, smoothstep(0.22, 0.72, h));
  col += vec3(1.0, 0.3, 0.08) * exp(-max(h, 0.0) * 30.0) * 0.5;
  // Clouds on a plane above.
  vec2 cuv = d.xz / (max(h, 0.0) + 0.12) * 1.4;
  cuv.y *= 1.75;
  cuv += vec2(uTime * 0.012, uTime * 0.004);
  float n = fbm(cuv);
  float n2 = fbm(cuv * 2.3 + 4.0);
  float cloud = smoothstep(0.45, 0.85, n * 0.75 + n2 * 0.35);
  float band = smoothstep(0.0, 0.08, h) * (1.0 - smoothstep(0.35, 0.8, h));
  vec3 cloudLit = mix(vec3(1.0, 0.32, 0.15), vec3(0.11, 0.41, 0.59), smoothstep(0.05, 0.4, h));
  vec3 cloudCol = mix(vec3(0.013, 0.027, 0.07), cloudLit, smoothstep(0.5, 0.95, n2));
  col = mix(col, cloudCol, cloud * band * 0.85);
  col += vec3(0.6, 0.65, 1.0) * uFlash * (cloud * band * 0.7 + 0.03);
  // Stars.
  vec2 sp = vec2(atan(d.z, d.x), asin(clamp(h, -1.0, 1.0))) * 90.0;
  float st = hash12(floor(sp));
  vec2 sf = fract(sp) - 0.5 + (vec2(hash12(floor(sp) + 7.0), hash12(floor(sp) + 13.0)) - 0.5) * 0.6;
  float star = step(0.965, st) * smoothstep(0.16, 0.02, length(sf)) * smoothstep(0.08, 0.3, h) * (1.0 - cloud * band);
  star *= 0.5 + 0.5 * sin(uTime * (2.0 + st * 6.0) + st * 40.0);
  col += vec3(star) * 0.9;
  // The moon sits behind the crown, with a warm limb and thin wisps crossing its face.
  vec3 md = normalize(vec3(0.11, 0.36, -1.0));
  float radius = length(d - md) / 0.16;
  float disc = 1.0 - smoothstep(0.991, 1.002, radius);
  vec3 moon = mix(vec3(1.0, 0.20, 0.055), vec3(0.92, 0.63, 0.33), smoothstep(0.19, 0.52, h));
  float relief = disc > 0.0 ? fbm(d.xy * 34.0) : 0.0;
  col = mix(col, moon * (1.18 - relief * 0.62), disc * (1.0 - 0.55 * cloud));
  col += vec3(1.0, 0.43, 0.13) * (0.16 * exp(-abs(radius - 1.0) * 5.0) + 0.12 * exp(-radius));
  vec3 outC = mix(darkC, col, uReveal);
  // Below the horizon fades to the fog.
  outC = mix(outC, uFogColor, smoothstep(0.02, -0.12, h));
  gl_FragColor = vec4(outC, 1.0);
}
`;

const BEAM_VERT = /* glsl */ `
varying float vV;
varying vec3 vN;
varying vec3 vView;
#include <fog_pars_vertex>
void main() {
  vV = uv.y;
  vec4 mvPosition = modelViewMatrix * vec4(position, 1.0);
  vN = normalize(normalMatrix * normal);
  vView = normalize(-mvPosition.xyz);
  gl_Position = projectionMatrix * mvPosition;
  #include <fog_vertex>
}
`;

const BEAM_FRAG = /* glsl */ `
uniform vec3 uColor;
uniform float uOn;
varying float vV;
varying vec3 vN;
varying vec3 vView;
#include <fog_pars_fragment>
void main() {
  float rim = pow(abs(dot(normalize(vN), normalize(vView))), 2.5);
  float along = pow(max(vV, 0.0), 1.6);
  gl_FragColor = vec4(uColor * rim * along * uOn, 1.0);
  // Fades in the fog as if half as far: the beams stand behind the skyline but should read as they did in front.
#if defined(USE_FOG) && defined(FOG_EXP2)
  float fd = fogDensity * vFogDepth * 0.5;
  gl_FragColor.rgb *= exp(-fd * fd);
#endif
}
`;

/** Metres of wall per sandstone tile: 8 courses of 0.62 m. */
const STONE_TILE = 5;

/** Repeats a geometry's texture `u` by `v` times, for meshes too big for one tile. */
function scaleUv(geo: THREE.BufferGeometry, u: number, v: number) {
  const uv = geo.getAttribute("uv");
  for (let i = 0; i < uv.count; i++) uv.setXY(i, uv.getX(i) * u, uv.getY(i) * v);
}

export function createEnvironment(scene: THREE.Scene): Environment {
  const group = new THREE.Group();
  const flash = { value: 0 };
  const fog = scene.fog as THREE.FogExp2;

  const sky = new THREE.ShaderMaterial({
    vertexShader: SKY_VERT,
    fragmentShader: SKY_FRAG,
    uniforms: {
      uTime: { value: 0 },
      uReveal: { value: 0 },
      uFlash: flash,
      uFogColor: { value: fog.color },
    },
    side: THREE.BackSide,
    depthWrite: false,
    fog: false,
  });
  const skyMesh = new THREE.Mesh(new THREE.SphereGeometry(600, 24, 12), sky);
  // Draw at far depth after the opaque world so covered pixels skip the sky shader.
  skyMesh.renderOrder = 10;
  skyMesh.frustumCulled = false;
  scene.add(skyMesh);

  // Broken glints on wet stones. Approximate each lamp as a vertical streak along
  // its bearing from the eye, so it tracks the viewer without a reflection pass.
  const tiles = paving();
  tiles.repeat.set(36, 36);
  const pavement = new THREE.MeshLambertMaterial({ map: tiles, color: 0x7d8ca6 });
  const wet = { value: 0 };
  pavement.onBeforeCompile = (shader) => {
    shader.uniforms.uWet = wet;
    shader.vertexShader = "varying vec3 vGround;\n" + shader.vertexShader.replace(
      "#include <begin_vertex>",
      "#include <begin_vertex>\n vGround = (modelMatrix * vec4(position, 1.0)).xyz;",
    );
    shader.fragmentShader = /* glsl */ `
      varying vec3 vGround;
      uniform float uWet;
      float gleam(vec2 source, vec2 ray, float width) {
        vec2 delta = source - vGround.xz;
        float offset = dot(delta, vec2(ray.y, -ray.x)) / width;
        return smoothstep(0.0, 3.0, dot(delta, ray)) / (1.0 + offset * offset);
      }
    ` + shader.fragmentShader.replace("#include <opaque_fragment>", /* glsl */ `
      vec2 eye = vGround.xz - cameraPosition.xz;
      vec2 ray = eye / max(length(eye), 0.001);
      float rough = texture2D(map, vMapUv * vec2(0.43, 2.8)).r;
      float slick = smoothstep(0.035, 0.13, rough) * smoothstep(0.02, 0.12, diffuseColor.b);
      float width = 0.4 + rough * 7.0;
      float fires = gleam(vec2(-30., -6.), ray, width) + gleam(vec2(30., -6.), ray, width);
      float lamps = gleam(vec2(-22., -44.), ray, width) + gleam(vec2(22., -44.), ray, width);
      vec3 glint = vec3(1., 0.25, 0.05) * fires + vec3(0.08, 0.46, 0.72) * lamps;
      glint += vec3(0.19, 0.52, 0.065) * gleam(vec2(0., 8.), ray, 5.);
      outgoingLight += uWet * glint * slick * smoothstep(1., 14., length(eye)) * 0.48;
      #include <opaque_fragment>
    `);
  };
  const ground = new THREE.Mesh(new THREE.PlaneGeometry(500, 500), pavement);
  ground.rotation.x = -Math.PI / 2;
  group.add(ground);

  // Courtyard walls and distant buildings, all sandstone boxes and domes.
  const stone = sandstone();
  const stoneMat = new THREE.MeshLambertMaterial({ map: stone, color: 0x8a7a6a });
  // The boxes take their texture from their position, one tile per STONE_TILE metres, so courses stay level and
  // the same size on every wall instead of stretching with each box's scale.
  const wallMat = stoneMat.clone();
  wallMat.onBeforeCompile = (shader) => {
    shader.vertexShader = shader.vertexShader.replace(
      "#include <uv_vertex>",
      /* glsl */ `#include <uv_vertex>
      vec3 wp = (instanceMatrix * vec4(position, 1.0)).xyz;
      vec3 an = abs(normal);
      vMapUv = (an.y > 0.5 ? wp.xz : an.x > 0.5 ? wp.zy : wp.xy) / ${STONE_TILE.toFixed(1)};`,
    );
  };
  const darkMat = new THREE.MeshLambertMaterial({ color: 0x0b0806 });
  const box = new THREE.BoxGeometry(1, 1, 1);
  const r = rng(21);
  const blocks: THREE.Matrix4[] = [];
  const holes: THREE.Matrix4[] = [];
  const m4 = (x: number, y: number, z: number, sx: number, sy: number, sz: number, ry = 0) =>
    new THREE.Matrix4().compose(
      new THREE.Vector3(x, y, z),
      new THREE.Quaternion().setFromEuler(new THREE.Euler(0, ry, 0)),
      new THREE.Vector3(sx, sy, sz),
    );
  // Back wall with crenels and dark arches.
  blocks.push(m4(0, 5, -46, 130, 10, 2.5));
  for (let x = -64; x <= 64; x += 4) blocks.push(m4(x, 10.8, -46, 2, 1.6, 2.5));
  for (const x of [-38, -22, 22, 38]) holes.push(m4(x, 3, -44.7, 6, 6, 0.4));
  // Side walls, broken in places.
  for (const s of [-1, 1]) {
    blocks.push(m4(s * 52, 4, -20, 2.5, 8, 52));
    blocks.push(m4(s * 52, 3, 18, 2.5, 6, 14));
    for (let z = -44; z <= 4; z += 4) blocks.push(m4(s * 52, 8.7, z, 2.5, 1.4, 2));
    holes.push(m4(s * 50.6, 2.8, -12, 0.4, 5.6, 5));
    // A gate tower each side of the back wall.
    blocks.push(m4(s * 30, 8, -46, 8, 16, 6));
    blocks.push(m4(s * 30, 16.6, -46, 9, 1.2, 7));
    holes.push(m4(s * 30, 11, -42.9, 2, 3.2, 0.4));
  }
  // Skyline far behind.
  for (let i = 0; i < 26; i++) {
    const x = -150 + i * 12 + r() * 6;
    const h = 8 + r() * 18;
    const w = 6 + r() * 10;
    const z = -95 - r() * 40;
    const d = 8 + r() * 6;
    // A gap where the Eiffel Tower shows through.
    if (clearOfEiffel(x, z, w / 2)) blocks.push(m4(x, h / 2, z, w, h, d));
  }
  // Domes on the skyline, each on a block of its own.
  const dome = new THREE.SphereGeometry(1, 20, 10, 0, Math.PI * 2, 0, Math.PI / 2);
  scaleUv(dome, 8, 2);
  const domes = new THREE.InstancedMesh(dome, stoneMat, 7);
  for (let i = 0; i < 7; i++) {
    const x = -110 + i * 36 + r() * 10;
    const rad = 5 + r() * 5;
    const y = 14 + r() * 10;
    const z = -110 - r() * 20;
    const clear = clearOfEiffel(x, z, rad);
    domes.setMatrixAt(i, clear ? m4(x, y, z, rad, rad * 1.1, rad) : m4(x, y, z, 0, 0, 0));
    if (clear) blocks.push(m4(x, y / 2, z, rad * 2, y, rad * 2));
  }
  group.add(domes, createQuarter());
  const wallMesh = new THREE.InstancedMesh(box, wallMat, blocks.length);
  blocks.forEach((m, i) => wallMesh.setMatrixAt(i, m));
  group.add(wallMesh);
  const holeMesh = new THREE.InstancedMesh(box, darkMat, holes.length);
  holes.forEach((m, i) => holeMesh.setMatrixAt(i, m));
  group.add(holeMesh);
  // Two slim towers far away for the skyline.
  const towerGeo = new THREE.CylinderGeometry(1.4, 1.8, 46, 10);
  scaleUv(towerGeo, 2, 9);
  const towers = new THREE.InstancedMesh(towerGeo, stoneMat, 2);
  // Left out where one would stand in front of the Eiffel Tower.
  const keep = (x: number, z: number) => (clearOfEiffel(x, z, 1.8) ? 1 : 0);
  const k0 = keep(-70, -120);
  const k1 = keep(84, -130);
  towers.setMatrixAt(0, m4(-70, 23, -120, k0, k0, k0));
  towers.setMatrixAt(1, m4(84, 20, -130, k1, 0.9 * k1, k1));
  group.add(towers);

  // Lights.
  const hemi = new THREE.HemisphereLight(0x7ea7e5, 0x38283a, 0.25);
  group.add(hemi);
  const moon = new THREE.DirectionalLight(0x8ddfff, 0.2);
  moon.position.set(40, 50, -60);
  group.add(moon);
  const sunset = new THREE.DirectionalLight(0xff8850, 0);
  sunset.position.set(-30, 12, -50);
  group.add(sunset);
  const fireLights = [-1, 1].map((s) => {
    const l = new THREE.PointLight(0xff7a2a, 0, 70, 1.2);
    l.position.set(s * 30, 9, -6);
    group.add(l);
    return l;
  });
  const front = new THREE.PointLight(0x60baff, 0, 60, 1.2);
  front.position.set(0, 16, 30);
  group.add(front);

  // Searchlights sweeping the sky from behind the skyline, so the buildings hide their bases.
  const beamGeo = new THREE.ConeGeometry(14, 280, 32, 1, true);
  beamGeo.translate(0, -140, 0);
  beamGeo.rotateX(Math.PI);
  const beams = [
    { x: -80, z: -150, c: new THREE.Color(0.3, 0.76, 1.0), ph: 0 },
    { x: -24, z: -150, c: new THREE.Color(1.0, 0.52, 0.3), ph: 1.7 },
    { x: 24, z: -150, c: new THREE.Color(0.5, 0.55, 1.0), ph: 3.1 },
    { x: 66, z: -150, c: new THREE.Color(0.3, 0.76, 1.0), ph: 4.4 },
  ].map((b) => {
    const mat = new THREE.ShaderMaterial({
      vertexShader: BEAM_VERT,
      fragmentShader: BEAM_FRAG,
      uniforms: { ...fogUniforms(), uColor: { value: b.c.multiplyScalar(0.11) }, uOn: { value: 0 } },
      blending: THREE.AdditiveBlending,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      fog: true,
    });
    const mesh = new THREE.Mesh(beamGeo, mat);
    mesh.position.set(b.x, 0, b.z);
    group.add(mesh);
    return { mesh, mat, ph: b.ph };
  });

  return {
    group,
    walls: [wallMesh, holeMesh],
    sky,
    fireLights,
    flash,
    update(f: Frame) {
      // Real time, not the slowed sim time: the slow motion's sum drifts with frame rate, and nothing here moves
      // while it runs (the beams, stars, clouds and fire light all wait for the reveal).
      const t = f.realTime;
      wet.value = f.reveal;
      sky.uniforms.uTime.value = t;
      const sweep = f.reduced ? 0.1 : 0.35;
      for (const b of beams) {
        b.mat.uniforms.uOn.value = f.reveal;
        b.mesh.rotation.z = Math.sin(t * sweep + b.ph) * 0.55;
        b.mesh.rotation.x = -0.15 + Math.sin(t * sweep * 0.7 + b.ph * 2) * 0.2;
      }
      sky.uniforms.uReveal.value = f.reveal;
      hemi.intensity = lerp(0.35, 0.7, f.reveal) + flash.value * 0.3;
      moon.intensity = lerp(0.15, 1.3, f.reveal) + flash.value * 1.0;
      sunset.intensity = lerp(0, 1.6, f.reveal);
      front.intensity = lerp(0, 54, f.reveal);
      fireLights.forEach((l, i) => {
        const flick = f.reduced ? 1 : 0.8 + 0.2 * Math.sin(t * 17 + i * 3) * Math.sin(t * 7.3 + i);
        l.intensity = f.reveal * 90 * flick;
      });
    },
  };
}
