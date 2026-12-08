// Jeff's corner of the scene: the Eiffel Tower far behind the skyline, and a baguette left on the throne's armrest that
// can be shot.
import * as THREE from "three";
import type { Frame, Part } from "./shared";
import { canvas2d, clamp, lerp, rng } from "./util";

export interface Paris extends Part {
  group: THREE.Group;
  baguette: THREE.Mesh;
  /** The tower's lights sparkle for a few seconds. */
  sparkle(): void;
  /** Knocks the baguette and returns where the round went in, or null for a miss. */
  hitBaguette(raycaster: THREE.Raycaster): THREE.Intersection | null;
  /** Scales the tower's light points with the renderer's pixel ratio. */
  setPixelRatio(pr: number): void;
}

/** Where the tower stands; the skyline leaves a gap in front of it. */
export const EIFFEL = { x: 115, z: -215, height: 100 };
const REVEAL_CAMERA = { x: 0, z: 39 };

/** True when something at (x, z), `half` wide each side, stays clear of the line from the camera to the tower. */
export function clearOfEiffel(x: number, z: number, half: number): boolean {
  if (z > REVEAL_CAMERA.z || z < EIFFEL.z) return true;
  const along = (REVEAL_CAMERA.z - z) / (REVEAL_CAMERA.z - EIFFEL.z);
  const onLine = lerp(REVEAL_CAMERA.x, EIFFEL.x, along);
  return Math.abs(x - onLine) > half + 16 * along;
}

// The tower's outline as a share of its height: the half-width narrows roughly as exp(-3.3 h) from the 125 m base
// to the top deck, then the spire.
const TW = 512;
const TH = 1024;
const BASE_Y = TH - 12;
const U = 1000; // px per tower height
const HALF0 = (62.5 / 330) * U;
const TOP_DECK = 0.84;
const halfAt = (t: number) => HALF0 * Math.exp(-3.3 * t);
const px = (t: number) => BASE_Y - t * U;

function towerTexture(): THREE.CanvasTexture {
  const [c, ctx] = canvas2d(TW, TH);
  const cx = TW / 2;
  const outline = () => {
    ctx.beginPath();
    for (let i = 0; i <= 60; i++) {
      const t = (i / 60) * TOP_DECK;
      ctx.lineTo(cx - halfAt(t), px(t));
    }
    ctx.lineTo(cx - 7, px(TOP_DECK));
    ctx.lineTo(cx - 5, px(0.93));
    ctx.lineTo(cx - 2, px(0.93));
    ctx.lineTo(cx - 1.5, px(1));
    ctx.lineTo(cx + 1.5, px(1));
    ctx.lineTo(cx + 2, px(0.93));
    ctx.lineTo(cx + 5, px(0.93));
    ctx.lineTo(cx + 7, px(TOP_DECK));
    for (let i = 60; i >= 0; i--) {
      const t = (i / 60) * TOP_DECK;
      ctx.lineTo(cx + halfAt(t), px(t));
    }
    ctx.closePath();
  };
  ctx.fillStyle = "#fff";
  outline();
  ctx.fill();

  ctx.globalCompositeOperation = "destination-out";
  // The arch between the legs, and the gap between them up to the second floor.
  ctx.beginPath();
  ctx.ellipse(cx, BASE_Y + 2, HALF0 * 0.62, 0.135 * U, 0, Math.PI, 0);
  ctx.fill();
  ctx.beginPath();
  ctx.moveTo(cx - HALF0 * 0.27, px(0.19));
  ctx.lineTo(cx + HALF0 * 0.27, px(0.19));
  ctx.lineTo(cx, px(0.35));
  ctx.closePath();
  ctx.fill();
  // Lattice: crossed struts you can see through.
  ctx.globalAlpha = 0.5;
  ctx.lineWidth = 3;
  for (let d = -TH; d < TW + TH; d += 13) {
    ctx.beginPath();
    ctx.moveTo(d, 0);
    ctx.lineTo(d + TH * 0.55, TH);
    ctx.moveTo(d, 0);
    ctx.lineTo(d - TH * 0.55, TH);
    ctx.stroke();
  }
  ctx.globalAlpha = 1;

  // Solid edges and floors on top of the lattice.
  ctx.globalCompositeOperation = "source-over";
  ctx.strokeStyle = "#fff";
  ctx.lineWidth = 5;
  outline();
  ctx.stroke();
  ctx.fillStyle = "#fff";
  for (const [t, h, grow] of [
    [0.17, 18, 1.2],
    [0.35, 12, 1.25],
    [TOP_DECK, 8, 1.6],
  ]) {
    const w = halfAt(t) * grow;
    ctx.fillRect(cx - w, px(t) - h / 2, w * 2, h);
  }
  const tex = new THREE.CanvasTexture(c);
  tex.colorSpace = THREE.SRGBColorSpace;
  tex.anisotropy = 4;
  return tex;
}

