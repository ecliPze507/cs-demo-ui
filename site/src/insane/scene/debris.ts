// What a bullet leaves when it hits a CRT: glass shards, sparks, a flash of the dying tube, a puff of smoke. Or, from
// the baguette, crumbs.
// Pooled and simulated on the CPU; nothing is allocated per shot.
import * as THREE from "three";
import type { Frame, Part } from "./shared";
import { smokePuff } from "./textures";
import { rng, smooth } from "./util";

export interface Debris extends Part {
  group: THREE.Group;
  /** A burst at `point`, thrown along `normal`. `power` 1 for a fresh break, less for a hit on a dead set. */
  burst(point: THREE.Vector3, normal: THREE.Vector3, power: number): void;
  /** Crumbs from the baguette: no glass, no sparks. */
  crumbs(point: THREE.Vector3, normal: THREE.Vector3): void;
}

const SHARDS = 360;
const SPARKS = 420;
const CRUMBS = 120;
const PUFFS = 8;
const GRAVITY = -34;
const FLOOR = 0.05;
// The physics steps at most this long, so it lands in the same place at any frame rate.
const STEP = 1 / 60;
// Below this impact speed a bit stops bouncing and lies on the ground.
const REST_SPEED = 1.5;
// The glass is lit by what it reflects: the purple light in front of the stack, the moon behind it, and the burst.
const FRONT_LIGHT = new THREE.Vector3(0, 16, 30);
const MOON_DIR = new THREE.Vector3(40, 50, -60).normalize();
const FRONT_COLOR = new THREE.Color(0xb04aff);
const MOON_COLOR = new THREE.Color(0x9a8cff);
const BURST_COLOR = new THREE.Color(1, 0.6, 0.28);
const GLASS_BODY = new THREE.Color(0.07, 0.12, 0.12);
// Recent bursts that still warm the glass around them.
const GLOWS = 4;
// Crumbs: crust outside, pale crumb inside.
const CRUST = new THREE.Color(0.85, 0.38, 0.08);
const CRUMB = new THREE.Color(0.9, 0.64, 0.3);
const CRUMB_KEY = new THREE.Vector3(0.2, 0.8, 0.55).normalize();

// With reduced motion nothing flies: the pieces appear where they break off and fade in over this long.
const STILL_FADE_IN = 0.12;

interface Bit {
  pos: THREE.Vector3;
  vel: THREE.Vector3;
  spin: THREE.Vector3;
  rot: THREE.Euler;
  size: number;
  life: number;
  max: number;
  rest: boolean;
  /** Where it was thrown from: a spark's streak never reaches back past it. */
  from: THREE.Vector3;
}

interface Puff {
  sprite: THREE.Sprite;
  life: number;
  vel: THREE.Vector3;
  spin: number;
}

function pool(n: number): Bit[] {
  return Array.from({ length: n }, () => ({
    pos: new THREE.Vector3(),
    vel: new THREE.Vector3(),
    spin: new THREE.Vector3(),
    rot: new THREE.Euler(),
    size: 1,
    life: 0,
    max: 1,
    rest: false,
    from: new THREE.Vector3(),
  }));
}

// Nearest angles at which a flat piece lies on the ground.
const flatX = (a: number) => (Math.round(a / Math.PI - 0.5) + 0.5) * Math.PI;
const flatY = (a: number) => Math.round(a / Math.PI) * Math.PI;

/** Takes `dv` off the speed along the ground, down to a stop: friction, so it ends rather than creeping. */
function brake(v: THREE.Vector3, dv: number) {
  const speed = Math.hypot(v.x, v.z);
  const k = speed > dv ? (speed - dv) / speed : 0;
  v.x *= k;
  v.z *= k;
}

/** Eases an angle toward `target` and lands on it exactly. */
const ease = (a: number, target: number, k: number) => (Math.abs(target - a) < 0.02 ? target : a + (target - a) * k);

