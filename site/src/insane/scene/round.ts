// One pop-up CRT at a time. Only offer targets the player can see and hit from the current view.
import * as THREE from "three";
import type { Part } from "./shared";
import { FIRES } from "./fx";
import type { Rect, Tower } from "./tower";
import { crtBox, type Props } from "./props";
import { canvas2d, rng } from "./util";

/** Scene units per CS unit: a crate is 64 u. */
export const UNIT = 1 / 25;
/** The spawn, beside cover, at CS2's standing eye height of 64 u. */
export const EYE = { x: 0, y: 64 * UNIT, z: 36 };
/** Where the player can walk: inside the courtyard walls, and not far past the spawn. */
export const BOUNDS: Rect = { x0: -50, x1: 50, z0: -43.5, z1: 44 };

const HEAD = 2.43;
const CHEST = 1.55;
const RISE = 0.18; // s to pop up or down
const FALL = 0.4;
const UP_FOR = 3.2; // s a cutout stays up if not shot
const REACTION = 0.9; // s of seeing the player before the first shot
const INTERVAL = 0.75; // s between its shots after that
const HIT_CHANCE = 0.5;

export interface RoundHit {
  kind: "enemy" | "cover";
  head: boolean;
  point: THREE.Vector3;
  normal: THREE.Vector3;
  distance: number;
}

export interface RoundPart extends Part {
  group: THREE.Group;
  target(): THREE.Vector3 | null;
  /** "live" pops cutouts up, "paused" freezes everything, "off" sends them down. */
  setState(state: "live" | "paused" | "off", rush?: boolean): void;
  hitTest(raycaster: THREE.Raycaster): RoundHit | null;
  kill(): void;
  /** Ground plans of the cover, to walk into. */
  footprints(): Rect[];
}

type State = "down" | "rising" | "up" | "lowering" | "dead";

function bodyTexture() {
  const [c, g] = canvas2d(256, 400);
  g.fillStyle = "#e33419";
  g.strokeStyle = "#fff196";
  g.lineWidth = 13;
  g.lineJoin = "round";
  // Shoulders, torso, legs apart, and a rifle held across.
  g.beginPath();
  g.moveTo(70, 20);
  g.lineTo(186, 20);
  g.lineTo(212, 60);
  g.lineTo(206, 190);
  g.lineTo(180, 196);
  g.lineTo(178, 230);
  g.lineTo(196, 392);
  g.lineTo(146, 392);
  g.lineTo(128, 262);
  g.lineTo(110, 392);
  g.lineTo(60, 392);
  g.lineTo(78, 230);
  g.lineTo(76, 196);
  g.lineTo(50, 190);
  g.lineTo(44, 60);
  g.closePath();
  g.fill();
  g.stroke();
  // Printed plywood with a cream edge, grain and double registration rings.
  g.save();
  g.clip();
  const random = rng(12);
  for (let i = 0; i < 160; i++) {
    g.fillStyle = i % 2 ? "#27130e33" : "#ffd79c33";
    g.fillRect(random() * 256, random() * 400, 1 + random() * 3, 12 + random() * 58);
  }
  g.fillStyle = "#ffe4a3";
  g.fillRect(44, 58, 31, 16);
  g.fillRect(181, 58, 31, 16);
  g.fillRect(64, 190, 130, 10);
  g.restore();
  g.fillStyle = "#16150f";
  g.fillRect(20, 112, 216, 18);
  g.fillRect(150, 128, 18, 34);
  g.fillRect(96, 128, 14, 26);
  // A target ring on the chest.
  g.strokeStyle = "#ffdfad";
  g.lineWidth = 9;
  g.fillStyle = "#de3828";
  g.beginPath();
  g.arc(128, 76, 35, 0, Math.PI * 2);
  g.fill();
  g.stroke();
  g.lineWidth = 6;
  g.beginPath();
  g.arc(128, 76, 15, 0, Math.PI * 2);
  g.stroke();
  const t = new THREE.CanvasTexture(c);
  t.colorSpace = THREE.SRGBColorSpace;
  t.anisotropy = 4;
  // Three's plane raycast ignores alphaTest. Cache the painted mask so empty corners miss.
  const pixels = g.getImageData(0, 0, c.width, c.height).data;
  const opaque = (uv: THREE.Vector2) => {
    const x = Math.min(c.width - 1, Math.floor(uv.x * c.width));
    const y = Math.min(c.height - 1, Math.floor((1 - uv.y) * c.height));
    return pixels[(y * c.width + x) * 4 + 3] >= 128;
  };
  return { map: t, opaque };
}