/** Points on the tower's edges and floors, in canvas pixels. */
function lightSpots(): [number, number][] {
  const r = rng(1889);
  const cx = TW / 2;
  const spots: [number, number][] = [];
  for (let i = 0; i < 140; i++) {
    const t = Math.pow(r(), 1.3) * TOP_DECK;
    const side = r() < 0.5 ? -1 : 1;
    const inset = r() * 0.25;
    spots.push([cx + side * halfAt(t) * (1 - inset), px(t)]);
  }
  for (const [t, n, grow] of [
    [0.17, 26, 1.2],
    [0.35, 18, 1.25],
    [TOP_DECK, 8, 1.6],
  ]) {
    for (let i = 0; i < n; i++) spots.push([cx + (i / (n - 1) - 0.5) * 2 * halfAt(t) * grow, px(t)]);
  }
  for (let i = 0; i < 12; i++) spots.push([cx + (r() - 0.5) * 6, px(TOP_DECK + (i / 12) * (1 - TOP_DECK))]);
  return spots;
}

const LIGHT_VERT = /* glsl */ `
attribute float aSeed;
uniform float uPx;
varying float vSeed;
void main() {
  vSeed = aSeed;
  vec4 mv = modelViewMatrix * vec4(position, 1.0);
  gl_PointSize = uPx * 1500.0 / -mv.z;
  gl_Position = projectionMatrix * mv;
}
`;

const LIGHT_FRAG = /* glsl */ `
uniform float uTime, uOn, uSparkle;
varying float vSeed;
void main() {
  float d = length(gl_PointCoord - 0.5);
  float dot = smoothstep(0.5, 0.0, d);
  float shimmer = 0.75 + 0.25 * sin(uTime * (1.5 + vSeed * 2.0) + vSeed * 40.0);
  vec3 col = vec3(1.0, 0.62, 0.22) * shimmer * 2.2;
  // The sparkle: each light strobes white at random.
  float flick = step(0.82, fract(sin(vSeed * 91.7 + floor(uTime * 14.0 + vSeed * 3.0) * 12.9898) * 43758.5453));
  col += vec3(2.6, 2.5, 2.3) * flick * uSparkle;
  gl_FragColor = vec4(col * dot * uOn, 1.0);
}
`;

const BEACON_VERT = /* glsl */ `
varying float vV;
void main() {
  vV = uv.y;
  gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
}
`;

const BEACON_FRAG = /* glsl */ `
uniform float uOn;
varying float vV;
void main() {
  gl_FragColor = vec4(vec3(1.0, 0.85, 0.55) * pow(vV, 2.2) * 0.32 * uOn, 1.0);
}
`;

