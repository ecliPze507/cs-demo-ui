// Round mode (?mode=round): a crate stack at the spawn, and plywood cutouts with CRT heads that pop up around the
// courtyard, one at a time. A cutout fires once it and the player have seen each other for its reaction time: it is
// on the player's screen and no crate is between them. One behind the player's back holds its fire.
import * as THREE from "three";
import { crtBox, type Props } from "./props";
import type { Frame, Part } from "./shared";
import type { Rect } from "./tower";
import { canvas2d, rng } from "./util";

/** Scene units per CS unit: a crate is 64 u. */
export const UNIT = 1 / 25;
/** The spawn, behind the cover, at CS2's standing eye height of 64 u. */
export const EYE = { x: 0, y: 64 * UNIT, z: 36 };
/** Where the player can walk: inside the courtyard walls, and not far past the spawn. */
export const BOUNDS: Rect = { x0: -50, x1: 50, z0: -43.5, z1: 44 };

// The first nine hide behind the spawn's cover and show after a short peek; the rest are round the throne.
const SPOTS: [number, number][] = [
  [-1.2, 24],
  [1.2, 24],
  [0, 18],
  [-1.8, 18],
  [1.8, 18],
  [-2.6, 12],
  [2.6, 12],
  [-4, 11],
  [4, 11],
  [-16, 12],
  [16, 12],
  [-26, 4],
  [26, 4],
  [-12, -9],
  [12, -9],
  [0, -12],
];
const NEAREST = 8; // a cutout never pops up closer than this to the player
const RISE = 0.18; // s to pop up or down
const FALL = 0.4;
const UP_FOR = 3.2; // s a cutout stays up if not shot
const REACTION = 0.65; // s of seeing the player before the first shot
const INTERVAL = 0.55; // s between its shots after that
const HIT_CHANCE = 0.5;
const GAP = [0.7, 1.4]; // s before the next one

export interface RoundHit {
  kind: "enemy" | "cover";
  index: number;
  head: boolean;
  point: THREE.Vector3;
  normal: THREE.Vector3;
  distance: number;
}

export interface RoundPart extends Part {
  group: THREE.Group;
  /** "live" pops cutouts up, "paused" freezes everything, "off" sends them down. */
  target(): THREE.Vector3 | null;
  setState(state: "live" | "paused" | "off", rush?: boolean): void;
  hitTest(raycaster: THREE.Raycaster): RoundHit | null;
  kill(index: number): void;
  /** Ground plans of the cover, to walk into. */
  footprints(): Rect[];
}

interface Cutout {
  root: THREE.Group;
  tilt: THREE.Group;
  head: THREE.Mesh;
  body: THREE.Mesh;
  screen: THREE.Mesh;
  state: "down" | "rising" | "up" | "lowering" | "dead";
  t: number;
  seen: number;
  shots: number;
}

function bodyTexture(): THREE.CanvasTexture {
  const [c, g] = canvas2d(256, 400);
  const paint = g.createLinearGradient(0, 0, 0, 400);
  paint.addColorStop(0, "#a56132");
  paint.addColorStop(0.5, "#754126");
  paint.addColorStop(1, "#372626");
  g.fillStyle = paint;
  g.strokeStyle = "#f8dfa1";
  g.lineWidth = 6;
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
  return t;
}

