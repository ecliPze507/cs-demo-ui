// Round mode (?mode=round): a crate stack to hide behind, and plywood cutouts with CRT heads that pop up behind it,
// one at a time. A cutout fires once it has seen the player for its reaction time; the crates block its view.
import * as THREE from "three";
import type { Frame, Part } from "./shared";
import { metalCrate, woodCrate } from "./textures";
import { canvas2d } from "./util";

/** Scene units per CS unit: a 2 m crate is 64 u, the eye 64 u up. */
export const UNIT = 1 / 25;
/** The player's eye, and how far either side of the cover they can strafe (u). */
export const EYE = { x: 0, y: 2.8, z: 36 };
export const STRAFE_LIMIT = 115;

// All hidden from the middle; each shows after a peek of 10 to 60 u, more on the far side.
const SPOTS: [number, number][] = [
  [-1.2, 24],
  [1.2, 24],
  [0, 18],
  [-1.8, 18],
  [1.8, 18],
  [-2.6, 12],
  [2.6, 12],
  [-3, 8],
  [3, 8],
];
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
  start(): void;
  stop(): void;
  hitTest(raycaster: THREE.Raycaster): RoundHit | null;
  kill(index: number): void;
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
  g.fillStyle = "#3b3a2c";
  g.strokeStyle = "#a89a72";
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
  g.fillStyle = "#16150f";
  g.fillRect(20, 112, 216, 18);
  g.fillRect(150, 128, 18, 34);
  g.fillRect(96, 128, 14, 26);
  // A target ring on the chest.
  g.strokeStyle = "rgba(239, 75, 63, 0.75)";
  g.lineWidth = 5;
  g.beginPath();
  g.arc(128, 76, 26, 0, Math.PI * 2);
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
    g.fillStyle = "#ff5040";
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

export function createRound(onFire: (from: THREE.Vector3, hit: boolean) => void): RoundPart {
  const group = new THREE.Group();

  // Cover: a wooden crate with a metal one on top, in front of the eye, the metal one taller than the eye.
  const box = new THREE.BoxGeometry(1, 1, 1);
  const wood = new THREE.Mesh(box, new THREE.MeshLambertMaterial({ map: woodCrate(), color: 0xd0c0b0 }));
  wood.scale.setScalar(2);
  wood.position.set(0, 1, EYE.z - 5.5);
  const metal = new THREE.Mesh(box, new THREE.MeshLambertMaterial({ map: metalCrate(), color: 0xc0c8cc }));
  metal.scale.setScalar(1.6);
  metal.position.set(0.1, 2.8, EYE.z - 5.6);
  metal.rotation.y = 0.08;
  const cover = [wood, metal];
  group.add(wood, metal);
  // A dim warm light behind the player's shoulder: the scene's lights are all far off or above.
  const lamp = new THREE.PointLight(0xffc890, 60, 40, 1.6);
  lamp.position.set(-2, 5, EYE.z + 2);
  group.add(lamp);

  const bodyGeo = new THREE.PlaneGeometry(1.3, 2.03);
  bodyGeo.translate(0, 1.015, 0);
  const bodyMat = new THREE.MeshLambertMaterial({ map: bodyTexture(), alphaTest: 0.5, side: THREE.DoubleSide });
  const headGeo = new THREE.BoxGeometry(1.0, 0.8, 0.85);
  const headMat = new THREE.MeshLambertMaterial({ color: 0xb9ae94 });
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

  let live = false;
  let next = 1.2;
  let last = -1;
  const boxes = cover.map(() => new THREE.Box3());
  const ray = new THREE.Ray();
  const from = new THREE.Vector3();
  const to = new THREE.Vector3();
  const hitPoint = new THREE.Vector3();
  const rand = (a: number, b: number) => a + Math.random() * (b - a);

  function seesPlayer(c: Cutout, eye: THREE.Vector3): boolean {
    c.head.getWorldPosition(from);
    to.copy(eye).sub(from);
    const dist = to.length();
    ray.set(from, to.normalize());
    for (const b of boxes) {
      if (ray.intersectBox(b, hitPoint) && hitPoint.distanceTo(from) < dist) return false;
    }
    return true;
  }

  function lower(c: Cutout) {
    c.state = "lowering";
    c.t = 0;
  }

  return {
    group,
    start() {
      live = true;
      next = 1.2;
      for (const c of cutouts) {
        c.state = "down";
        c.root.visible = false;
        c.screen.material = liveScreen;
      }
    },
    stop() {
      live = false;
      for (const c of cutouts) if (c.state === "rising" || c.state === "up") lower(c);
    },
    hitTest(raycaster) {
      const targets: THREE.Object3D[] = [...cover];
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
      next = rand(GAP[0], GAP[1]);
    },
    update(f: Frame) {
      const dt = f.dt;
      for (let i = 0; i < cover.length; i++) boxes[i].setFromObject(cover[i]);
      const eye = f.camera.position;
      let active = false;
      for (const c of cutouts) {
        c.t += dt;
        // Face the player.
        c.root.rotation.y = Math.atan2(eye.x - c.root.position.x, eye.z - c.root.position.z);
        let up = 0;
        switch (c.state) {
          case "down":
            break;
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
            if (c.t >= UP_FOR) lower(c);
            break;
          case "lowering":
            up = 1 - Math.min(1, c.t / RISE);
            if (c.t >= RISE) {
              c.state = "down";
              next = rand(GAP[0], GAP[1]);
            }
            break;
          case "dead": {
            // Falls back with a small bounce.
            const k = Math.min(1, c.t / FALL);
            up = 1 - k * k + Math.sin(Math.min(1, Math.max(0, (c.t - FALL) / 0.25)) * Math.PI) * 0.06;
            if (c.t > 1.6) c.state = "down";
            break;
          }
        }
        if (c.state !== "down") active = true;
        c.root.visible = c.state !== "down";
        // Down is lying on its back, away from the player.
        c.tilt.rotation.x = -(1 - up) * (Math.PI / 2);
      }
      if (live && !active) {
        next -= dt;
        if (next <= 0) {
          let i = Math.floor(Math.random() * cutouts.length);
          if (i === last) i = (i + 1 + Math.floor(Math.random() * (cutouts.length - 1))) % cutouts.length;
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