function crustTexture(): THREE.CanvasTexture {
  const W = 256;
  const H = 1024;
  const [c, ctx] = canvas2d(W, H);
  // Around the loaf: pale underneath (the edges of the canvas), deep gold on top (the middle).
  const g = ctx.createLinearGradient(0, 0, W, 0);
  g.addColorStop(0, "#e6c287");
  g.addColorStop(0.3, "#d99a48");
  g.addColorStop(0.5, "#b8661f");
  g.addColorStop(0.7, "#d99a48");
  g.addColorStop(1, "#e6c287");
  ctx.fillStyle = g;
  ctx.fillRect(0, 0, W, H);
  const r = rng(75);
  for (let i = 0; i < 2600; i++) {
    ctx.fillStyle = r() < 0.5 ? "rgba(90,40,10,0.18)" : "rgba(255,235,190,0.14)";
    ctx.fillRect(r() * W, r() * H, 1 + r() * 3, 1 + r() * 3);
  }
  // Five cuts across the top, opened up pale.
  for (let i = 0; i < 5; i++) {
    const y = H * (0.2 + i * 0.15);
    ctx.save();
    ctx.translate(W / 2, y);
    ctx.rotate(-0.6);
    ctx.fillStyle = "#5e2a08";
    ctx.beginPath();
    ctx.ellipse(6, 4, 62, 60, 0, 0, Math.PI * 2);
    ctx.fill();
    ctx.fillStyle = "#f7e4b4";
    ctx.beginPath();
    ctx.ellipse(0, 0, 54, 46, 0, 0, Math.PI * 2);
    ctx.fill();
    ctx.restore();
  }
  const tex = new THREE.CanvasTexture(c);
  tex.colorSpace = THREE.SRGBColorSpace;
  tex.wrapS = THREE.RepeatWrapping;
  tex.offset.x = 0.5; // the canvas's middle on the loaf's +z side, turned to face up
  return tex;
}

