// Outside the courtyard. Batch solid silhouettes separately from the recessed windows.
import * as THREE from "three";
import { canvas2d, rng } from "./util";

// One shared, tintable pane. Paint the transom, shutters and ironwork once, so they
// filter down with distance instead of flickering as subpixel strips of geometry.
function frenchWindow() {
  const [canvas, g] = canvas2d(128, 160);
  const glass = g.createLinearGradient(0, 0, 0, 160);
  glass.addColorStop(0, "#787878");
  glass.addColorStop(0.38, "#fff");
  glass.addColorStop(1, "#bdbdbd");
  g.fillStyle = "#131313";
  g.fillRect(0, 0, 128, 160);
  g.fillStyle = glass;
  g.beginPath();
  g.roundRect(24, 6, 80, 146, [25, 25, 0, 0]);
  g.fill();
  g.fillStyle = "#141414";
  g.fillRect(60, 4, 8, 152);
  g.fillRect(18, 38, 90, 6);
  g.fillRect(18, 86, 90, 4);
  g.fillStyle = "#262626";
  for (let y = 12; y < 150; y += 9) {
    g.fillRect(2, y, 16, 5);
    g.fillRect(110, y, 16, 5);
  }
  g.fillStyle = "#080808";
  for (let x = 6; x < 128; x += 16) g.fillRect(x, 109, 5, 50);
  g.fillRect(0, 106, 128, 7);
  g.fillRect(0, 149, 128, 11);
  const texture = new THREE.CanvasTexture(canvas);
  texture.colorSpace = THREE.SRGBColorSpace;
  return texture;
}

export function createQuarter() {
  const random = rng(833);
  const matrices: THREE.Matrix4[] = [];
  const colors: THREE.Color[] = [];
  const windows: { matrix: THREE.Matrix4; tint: THREE.Color }[] = [];
  const dusk = new THREE.Color(0x24344e);
  const cornice = new THREE.Color(0x505568);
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

  function pane(x: number, y: number, z: number, tint: THREE.Color, size = 1) {
    part.position.set(x, y, z);
    part.scale.set(1.82 * size, 2.2 * size, 1);
    part.rotation.z = 0;
    part.updateWorldMatrix(true, false);
    windows.push({ matrix: part.matrixWorld.clone(), tint });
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
      box(centre, roof, depth - 4, 12.3, 0.38, 8.6, cornice);
      box(centre, roof - 0.35, depth + 0.05, 12.1, 0.24, 0.15, black);
      box(centre, roof + 1.2, depth - 4, 11.6, 2.2, 6, slate);
      box(centre + 4, roof + 2.4, depth - 3, 1, 3.2, 1, black);
      // Step the roof back, with a pair of projecting dormers and a chimney cap.
      box(centre + 4, roof + 4, depth - 3, 1.3, 0.28, 1.3, zinc);
      for (const dx of [-2.7, 2.7]) {
        box(centre + dx, roof + 1.2, depth - 0.58, 1.95, 1.98, 1.1, zinc);
        box(centre + dx, roof + 2.25, depth - 0.58, 2.18, 0.19, 1.32, black);
        pane(centre + dx, roof + 1.2, depth, dusk, 0.74);
      }
      if (random() > 0.52) {
        box(centre - 3, roof + 4, depth - 2, 0.1, 6, 0.1, black);
        for (const y of [5, 6]) box(centre - 3, roof + y, depth - 2, 2.4, 0.1, 0.1, black);
      }
      for (let y = angle === 0 ? 11 : 2; y < roof; y += 3) {
        box(centre, y - 1.15, depth + 0.18, 12, 0.17, 0.6, zinc);
        for (let k = -4; k <= 4; k += 2.67) {
          const lit = random() < 0.32;
          const tint = lit ? (random() < 0.18 ? blue : amber).clone().multiplyScalar(0.32 + random() * 0.95) : dusk;
          pane(centre + k, y, depth + 0.06, tint);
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
    // The side entrances sit between the long sections of stonework.
    frame.position.set(side * 50.3, 0, -12);
    frame.rotation.y = -side * Math.PI / 2;
    for (const sign of [-1, 1]) box(sign * 2.5, 2.8, 0, 0.22, 5.6, 0.2, zinc);
    for (let y = 0.3; y < 5.4; y += 0.48) box(0, y, 0, 4.9, 0.06, 0.12, zinc);
    box(0, 5.66, 0, 5.8, 0.25, 0.8, black);
    box(0, 5.46, 0.3, 2.6, 0.11, 0.14, side < 0 ? blue : amber);
    frame.position.set(0, 0, 0);
    frame.rotation.y = 0;
    for (const z of [-16, 10]) {
      const span = side * 28;
      const start = z === -16 ? 25 : 21;
      const sag = z === -16 ? 5 : 8;
      box(x + span, start / 2, z, 0.2, start + 0.9, 0.2, black);
      box(x + span, start + 0.52, z, 0.36, 0.18, 0.36, zinc);
      const length = Math.hypot(span, z + 46);
      frame.position.set(x, 0, -46);
      frame.rotation.y = -Math.atan2(z + 46, span);
      const height = (t: number) => start - 4 * sag * t * (1 - t);
      const n = 16;
      for (let i = 0; i < n; i++) {
        const a = height(i / n);
        const b = height((i + 1) / n);
        box(length * (i + 0.5) / n, (a + b) / 2, 0, Math.hypot(length / n, b - a) + 0.02,
          0.08, 0.08, black, Math.atan2(b - a, length / n));
        box(length * i / n, a - 0.2, 0, 0.2, 0.34, 0.2, amber);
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
  const glass = new THREE.InstancedMesh(
    new THREE.PlaneGeometry(), new THREE.MeshBasicMaterial({ map: frenchWindow() }), windows.length,
  );
  windows.forEach(({ matrix, tint }, i) => {
    glass.setMatrixAt(i, matrix);
    glass.setColorAt(i, tint);
  });
  const group = new THREE.Group();
  group.add(mesh, glass);
  return group;
}