function screenTexture(dead: boolean): THREE.CanvasTexture {
  const [c, g] = canvas2d(128, 96);
  g.fillStyle = dead ? "#050505" : "#2a0606";
  g.fillRect(0, 0, 128, 96);
  if (!dead) {
    const glass = g.createRadialGradient(64, 47, 5, 64, 47, 72);
    glass.addColorStop(0, "#89211c");
    glass.addColorStop(1, "#10070b");
    g.fillStyle = glass;
    g.fillRect(0, 0, 128, 96);
    g.shadowColor = "#ff3015";
    g.shadowBlur = 9;
    g.fillStyle = "#ff9575";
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
    g.shadowBlur = 0;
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

/** `blockers`: what else stops a round or a line of sight, the throne's crates. */
export function createRound(props: Props, blockers: THREE.Object3D[], onFire: (from: THREE.Vector3, hit: boolean) => void): RoundPart {
  const group = new THREE.Group();

  // Cover: a wooden crate with a metal one on top, in front of the eye, the metal one taller than the eye.
  const box = new THREE.BoxGeometry(1, 1, 1);
  const wood = new THREE.Mesh(box, props.crates.wood);
  wood.scale.setScalar(2);
  wood.position.set(0, 1, EYE.z - 5.5);
  const metal = new THREE.Mesh(box, props.crates.metal);
  metal.scale.setScalar(1.6);
  metal.position.set(0.1, 2.8, EYE.z - 5.6);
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
  const bodyMat = new THREE.MeshLambertMaterial({ map: bodyTexture(), alphaTest: 0.5, side: THREE.DoubleSide });
  const headGeo = crtBox(1, 0.8, 0.85);
  const headMat = new THREE.MeshLambertMaterial({ map: props.casing, color: 0xe9dfbd });
  const screenGeo = new THREE.PlaneGeometry(0.78, 0.58);
  const liveScreen = new THREE.MeshBasicMaterial({ map: screenTexture(false), color: new THREE.Color(1.6, 1.6, 1.6) });
  const deadScreen = new THREE.MeshBasicMaterial({ map: screenTexture(true) });

  const cutouts: Cutout[] = SPOTS.map(([x, z]) => {
    const root = new THREE.Group();
    root.position.set(x, 0, z);
    const tilt = new THREE.Group();
    const body = new THREE.Mesh(bodyGeo, bodyMat);
    const head = new THREE.Mesh(headGeo, headMat);
    head.position.set(0, 2.43, -0.1);
    const screen = new THREE.Mesh(screenGeo, liveScreen);
    screen.position.set(0, 2.43, 0.33);
    tilt.add(body, head, screen);
    root.add(tilt);
    root.visible = false;
    group.add(root);
    return { root, tilt, head, body, screen, state: "down", t: 0, seen: 0, shots: 0 };
  });

  let rush = false;
  let cleared = 0;
  let live = false;
  let paused = false;
  let next = 1.2;
  let last = -1;
  const solid = [...cover, ...blockers];
  const sight = new THREE.Raycaster();
  const from = new THREE.Vector3();
  const to = new THREE.Vector3();
  const spot = new THREE.Vector3();
  const frustum = new THREE.Frustum();
  const viewProj = new THREE.Matrix4();
  const rand = (a: number, b: number) => a + Math.random() * (b - a);

  function seesPlayer(c: Cutout, eye: THREE.Vector3): boolean {
    c.head.getWorldPosition(from);
    if (!frustum.containsPoint(from)) return false;
    to.copy(eye).sub(from);
    const dist = to.length();
    sight.set(from, to.normalize());
    sight.far = dist;
    return sight.intersectObjects(solid, false).length === 0;
  }

  function pickSpot(eye: THREE.Vector3): number {
    const free = cutouts
      .map((_, i) => i)
      .filter((i) => i !== last && cutouts[i].root.getWorldPosition(spot).setY(eye.y).distanceTo(eye) >= NEAREST);
    return free.length ? free[Math.floor(Math.random() * free.length)] : -1;
  }

  function lower(c: Cutout) {
    c.state = "lowering";
    c.t = 0;
  }

  return {
    group,
    target() {
      const c = cutouts[last];
      return live && (c?.state === "up" || c?.state === "rising") ? c.root.getWorldPosition(spot) : null;
    },
    setState(state, fast) {
      paused = state === "paused";
      if (paused) return;
      const wasLive = live;
      live = state === "live";
      if (live && !wasLive) {
        rush = !!fast;
        cleared = 0;
        next = 0.75;
        for (const c of cutouts) {
          c.state = "down";
          c.root.visible = false;
          c.screen.material = liveScreen;
        }
      }
      if (!live) for (const c of cutouts) if (c.state === "rising" || c.state === "up") lower(c);
    },
    footprints() {
      return cover.map((m) => {
        const b = new THREE.Box3().setFromObject(m);
        return { x0: b.min.x, x1: b.max.x, z0: b.min.z, z1: b.max.z };
      });
    },
    hitTest(raycaster) {
      const targets: THREE.Object3D[] = [...solid];
      for (const c of cutouts) {
        const standing = c.state === "up" || (c.state === "rising" && c.t > RISE * 0.6);
        if (standing) targets.push(c.body, c.head, c.screen);
      }
      const hit = raycaster.intersectObjects(targets, false)[0];
      if (!hit) return null;
      const normal = hit.face ? hit.face.normal.clone().transformDirection(hit.object.matrixWorld) : new THREE.Vector3(0, 0, 1);
      const index = cutouts.findIndex((c) => c.body === hit.object || c.head === hit.object || c.screen === hit.object);
      if (index < 0) return { kind: "cover", index: -1, head: false, point: hit.point.clone(), normal, distance: hit.distance };
      const c = cutouts[index];
      return { kind: "enemy", index, head: hit.object !== c.body, point: hit.point.clone(), normal, distance: hit.distance };
    },
    kill(index) {
      const c = cutouts[index];
      if (!c || c.state === "dead") return;
      c.state = "dead";
      c.t = 0;
      c.screen.material = deadScreen;
      cleared++;
      next = rush ? Math.max(0.35, 0.75 - cleared * 0.04) : rand(GAP[0], GAP[1]);
    },
    update(f: Frame) {
      if (paused) return;
      const dt = f.dt;
      const eye = f.camera.position;
      viewProj.multiplyMatrices(f.camera.projectionMatrix, f.camera.matrixWorldInverse);
      frustum.setFromProjectionMatrix(viewProj);
      lamp.position.set(eye.x - 2, eye.y + 2.5, eye.z + 2);
      let active = false;
      for (const c of cutouts) {
        if (c.state === "down") continue;
        c.t += dt;
        // Face the player.
        c.root.rotation.y = Math.atan2(eye.x - c.root.position.x, eye.z - c.root.position.z);
        let up = 0;
        switch (c.state) {
          case "rising":
            up = Math.min(1, c.t / RISE);
            if (c.t >= RISE) {
              c.state = "up";
              c.t = 0;
            }
            break;
          case "up":
            up = 1;
            if (live && seesPlayer(c, eye)) {
              c.seen += dt;
              if (c.seen >= REACTION + c.shots * INTERVAL) {
                c.shots++;
                c.head.getWorldPosition(from);
                onFire(from.clone(), Math.random() < HIT_CHANCE);
              }
            } else {
              // Out of sight it has to react again.
              c.seen = 0;
              c.shots = 0;
            }
            if (c.t >= (rush ? Math.max(1.45, UP_FOR - cleared * 0.15) : UP_FOR)) lower(c);
            break;
          case "lowering":
            up = 1 - Math.min(1, c.t / RISE);
            if (c.t >= RISE) {
              c.state = "down";
              next = rush ? 0.4 : rand(GAP[0], GAP[1]);
            }
            break;
          case "dead": {
            // Falls back with a small bounce.
            const k = Math.min(1, c.t / FALL);
            up = 1 - k * k + Math.sin(Math.min(1, Math.max(0, (c.t - FALL) / 0.25)) * Math.PI) * 0.06;
            if (c.t > FALL + 0.25) c.state = "down";
            break;
          }
        }
        if (c.state !== "down" && c.state !== "dead") active = true;
        c.root.visible = c.state !== "down";
        // Down is lying on its back, away from the player.
        c.tilt.rotation.x = -(1 - up) * (Math.PI / 2);
      }
      if (live && !active) {
        next -= dt;
        const i = next <= 0 ? pickSpot(eye) : -1;
        if (i >= 0) {
          last = i;
          const c = cutouts[i];
          c.state = "rising";
          c.t = 0;
          c.seen = 0;
          c.shots = 0;
          c.screen.material = liveScreen;
        }
      }
    },
  };
}