export function createParis(): Paris {
  const group = new THREE.Group();

  // The tower: a flat silhouette facing the reveal camera, darker than any sky behind it.
  const tower = new THREE.Group();
  tower.position.set(EIFFEL.x, 0, EIFFEL.z);
  tower.rotation.y = Math.atan2(REVEAL_CAMERA.x - EIFFEL.x, REVEAL_CAMERA.z - EIFFEL.z);
  group.add(tower);
  const k = EIFFEL.height / U;
  const planeH = TH * k;
  const planeW = TW * k;
  const silhouette = new THREE.Mesh(
    new THREE.PlaneGeometry(planeW, planeH),
    new THREE.MeshBasicMaterial({ map: towerTexture(), color: 0x07030c, transparent: true, depthWrite: false, fog: false }),
  );
  silhouette.position.y = planeH / 2;
  silhouette.renderOrder = -5;
  tower.add(silhouette);

  const spots = lightSpots();
  const pos = new Float32Array(spots.length * 3);
  const seeds = new Float32Array(spots.length);
  const sr = rng(7);
  spots.forEach(([x, y], i) => {
    pos[i * 3] = (x - TW / 2) * k;
    pos[i * 3 + 1] = (TH - y) * k;
    pos[i * 3 + 2] = 0.2;
    seeds[i] = sr();
  });
  const lightGeo = new THREE.BufferGeometry();
  lightGeo.setAttribute("position", new THREE.BufferAttribute(pos, 3));
  lightGeo.setAttribute("aSeed", new THREE.BufferAttribute(seeds, 1));
  const lightMat = new THREE.ShaderMaterial({
    vertexShader: LIGHT_VERT,
    fragmentShader: LIGHT_FRAG,
    uniforms: { uTime: { value: 0 }, uOn: { value: 0 }, uSparkle: { value: 0 }, uPx: { value: 1 } },
    blending: THREE.AdditiveBlending,
    transparent: true,
    depthWrite: false,
    fog: false,
  });
  const lights = new THREE.Points(lightGeo, lightMat);
  lights.renderOrder = -4;
  tower.add(lights);

  // The beacon on top: two beams turning slowly.
  const beaconMat = new THREE.ShaderMaterial({
    vertexShader: BEACON_VERT,
    fragmentShader: BEACON_FRAG,
    uniforms: { uOn: { value: 0 } },
    blending: THREE.AdditiveBlending,
    transparent: true,
    depthWrite: false,
    side: THREE.DoubleSide,
    fog: false,
  });
  const beamGeo = new THREE.ConeGeometry(4, 110, 20, 1, true);
  beamGeo.translate(0, -55, 0);
  beamGeo.rotateZ(Math.PI / 2); // tip at the beacon, opening outward along +x
  const beacon = new THREE.Group();
  beacon.position.y = EIFFEL.height * 0.95;
  for (const turn of [0, Math.PI]) {
    const beam = new THREE.Mesh(beamGeo, beaconMat);
    beam.rotation.y = turn;
    beam.rotation.z = -0.06;
    beacon.add(beam);
  }
  tower.add(beacon);

  // The baguette, across the top of the throne's right arm, sticking out toward the camera.
  const R = 0.6;
  const LEN = 8.6;
  const geo = new THREE.CapsuleGeometry(R, LEN - 2 * R, 8, 20);
  const p = geo.attributes.position as THREE.BufferAttribute;
  for (let i = 0; i < p.count; i++) {
    // Pointed ends.
    const taper = 1 - 0.42 * Math.pow(Math.abs(p.getY(i)) / (LEN / 2), 4);
    p.setXYZ(i, p.getX(i) * taper, p.getY(i), p.getZ(i) * taper * 0.86);
  }
  geo.computeVertexNormals();
  // It lights itself a little, so the monitors' green doesn't turn it into a cucumber.
  const crust = crustTexture();
  const baguette = new THREE.Mesh(
    geo,
    new THREE.MeshLambertMaterial({ map: crust, color: 0xffffff, emissive: 0x8a6a50, emissiveMap: crust }),
  );
  const centre = new THREE.Vector3(6.9, 11.3 + R, 1.4);
  const along = new THREE.Vector3(1, 0.12, 0.8).normalize();
  const up = new THREE.Vector3(0, 0.25, 1).normalize(); // the cuts face up and toward the camera
  const face = up.addScaledVector(along, -up.dot(along)).normalize();
  const side = new THREE.Vector3().crossVectors(along, face);
  const rest = new THREE.Quaternion().setFromRotationMatrix(new THREE.Matrix4().makeBasis(side, along, face));
  // It see-saws on the monitor when shot.
  const pivot = new THREE.Group();
  pivot.position.copy(centre);
  pivot.quaternion.copy(rest);
  pivot.add(baguette);
  group.add(pivot);
  const wobbleAxis = new THREE.Vector3(1, 0, 0); // the loaf's own side axis
  const wobbleQ = new THREE.Quaternion();
  let wobble = 0;
  let wobbleV = 0;

  let sparkleLeft = 0;
  let nextSparkle = 25;

  return {
    group,
    baguette,
    sparkle() {
      sparkleLeft = 6;
    },
    hitBaguette(raycaster) {
      const hit = raycaster.intersectObject(baguette, false)[0];
      if (!hit) return null;
      wobbleV += 2.4 * (Math.random() < 0.5 ? -1 : 1);
      return hit;
    },
    setPixelRatio(pr: number) {
      lightMat.uniforms.uPx.value = pr;
    },
    update(f: Frame) {
      lightMat.uniforms.uTime.value = f.realTime;
      lightMat.uniforms.uOn.value = f.reveal;
      beaconMat.uniforms.uOn.value = f.reveal;
      beacon.rotation.y = f.realTime * (f.reduced ? 0.1 : 0.45);
      // A sparkle now and then, as on the hour in Paris; not with reduced motion.
      if (f.reveal > 0.9 && !f.reduced) {
        nextSparkle -= f.realDt;
        if (nextSparkle <= 0) {
          sparkleLeft = 6;
          nextSparkle = 45;
        }
      }
      sparkleLeft = Math.max(0, sparkleLeft - f.realDt);
      lightMat.uniforms.uSparkle.value = f.reduced ? 0 : clamp(sparkleLeft, 0, 1) * clamp(6 - sparkleLeft, 0, 1);
      // The baguette rocks back and settles: a damped spring.
      const dt = Math.min(f.realDt, 0.05);
      wobbleV += (-60 * wobble - 6 * wobbleV) * dt;
      wobble = clamp(wobble + wobbleV * dt, -0.18, 0.18);
      pivot.quaternion.copy(rest).multiply(wobbleQ.setFromAxisAngle(wobbleAxis, wobble));
    },
  };
}