function screenTexture(dead: boolean): THREE.CanvasTexture {
  const [c, g] = canvas2d(128, 96);
  g.fillStyle = dead ? "#050505" : "#f12812";
  g.fillRect(0, 0, 128, 96);
  if (!dead) {
    g.fillStyle = "#ffffda";
    // Two slanted eyes and a flat mouth.
    g.beginPath();
    g.moveTo(26, 30);
    g.lineTo(56, 40);
    g.lineTo(54, 50);
    g.lineTo(26, 42);
    g.fill();
    g.beginPath();
    g.moveTo(102, 30);
    g.lineTo(72, 40);
    g.lineTo(74, 50);
    g.lineTo(102, 42);
    g.fill();
    g.fillRect(40, 66, 48, 7);
    g.fillStyle = "rgba(255, 255, 255, 0.06)";
    for (let y = 0; y < 96; y += 4) g.fillRect(0, y, 128, 1);
  } else {
    g.strokeStyle = "#cfd8d8";
    g.lineWidth = 2;
    g.beginPath();
    g.moveTo(64, 48);
    g.lineTo(18, 10);
    g.moveTo(64, 48);
    g.lineTo(120, 30);
    g.moveTo(64, 48);
    g.lineTo(40, 92);
    g.moveTo(64, 48);
    g.lineTo(100, 90);
    g.stroke();
  }
  const t = new THREE.CanvasTexture(c);
  t.colorSpace = THREE.SRGBColorSpace;
  return t;
}