/** One step of a tumbling piece: gravity, drag, a few bounces, then it slides to a stop and lies flat. */
function tumble(b: Bit, h: number, bounce: number, keep: number) {
  b.life -= h;
  if (!b.rest) {
    b.vel.y += GRAVITY * h;
    b.vel.multiplyScalar(Math.exp(-0.6 * h));
    b.pos.addScaledVector(b.vel, h);
    if (b.pos.y < FLOOR) {
      b.pos.y = FLOOR;
      if (-b.vel.y < REST_SPEED) {
        b.rest = true;
        b.vel.y = 0;
      } else {
        b.vel.y *= -bounce;
        b.vel.x *= keep;
        b.vel.z *= keep;
        b.spin.multiplyScalar(0.5);
      }
    }
  } else {
    brake(b.vel, 12 * h);
    b.pos.addScaledVector(b.vel, h);
    const w = b.spin.length();
    b.spin.multiplyScalar(w > 30 * h ? (w - 30 * h) / w : 0);
    const settle = 1 - Math.exp(-14 * h);
    b.rot.x = ease(b.rot.x, flatX(b.rot.x), settle);
    b.rot.y = ease(b.rot.y, flatY(b.rot.y), settle);
  }
  b.rot.x += b.spin.x * h;
  b.rot.y += b.spin.y * h;
  b.rot.z += b.spin.z * h;
}

/** One step of a spark: it flies, bounces once or twice, then skids along the ground. */
function fly(b: Bit, h: number) {
  b.life -= h;
  if (!b.rest) {
    b.vel.y += GRAVITY * 0.8 * h;
    b.pos.addScaledVector(b.vel, h);
    if (b.pos.y < FLOOR) {
      b.pos.y = FLOOR;
      if (-b.vel.y < REST_SPEED) {
        b.rest = true;
        b.vel.y = 0;
      } else {
        b.vel.y *= -0.4;
      }
    }
  } else {
    brake(b.vel, 8 * h);
    b.pos.addScaledVector(b.vel, h);
  }
}

