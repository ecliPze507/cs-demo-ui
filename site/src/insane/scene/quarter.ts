// The buildings outside the playable courtyard. Batch the roofline, fixtures, lit panes and
// festoon cables into one instance buffer. No additional light sources or shadow maps.
import * as THREE from "three";
import { rng } from "./util";

export function createQuarter() {
  const random = rng(833);
  const matrices: THREE.Matrix4[] = [];
  const colors: THREE.Color[] = [];
  const amber = new THREE.Color(3.2, 1.15, 0.26);
  const blue = new THREE.Color(0.1, 1.45, 2.4);
  const slate = new THREE.Color(0x121828);
  const zinc = new THREE.Color(0x293449);
  const black = new THREE.Color(0x04070c);
  const frame = new THREE.Object3D();
  const part = new THREE.Object3D();
  frame.add(part);

  function box(x: number, y: number, z: number, w: number, h: number, d: number, color: THREE.Color, tilt = 0) {
    part.position.set(x, y, z);
    part.scale.set(w, h, d);
    part.rotation.z = tilt;
    part.updateWorldMatrix(true, false);
    matrices.push(part.matrixWorld.clone());
    colors.push(color);
  }

  // Set a local street axis along each wall. Leave a low roofline below the Eiffel beacon.
  function street(x: number, z: number, angle: number, count: number) {
    frame.position.set(x, 0, z);
    frame.rotation.y = angle;
    for (let i = 0; i < count; i++) {
      const centre = (i - (count - 1) / 2) * 12;
      const roof = angle === 0 && centre > 20 ? 12 : 13 + Math.floor(random() * 4) * 3;
      const depth = -random() * 4;
      const wall = new THREE.Color().lerpColors(slate, zinc, random());
      box(centre, roof / 2, depth - 4, 12, roof, 8, wall);
      box(centre, roof, depth - 4, 12.3, 0.38, 8.6, zinc);
      box(centre, roof + 1.2, depth - 4, 11.6, 2.2, 6, slate);
      box(centre + 4, roof + 2.4, depth - 3, 1, 3.2, 1, black);
      if (random() > 0.52) {
        box(centre - 3, roof + 4, depth - 2, 0.1, 6, 0.1, black);
        for (const y of [5, 6]) box(centre - 3, roof + y, depth - 2, 2.4, 0.1, 0.1, black);
      }
      for (let y = angle === 0 ? 11 : 2; y < roof; y += 3) {
        box(centre, y - 1.15, depth + 0.18, 12, 0.15, 0.6, black);
        for (let k = -4; k <= 4; k += 2.67) {
          const lit = random() < 0.32;
          const pane = lit ? (random() < 0.18 ? blue : amber).clone().multiplyScalar(0.15 + random() * 0.65) : black;
          box(centre + k, y, depth + 0.08, 1.12, 1.9, 0.12, pane);
          if (lit) box(centre + k, y, depth + 0.18, 0.1, 2, 0.1, black);
        }
      }
    }
  }
  street(0, -57, 0, 12);
  street(-58, 0, Math.PI / 2, 10);
  street(58, 0, -Math.PI / 2, 10);
  street(0, 64, Math.PI, 11);

  // The gates are flat against the walls, beyond the player's walking bounds.
  frame.position.set(0, 0, 0);
  frame.rotation.y = 0;
  for (const x of [-38, -22, 22, 38]) {
    const light = x < 0 ? blue : amber;
    for (const sign of [-1, 1]) {
      box(x + sign * 3.1, 3.2, -44.28, 0.28, 6.4, 0.24, zinc);
      box(x + sign * 2.9, 4.9, -44.18, 0.09, 2.1, 0.2, light);
    }
    for (let y = 0.3; y < 6; y += 0.45) box(x, y, -44.42, 5.85, 0.08, 0.1, zinc);
    box(x, 6.4, -44.1, 7.4, 0.42, 1.2, black);
    box(x, 6.1, -43.95, 4.8, 0.16, 0.2, light);
  }

  // Strings of lights from the gatehouse masts to the outer buildings.
  for (const side of [-1, 1]) {
    const x = side * 30;
    box(x, 21, -46, 0.2, 9, 0.2, black);
    box(x, 25.6, -46, 0.32, 0.32, 0.32, amber);
    for (const z of [-16, 10]) {
      const span = side * 28;
      const start = z === -16 ? 25 : 21;
      const sag = z === -16 ? 5 : 8;
      const length = Math.hypot(span, z + 46);
      frame.position.set(x, 0, -46);
      frame.rotation.y = -Math.atan2(z + 46, span);
      const height = (t: number) => start - 4 * sag * t * (1 - t);
      const n = 32;
      for (let i = 0; i < n; i++) {
        const a = height(i / n);
        const b = height((i + 1) / n);
        box(length * (i + 0.5) / n, (a + b) / 2, 0, Math.hypot(length / n, b - a) + 0.02,
          0.08, 0.08, black, Math.atan2(b - a, length / n));
        if (i % 2 === 0) box(length * i / n, a - 0.2, 0, 0.2, 0.34, 0.2, amber);
      }
      frame.position.set(0, 0, 0);
      frame.rotation.y = 0;
    }
  }

  const mesh = new THREE.InstancedMesh(new THREE.BoxGeometry(), new THREE.MeshBasicMaterial(), matrices.length);
  matrices.forEach((m, i) => {
    mesh.setMatrixAt(i, m);
    mesh.setColorAt(i, colors[i]);
  });
  return mesh;
}