export function createRound(
  props: Props,
  tower: Pick<Tower, "solids" | "monitors" | "footprints">,
  obstacles: THREE.Object3D[],
  onFire: (from: THREE.Vector3, to: THREE.Vector3, hit: boolean) => void,
): RoundPart {
  const group = new THREE.Group();

  // Cover: a wooden crate with a metal one on top, a short strafe to the left.
  const box = new THREE.BoxGeometry(1, 1, 1);
  const wood = new THREE.Mesh(box, props.crates.wood);
  wood.scale.setScalar(2);
  wood.position.set(-2.2, 1, EYE.z - 5.5);
  const metal = new THREE.Mesh(box, props.crates.metal);
  metal.scale.setScalar(1.6);
  metal.position.set(-2.1, 2.8, EYE.z - 5.6);
  metal.rotation.y = 0.08;
  const cover = [wood, metal];
  group.add(wood, metal);
  props.shade(wood.position.x, wood.position.z, wood.scale.x);
  // A dim warm light over the player's shoulder: the scene's lights are all far off or above.
  const lamp = new THREE.PointLight(0xffc890, 60, 40, 1.6);
  lamp.position.set(-2, 5, EYE.z + 2);
  group.add(lamp);

  const bodyGeo = new THREE.PlaneGeometry(1.3, 2.03);
  bodyGeo.translate(0, 1.015, 0);
  const { map, opaque } = bodyTexture();
  const body = new THREE.Mesh(bodyGeo, new THREE.MeshBasicMaterial({ map, alphaTest: 0.5, side: THREE.DoubleSide }));
  const head = new THREE.Mesh(
    crtBox(1, 0.8, 0.85),
    new THREE.MeshLambertMaterial({ map: props.casing, color: 0xffc340, emissive: 0xf58a16, emissiveIntensity: 0.75 }),
  );
  head.position.set(0, HEAD, -0.1);
  const liveScreen = new THREE.MeshBasicMaterial({ map: screenTexture(false) });
  const deadScreen = new THREE.MeshBasicMaterial({ map: screenTexture(true) });
  const screen = new THREE.Mesh(new THREE.PlaneGeometry(0.78, 0.58), liveScreen);
  screen.position.set(0, HEAD, 0.33);

  // A depth-tested chevron, kept out of the hitbox. It turns red as the cutout reacts.
  const shape = new THREE.Shape();
  shape.moveTo(-0.49, 0.35);
  shape.lineTo(0, 0.11);
  shape.lineTo(0.49, 0.35);
  shape.lineTo(0.49, 0.1);
  shape.lineTo(0, -0.17);
  shape.lineTo(-0.49, 0.1);
  const cue = new THREE.Mesh(new THREE.ShapeGeometry(shape), new THREE.MeshBasicMaterial());
  cue.position.y = 3.32;
  const root = new THREE.Group();
  root.name = "cutout";
  const tilt = new THREE.Group();
  tilt.add(body, head, screen);
  root.add(tilt, cue);
  root.visible = false;
  group.add(root);

  const solid = [...cover, ...tower.solids, ...tower.monitors, ...obstacles];
  const targets = [...solid, body, head, screen];
  const sight = new THREE.Raycaster();
  const direction = new THREE.Vector3();
  const face = new THREE.Vector3();
  const chest = new THREE.Vector3();
  const point = new THREE.Vector3();
  const projected = new THREE.Vector3();
  const right = new THREE.Vector3();
  const rand = (a: number, b: number) => a + Math.random() * (b - a);
  let rush = false;
  let cleared = 0;
  let live = false;
  let paused = false;
  let state: State = "down";
  let elapsed = 0;
  let seen = 0;
  let hidden = 0;
  let shots = 0;
  let next = 0;
  let floor: Rect[] = [];

  function footprints() {
    const crates = cover.map((m) => {
      const b = new THREE.Box3().setFromObject(m);
      return { x0: b.min.x, x1: b.max.x, z0: b.min.z, z1: b.max.z };
    });
    const fires = FIRES.map(([x, z, r]) => ({ x0: x - r, x1: x + r, z0: z - r, z1: z + r }));
    return [...crates, ...tower.footprints(), ...fires];
  }

  function obstruction(from: THREE.Vector3, to: THREE.Vector3) {
    direction.subVectors(to, from);
    sight.far = direction.length();
    sight.set(from, direction.normalize());
    return sight.intersectObjects(solid, false)[0];
  }

  function visible(camera: THREE.PerspectiveCamera, target: THREE.Vector3, margin: number) {
    projected.copy(target).project(camera);
    return Math.abs(projected.x) < margin && Math.abs(projected.y) < margin &&
      projected.z >= -1 && projected.z <= 1 && !obstruction(camera.position, target);
  }

  function clearFloor(x: number, z: number) {
    const pad = 0.8;
    if (x < BOUNDS.x0 + pad || x > BOUNDS.x1 - pad || z < BOUNDS.z0 + pad || z > BOUNDS.z1 - pad) return false;
    return !floor.some((r) => x > r.x0 - pad && x < r.x1 + pad && z > r.z0 - pad && z < r.z1 + pad);
  }

  // Sample both sides of the actual view. Leave room behind each spot for the cutout to unfold.
  // If the player faces a wall, try again shortly instead of wasting a whole turn behind it.
  function spawn(camera: THREE.PerspectiveCamera) {
    const eye = camera.position;
    const yaw = camera.rotation.y;
    const half = Math.atan(1 / camera.projectionMatrix.elements[0]);
    const side = Math.random() < 0.5 ? 1 : -1;
    for (let i = 0; i < 24; i++) {
      const angle = yaw + (i % 2 ? side : -side) * half * rand(0.12, 0.73);
      const dx = -Math.sin(angle);
      const dz = -Math.cos(angle);
      const distance = rand(10, 24);
      const x = eye.x + dx * distance;
      const z = eye.z + dz * distance;
      if (i < 16 && root.position.distanceToSquared(point.set(x, 0, z)) < 25) continue;
      if (!clearFloor(x, z) || !clearFloor(x + dx * 1.5, z + dz * 1.5) || !clearFloor(x + dx * 2.9, z + dz * 2.9)) continue;
      if (!visible(camera, point.set(x, HEAD, z), 0.8) || !visible(camera, point.set(x, 0.7, z), 0.9)) continue;
      // Reject thin slivers of visibility at a corner.
      if (
        !visible(camera, point.set(x, CHEST, z), 0.86) ||
        !visible(camera, point.set(x - dz * 0.5, CHEST, z + dx * 0.5), 0.86) ||
        !visible(camera, point.set(x + dz * 0.5, CHEST, z - dx * 0.5), 0.86)
      ) continue;
      root.position.set(x, 0, z);
      screen.material = liveScreen;
      state = "rising";
      elapsed = seen = hidden = shots = 0;
      return true;
    }
    return false;
  }

  function react(camera: THREE.PerspectiveCamera, dt: number) {
    screen.getWorldPosition(face);
    chest.copy(root.position).setY(CHEST);
    if (!visible(camera, face, 0.94) || !visible(camera, chest, 0.94)) {
      seen = shots = 0;
      hidden += dt;
      return;
    }
    hidden = 0;
    seen += dt;
    if (seen < REACTION + shots * INTERVAL) return;
    shots++;
    const hit = Math.random() < HIT_CHANCE;
    right.setFromMatrixColumn(camera.matrixWorld, 0);
    point.copy(camera.position).addScaledVector(right, (hit ? 0.15 : 1.2) * (Math.random() < 0.5 ? -1 : 1));
    point.y -= hit ? 0.3 : rand(-0.5, 0.5);
    // Trace the exact path drawn, including misses and offsets near the edge of cover.
    const block = obstruction(chest, point);
    onFire(chest, block ? block.point : point, hit && !block);
  }

  return {
    group,
    footprints,
    target() {
      return live && (state === "up" || state === "rising") ? root.position : null;
    },
    setState(mode, fast) {
      paused = mode === "paused";
      if (paused) return;
      if (mode === "live" && !live) {
        rush = !!fast;
        cleared = 0;
        floor = footprints();
        state = "down";
        root.visible = false;
        next = 0.75;
      }
      live = mode === "live";
      if (!live && (state === "rising" || state === "up")) {
        state = "lowering";
        elapsed = 0;
      }
    },
    hitTest(raycaster) {
      const standing = state === "up" || (state === "rising" && elapsed > RISE * 0.6);
      const hit = raycaster.intersectObjects(standing ? targets : solid, false)
        .find((h) => h.object !== body || (h.uv && opaque(h.uv)));
      // Let the tower handle the impact and break the screen.
      if (!hit || tower.monitors.includes(hit.object)) return null;
      const normal = hit.face ? hit.face.normal.clone().transformDirection(hit.object.matrixWorld) : new THREE.Vector3(0, 0, 1);
      const enemy = hit.object === body || hit.object === head || hit.object === screen;
      return { kind: enemy ? "enemy" : "cover", head: enemy && hit.object !== body, point: hit.point, normal, distance: hit.distance };
    },
    kill() {
      cleared++;
      state = "dead";
      elapsed = 0;
      screen.material = deadScreen;
      cue.visible = false;
    },
    update({ camera, dt }) {
      if (paused) return;
      lamp.position.copy(camera.position).add(point.set(-2, 2.5, 2));
      if (state === "down") {
        if (!live) return;
        next -= dt;
        if (next > 0) return;
        if (!spawn(camera)) {
          next = 0.15;
          return;
        }
      }
      elapsed += dt;
      root.rotation.y = Math.atan2(camera.position.x - root.position.x, camera.position.z - root.position.z);
      let up = 1;
      switch (state) {
        case "rising":
          up = Math.min(1, elapsed / RISE);
          if (up === 1) {
            state = "up";
            elapsed = 0;
          }
          break;
        case "up":
          react(camera, dt);
          if (elapsed >= (rush ? Math.max(1.45, UP_FOR - cleared * 0.15) : UP_FOR) || hidden >= 1.2) {
            state = "lowering";
            elapsed = 0;
          }
          break;
        case "lowering":
          up = 1 - Math.min(1, elapsed / RISE);
          if (!up) {
            state = "down";
            next = rush ? 0.4 : rand(0.35, 0.65);
          }
          break;
        case "dead": {
          // Finish the fall before reusing this cutout, even at Score Rush's fastest pace.
          const duration = rush ? Math.max(0.35, 0.75 - cleared * 0.04) : FALL + 0.25;
          const t = (elapsed / duration) * (FALL + 0.25);
          const k = Math.min(1, t / FALL);
          up = 1 - k * k + Math.sin(Math.max(0, (t - FALL) / 0.25) * Math.PI) * 0.06;
          if (elapsed >= duration) {
            state = "down";
            next = rush ? 0 : rand(0.35, 0.65);
          }
          break;
        }
      }
      root.visible = state !== "down";
      tilt.rotation.x = -(1 - up) * (Math.PI / 2);
      cue.visible = state === "up" && hidden === 0;
      cue.material.color.setHex(seen >= REACTION + shots * INTERVAL - 0.32 ? 0xff2810 : 0xffec66);
    },
  };
}
