// What a bullet leaves when it hits a CRT: glass shards, sparks, a flash of the dying tube, a puff of smoke. Or, from
// the baguette, crumbs.
// Pooled and simulated on the CPU; nothing is allocated per shot.
import * as THREE from "three";
import type { Frame, Part } from "./shared";
import { smokePuff } from "./textures";

export interface Debris extends Part {
  group: THREE.Group;
  /** A burst at `point`, thrown along `normal`. `power` 1 for a fresh break, less for a hit on a dead set. */
  burst(point: THREE.Vector3, normal: THREE.Vector3, power: number): void;
  /** Crumbs from the baguette: no glass, no sparks. */
  crumbs(point: THREE.Vector3, normal: THREE.Vector3): void;
}

const SHARDS = 360;
const SPARKS = 420;
const PUFFS = 8;
const GRAVITY = -34;

interface Bit {
  pos: THREE.Vector3;
  vel: THREE.Vector3;
  spin: THREE.Vector3;
  rot: THREE.Euler;
  size: number;
  life: number;
  max: number;
  crumb: boolean;
}

interface Puff {
  sprite: THREE.Sprite;
  life: number;
  vel: THREE.Vector3;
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
    crumb: false,
  }));
}

export function createDebris(reduced: boolean): Debris {
  const group = new THREE.Group();

  // Shards: thin irregular triangles of glass catching the light.
  const tri = new THREE.BufferGeometry();
  tri.setAttribute("position", new THREE.Float32BufferAttribute([-0.5, -0.4, 0, 0.55, -0.3, 0, -0.1, 0.6, 0], 3));
  tri.computeVertexNormals();
  const shardMat = new THREE.MeshBasicMaterial({
    color: 0xffffff,
    transparent: true,
    blending: THREE.AdditiveBlending,
    depthWrite: false,
    side: THREE.DoubleSide,
    fog: true,
  });
  const shardMesh = new THREE.InstancedMesh(tri, shardMat, SHARDS);
  shardMesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
  shardMesh.frustumCulled = false;
  shardMesh.setColorAt(0, new THREE.Color(0, 0, 0));
  shardMesh.count = 0;
  group.add(shardMesh);

  // Sparks: short bright streaks along their velocity.
  const sparkGeo = new THREE.BoxGeometry(1, 1, 1);
  const sparkMat = new THREE.MeshBasicMaterial({
    color: 0xffffff,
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
  group.add(sparkMesh);

  // One light for the flash of the dying tube: green-white, then the orange of the sparks.
  const light = new THREE.PointLight(0xc8ffd8, 0, 26, 1.4);
  group.add(light);
  let lightLife = 0;

  const smokeTex = smokePuff();
  const puffs: Puff[] = Array.from({ length: PUFFS }, () => {
    const sprite = new THREE.Sprite(
      new THREE.SpriteMaterial({ map: smokeTex, color: 0x8a8f96, transparent: true, depthWrite: false, opacity: 0 }),
    );
    sprite.visible = false;
    group.add(sprite);
    return { sprite, life: 0, vel: new THREE.Vector3() };
  });

  const shards = pool(SHARDS);
  const sparks = pool(SPARKS);
  let shardNext = 0;
  let sparkNext = 0;
  let puffNext = 0;

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const z = new THREE.Vector3(0, 0, 1);
  const dir = new THREE.Vector3();
  const tangent = new THREE.Vector3();
  const bitangent = new THREE.Vector3();
  const glass = new THREE.Color();
  const hot = new THREE.Color();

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
        b.crumb = false;
      }
      for (let i = 0; i < nSparks; i++) {
        const b = sparks[sparkNext];
        sparkNext = (sparkNext + 1) % SPARKS;
        b.pos.copy(point).addScaledVector(normal, 0.08);
        throwDir(dir, normal, 1.6);
        b.vel.copy(dir).multiplyScalar(rand(8, 30) * (reduced ? 0.4 : 1));
        b.vel.y += rand(0, 8);
        b.size = rand(0.03, 0.07);
        b.max = b.life = rand(0.25, 0.9);
      }
      light.position.copy(point).addScaledVector(normal, 1.2);
      lightLife = power >= 1 ? 0.3 : 0.12;
      const puffCount = power >= 1 ? 2 : 1;
      for (let i = 0; i < puffCount; i++) {
        const p = puffs[puffNext];
        puffNext = (puffNext + 1) % PUFFS;
        p.sprite.position.copy(point).addScaledVector(normal, 0.6);
        p.vel.copy(normal).multiplyScalar(rand(0.6, 1.6));
        p.vel.y += rand(1.2, 2.4);
        p.life = 1;
        p.sprite.visible = true;
      }
    },
    crumbs(point, normal) {
      const n = Math.round(46 * (reduced ? 0.35 : 1));
      for (let i = 0; i < n; i++) {
        const b = shards[shardNext];
        shardNext = (shardNext + 1) % SHARDS;
        b.pos.copy(point).addScaledVector(normal, 0.05);
        throwDir(dir, normal, 1.3);
        b.vel.copy(dir).multiplyScalar(rand(3, 10) * (reduced ? 0.4 : 1));
        b.vel.y += rand(2, 8);
        b.spin.set(rand(-10, 10), rand(-10, 10), rand(-10, 10));
        b.rot.set(rand(0, 6), rand(0, 6), rand(0, 6));
        b.size = rand(0.06, 0.2);
        b.max = b.life = rand(1.4, 2.6);
        b.crumb = true;
      }
    },
    update(f: Frame) {
      const dt = Math.min(f.realDt, 0.05);
      let n = 0;
      for (const b of shards) {
        if (b.life <= 0) continue;
        b.life -= dt;
        b.vel.y += GRAVITY * dt;
        b.vel.multiplyScalar(1 - 0.6 * dt);
        b.pos.addScaledVector(b.vel, dt);
        // Shards land and slide on the ground or the crates, roughly.
        if (b.pos.y < 0.05) {
          b.pos.y = 0.05;
          b.vel.y *= -0.25;
          b.vel.x *= 0.5;
          b.vel.z *= 0.5;
          b.spin.multiplyScalar(0.5);
        }
        b.rot.x += b.spin.x * dt;
        b.rot.y += b.spin.y * dt;
        b.rot.z += b.spin.z * dt;
        q.setFromEuler(b.rot);
        m.compose(b.pos, q, s.setScalar(b.size));
        shardMesh.setMatrixAt(n, m);
        // Glints as it tumbles: brightness from its spin phase.
        const t = b.life / b.max;
        const glint = 0.35 + 0.65 * Math.abs(Math.sin(b.rot.x * 1.7 + b.rot.y));
        if (b.crumb) glass.setRGB(0.75 * glint * t, 0.45 * glint * t, 0.16 * glint * t);
        else glass.setRGB(0.55 * glint * t * 1.1, 0.9 * glint * t * 1.1, 0.75 * glint * t * 1.1);
        shardMesh.setColorAt(n, glass);
        n++;
      }
      shardMesh.count = n;
      shardMesh.instanceMatrix.needsUpdate = true;
      if (shardMesh.instanceColor) shardMesh.instanceColor.needsUpdate = true;

      n = 0;
      for (const b of sparks) {
        if (b.life <= 0) continue;
        b.life -= dt;
        b.vel.y += GRAVITY * 0.8 * dt;
        b.pos.addScaledVector(b.vel, dt);
        if (b.pos.y < 0.05) {
          b.pos.y = 0.05;
          b.vel.y *= -0.4;
        }
        const speed = b.vel.length();
        q.setFromUnitVectors(z, dir.copy(b.vel).divideScalar(speed || 1));
        m.compose(b.pos, q, s.set(b.size, b.size, Math.min(1.2, speed * 0.035)));
        sparkMesh.setMatrixAt(n, m);
        const t = b.life / b.max;
        // White-hot, cooling to orange.
        hot.setRGB(2.4 * t + 0.8, (1.7 * t + 0.3) * t, 0.9 * t * t);
        sparkMesh.setColorAt(n, hot);
        n++;
      }
      sparkMesh.count = n;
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
        if (p.life <= 0) continue;
        p.life -= dt * 0.55;
        p.sprite.position.addScaledVector(p.vel, dt);
        const t = Math.max(0, p.life);
        p.sprite.scale.setScalar(1.2 + (1 - t) * 4.5);
        (p.sprite.material as THREE.SpriteMaterial).opacity = 0.5 * t * Math.min(1, (1 - t) * 8);
        if (p.life <= 0) p.sprite.visible = false;
      }
    },
  };
}