export function createDebris(reduced: boolean): Debris {
  const group = new THREE.Group();

  // Shards: thin irregular triangles of glass catching the light.
  const tri = new THREE.BufferGeometry();
  tri.setAttribute("position", new THREE.Float32BufferAttribute([-0.5, -0.4, 0, 0.55, -0.3, 0, -0.1, 0.6, 0], 3));
  tri.computeVertexNormals();
  // Light falls off across each facet, so a shard reads as glass catching it, not a flat decal.
  tri.setAttribute("color", new THREE.Float32BufferAttribute([0.45, 0.45, 0.45, 0.7, 0.7, 0.7, 1, 1, 1], 3));
  const shardMat = new THREE.MeshBasicMaterial({
    color: 0xffffff,
    vertexColors: true,
    transparent: true,
    blending: THREE.AdditiveBlending,
    depthWrite: false,
    side: THREE.DoubleSide,
    forceSinglePass: true,
    fog: true,
  });
  const shardMesh = new THREE.InstancedMesh(tri, shardMat, SHARDS);
  shardMesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
  shardMesh.frustumCulled = false;
  shardMesh.setColorAt(0, new THREE.Color(0, 0, 0));
  shardMesh.count = 0;
  shardMesh.visible = false;
  group.add(shardMesh);

  // Crumbs: the same pieces, but solid bread, not glowing glass. Marked transparent only to share the shards' shader.
  const crumbMat = new THREE.MeshBasicMaterial({
    color: 0xffffff,
    vertexColors: true,
    transparent: true,
    side: THREE.DoubleSide,
    forceSinglePass: true,
    fog: true,
  });
  const crumbMesh = new THREE.InstancedMesh(tri, crumbMat, CRUMBS);
  crumbMesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
  crumbMesh.frustumCulled = false;
  crumbMesh.setColorAt(0, new THREE.Color(0, 0, 0));
  crumbMesh.count = 0;
  crumbMesh.visible = false;
  group.add(crumbMesh);

  // Sparks: short bright streaks along their velocity, widest near the head and fading to a point at the tail.
  const sparkGeo = new THREE.OctahedronGeometry(0.5);
  const sp = sparkGeo.getAttribute("position");
  const tail: number[] = [];
  for (let i = 0; i < sp.count; i++) {
    const zv = sp.getZ(i);
    if (Math.abs(zv) < 1e-6) sp.setZ(i, 0.3);
    const t = zv < -1e-6 ? 0 : zv > 1e-6 ? 1.2 : 1.5;
    tail.push(t, t, t);
  }
  sparkGeo.setAttribute("color", new THREE.Float32BufferAttribute(tail, 3));
  const sparkMat = new THREE.MeshBasicMaterial({
    color: 0xffffff,
    vertexColors: true,
    transparent: true,
    blending: THREE.AdditiveBlending,
    depthWrite: false,
    fog: true,
  });
  const sparkMesh = new THREE.InstancedMesh(sparkGeo, sparkMat, SPARKS);
  sparkMesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
  sparkMesh.frustumCulled = false;
  sparkMesh.setColorAt(0, new THREE.Color(0, 0, 0));
  sparkMesh.count = 0;
  sparkMesh.visible = false;
  group.add(sparkMesh);

  // One light for the flash of the dying tube: green-white, then the orange of the sparks.
  const light = new THREE.PointLight(0xc8ffd8, 0, 26, 1.4);
  group.add(light);
  let lightLife = 0;

  // Each puff turns its own way, so two from one break don't stack into one blob.
  const puffRand = rng(29);
  const smokeTex = smokePuff();
  const puffs: Puff[] = Array.from({ length: PUFFS }, () => {
    const sprite = new THREE.Sprite(
      new THREE.SpriteMaterial({ map: smokeTex, color: 0x8a8f96, transparent: true, depthWrite: false, opacity: 0 }),
    );
    sprite.visible = false;
    group.add(sprite);
    return { sprite, life: 0, vel: new THREE.Vector3(), spin: 0 };
  });

  const shards = pool(SHARDS);
  const crumbBits = pool(CRUMBS);
  const sparks = pool(SPARKS);
  let shardNext = 0;
  let crumbNext = 0;
  let sparkNext = 0;
  let puffNext = 0;

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const twist = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const z = new THREE.Vector3(0, 0, 1);
  const dir = new THREE.Vector3();
  const tangent = new THREE.Vector3();
  const bitangent = new THREE.Vector3();
  const glass = new THREE.Color();
  const hot = new THREE.Color();
  const nrm = new THREE.Vector3();
  const view = new THREE.Vector3();
  const toLight = new THREE.Vector3();
  const half = new THREE.Vector3();
  const glows = Array.from({ length: GLOWS }, () => ({ pos: new THREE.Vector3(), age: Infinity }));
  let glowNext = 0;
  const crumbRand = rng(61);

  const rand = (a: number, b: number) => a + Math.random() * (b - a);

  // A random direction in the hemisphere around n, biased toward it.
  function throwDir(out: THREE.Vector3, n: THREE.Vector3, spread: number) {
    tangent.set(n.y, -n.x, 0);
    if (tangent.lengthSq() < 0.01) tangent.set(1, 0, 0);
    tangent.normalize();
    bitangent.crossVectors(n, tangent);
    const a = Math.random() * Math.PI * 2;
    const r = Math.sqrt(Math.random()) * spread;
    return out
      .copy(n)
      .addScaledVector(tangent, Math.cos(a) * r)
      .addScaledVector(bitangent, Math.sin(a) * r)
      .normalize();
  }

  // Reduced motion: a piece stays where it broke off, turned to the face it came from, a short way out along its throw
  // and spread from the hole so the cracks still show.
  const stillRand = rng(53);
  function place(b: Bit, point: THREE.Vector3, normal: THREE.Vector3, reach: number) {
    b.pos.sub(point).multiplyScalar(1.5).add(point);
    b.pos.addScaledVector(dir, reach * (0.2 + 0.8 * stillRand()));
    b.vel.set(0, 0, 0);
    b.spin.set(0, 0, 0);
    q.setFromUnitVectors(z, normal).multiply(twist.setFromAxisAngle(z, stillRand() * Math.PI * 2));
    b.rot.setFromQuaternion(q);
    b.rot.x += (stillRand() - 0.5) * 0.9;
    b.rot.y += (stillRand() - 0.5) * 0.9;
  }
  const fadeIn = (b: Bit, time: number) => (reduced ? smooth((b.max - b.life) / time) : 1);

  function simulate(h: number) {
    if (reduced) {
      for (const b of shards) if (b.life > 0) b.life -= h;
      for (const b of crumbBits) if (b.life > 0) b.life -= h;
      for (const b of sparks) if (b.life > 0) b.life -= h;
    } else {
      for (const b of shards) if (b.life > 0) tumble(b, h, 0.25, 0.5);
      for (const b of crumbBits) if (b.life > 0) tumble(b, h, 0.2, 0.4);
      for (const b of sparks) if (b.life > 0) fly(b, h);
    }
    for (const p of puffs) {
      if (p.life <= 0) continue;
      p.life -= h * 0.55;
      p.sprite.position.addScaledVector(p.vel, h);
      p.sprite.material.rotation += p.spin * h;
    }
  }

  // How squarely a two-sided facet with normal `nrm` mirrors light from `l` toward the camera (`view`).
  const shine = (c: THREE.Color, k: number) => {
    glass.r += c.r * k;
    glass.g += c.g * k;
    glass.b += c.b * k;
  };
  const mirror = (l: THREE.Vector3, sharp: number) =>
    Math.pow(Math.abs(nrm.dot(half.addVectors(l, view).normalize())), sharp);

  return {
    group,
    burst(point, normal, power) {
      const k = reduced ? 0.35 : 1;
      const nShards = Math.round((power >= 1 ? 70 : 12) * k);
      const nSparks = Math.round((power >= 1 ? 90 : 34) * k);
      for (let i = 0; i < nShards; i++) {
        const b = shards[shardNext];
        shardNext = (shardNext + 1) % SHARDS;
        b.pos.copy(point).addScaledVector(normal, 0.05);
        b.pos.x += rand(-0.5, 0.5);
        b.pos.y += rand(-0.4, 0.4);
        throwDir(dir, normal, 1.1);
        b.vel.copy(dir).multiplyScalar(rand(4, 16) * (reduced ? 0.4 : 1));
        b.vel.y += rand(1, 7);
        b.spin.set(rand(-14, 14), rand(-14, 14), rand(-14, 14));
        b.rot.set(rand(0, 6), rand(0, 6), rand(0, 6));
        b.size = rand(0.08, 0.36);
        b.max = b.life = rand(1.2, 2.4);
        b.rest = false;
        if (reduced) place(b, point, normal, 0.35);
      }
      for (let i = 0; i < nSparks; i++) {
        const b = sparks[sparkNext];
        sparkNext = (sparkNext + 1) % SPARKS;
        b.pos.copy(point).addScaledVector(normal, 0.08);
        b.from.copy(b.pos);
        throwDir(dir, normal, 1.6);
        b.vel.copy(dir).multiplyScalar(rand(8, 30) * (reduced ? 0.4 : 1));
        b.vel.y += rand(0, 8);
        b.size = rand(0.03, 0.07);
        b.max = b.life = rand(0.25, 0.9);
        b.rest = false;
        if (reduced) {
          // A brief glint around the hole, not a streak.
          place(b, point, normal, 0.5);
          b.max = b.life *= 0.5;
        }
      }
      light.position.copy(point).addScaledVector(normal, 1.2);
      const glow = glows[glowNext];
      glowNext = (glowNext + 1) % GLOWS;
      glow.pos.copy(light.position);
      glow.age = 0;
      lightLife = power >= 1 ? 0.3 : 0.12;
      const puffCount = power >= 1 ? 2 : 1;
      for (let i = 0; i < puffCount; i++) {
        const p = puffs[puffNext];
        puffNext = (puffNext + 1) % PUFFS;
        p.sprite.position.copy(point).addScaledVector(normal, 0.6);
        p.vel.copy(normal).multiplyScalar(rand(0.6, 1.6));
        p.vel.y += rand(1.2, 2.4);
        if (reduced) p.vel.multiplyScalar(0.3);
        p.life = 1;
        p.sprite.material.rotation = puffRand() * Math.PI * 2;
        p.spin = (puffRand() - 0.5) * 0.8;
        p.sprite.visible = true;
      }
    },
    crumbs(point, normal) {
      const n = Math.round(46 * (reduced ? 0.35 : 1));
      for (let i = 0; i < n; i++) {
        const b = crumbBits[crumbNext];
        crumbNext = (crumbNext + 1) % CRUMBS;
        b.pos.copy(point).addScaledVector(normal, 0.05);
        throwDir(dir, normal, 1.3);
        // From along the cut, not one point.
        b.pos.addScaledVector(tangent, (crumbRand() - 0.5) * 0.7).addScaledVector(bitangent, (crumbRand() - 0.5) * 0.3);
        b.vel.copy(dir).multiplyScalar(rand(3, 10) * (reduced ? 0.4 : 1));
        b.vel.y += rand(2, 8);
        b.spin.set(rand(-10, 10), rand(-10, 10), rand(-10, 10));
        b.rot.set(rand(0, 6), rand(0, 6), rand(0, 6));
        b.size = rand(0.06, 0.2);
        b.max = b.life = rand(1.4, 2.6);
        b.rest = false;
        if (reduced) place(b, point, normal, 0.25);
      }
    },
    update(f: Frame) {
      const dt = Math.min(f.realDt, 0.1);
      const steps = Math.max(1, Math.ceil(dt / STEP - 1e-6));
      for (let i = 0; i < steps; i++) simulate(dt / steps);

      for (const g of glows) g.age += dt;
      const cam = f.camera.position;

      let n = 0;
      for (const b of shards) {
        if (b.life <= 0) continue;
        q.setFromEuler(b.rot);
        m.compose(b.pos, q, s.setScalar(b.size));
        shardMesh.setMatrixAt(n, m);
        // Clear glass: a faint body, brighter at grazing angles, and glints of the lights it mirrors as it turns.
        nrm.copy(z).applyQuaternion(q);
        view.copy(cam).sub(b.pos).normalize();
        const rim = Math.pow(1 - Math.abs(nrm.dot(view)), 4);
        glass.copy(GLASS_BODY).multiplyScalar(0.6 + 2.5 * rim);
        toLight.copy(FRONT_LIGHT).sub(b.pos).normalize();
        shine(FRONT_COLOR, 1.1 * f.reveal * mirror(toLight, 14));
        shine(MOON_COLOR, 0.9 * mirror(MOON_DIR, 14));
        for (const g of glows) {
          if (g.age > 2) continue;
          const warm = Math.exp(-g.age * 1.8);
          toLight.copy(g.pos).sub(b.pos);
          const near = 1 / (1 + toLight.lengthSq() * 0.3);
          shine(BURST_COLOR, warm * (0.25 * near + 0.9 * mirror(toLight.normalize(), 10)));
        }
        glass.multiplyScalar((b.life / b.max) * (reduced ? 0.55 : 1) * fadeIn(b, STILL_FADE_IN));
        shardMesh.setColorAt(n, glass);
        n++;
      }
      shardMesh.count = n;
      shardMesh.visible = n > 0;
      shardMesh.instanceMatrix.needsUpdate = true;
      if (shardMesh.instanceColor) shardMesh.instanceColor.needsUpdate = true;

      n = 0;
      for (const b of crumbBits) {
        if (b.life <= 0) continue;
        // Solid, so it shrinks away at the end instead of fading.
        q.setFromEuler(b.rot);
        m.compose(b.pos, q, s.setScalar(0.65 * b.size * smooth(b.life / 0.35) * fadeIn(b, STILL_FADE_IN)));
        crumbMesh.setMatrixAt(n, m);
        // Golden crust, some pale from inside, lit by how a facet faces the light.
        nrm.copy(z).applyQuaternion(q);
        glass.copy(n % 4 === 0 ? CRUMB : CRUST).multiplyScalar(0.5 + 0.5 * Math.abs(nrm.dot(CRUMB_KEY)));
        crumbMesh.setColorAt(n, glass);
        n++;
      }
      crumbMesh.count = n;
      crumbMesh.visible = n > 0;
      crumbMesh.instanceMatrix.needsUpdate = true;
      if (crumbMesh.instanceColor) crumbMesh.instanceColor.needsUpdate = true;

      n = 0;
      for (const b of sparks) {
        if (b.life <= 0) continue;
        const speed = b.vel.length();
        dir.copy(b.vel).divideScalar(speed || 1);
        q.setFromUnitVectors(z, dir);
        // The streak trails its head and stops short of the hole: a starburst, not a pile at the centre.
        const len = Math.max(b.size, Math.min(1.2, speed * 0.035, 0.5 * b.pos.distanceTo(b.from)));
        view.copy(b.pos).addScaledVector(dir, -len / 2);
        m.compose(view, q, s.set(b.size, b.size, len));
        sparkMesh.setMatrixAt(n, m);
        const t = b.life / b.max;
        // Orange, white-hot only in its first instant, then dimming out as an ember. Single sparks stay orange-yellow,
        // so only where many cross at the hole does it reach white.
        const flash = Math.exp(-(b.max - b.life) / 0.06);
        const fade = smooth(t / 0.35) * fadeIn(b, 0.05);
        hot.setRGB((1.2 + 0.8 * flash) * fade, (0.4 + 0.6 * flash) * fade, (0.07 + 0.35 * flash) * fade);
        sparkMesh.setColorAt(n, hot);
        n++;
      }
      sparkMesh.count = n;
      sparkMesh.visible = n > 0;
      sparkMesh.instanceMatrix.needsUpdate = true;
      if (sparkMesh.instanceColor) sparkMesh.instanceColor.needsUpdate = true;

      if (lightLife > 0) {
        lightLife -= dt;
        const t = Math.max(0, lightLife / 0.3);
        light.color.setRGB(0.8 + 0.2 * t, 0.55 + 0.45 * t, 0.3 + 0.55 * t);
        light.intensity = t * t * (reduced ? 15 : 45);
      } else {
        light.intensity = 0;
      }

      for (const p of puffs) {
        if (!p.sprite.visible) continue;
        const t = Math.max(0, p.life);
        p.sprite.scale.setScalar(1.2 + (1 - t) * 4.5);
        p.sprite.material.opacity = 0.5 * t * Math.min(1, (1 - t) * 8);
        if (p.life <= 0) p.sprite.visible = false;
      }
    },
  };
}
