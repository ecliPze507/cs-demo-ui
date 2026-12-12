import * as THREE from "three";
import { canvas2d } from "./util";
import { crateMaterials, crtCase } from "./textures";

// Owned by one scene. Reuse the same maps on the throne, loose props and round models.
export function createProps() {
  const shadows: THREE.Matrix4[] = [];
  return {
    crates: crateMaterials(),
    casing: crtCase(),
    shade(x: number, z: number, size: number) {
      shadows.push(new THREE.Matrix4().makeScale(size * 2.4, 1, size * 2.4).setPosition(x, 0.018, z));
    },
    contactShadows() {
      const [canvas, g] = canvas2d(64, 64);
      const gradient = g.createRadialGradient(32, 32, 9, 32, 32, 32);
      gradient.addColorStop(0, "#020310ec");
      gradient.addColorStop(0.35, "#02031088");
      gradient.addColorStop(1, "#02031000");
      g.fillStyle = gradient;
      g.fillRect(0, 0, 64, 64);
      const map = new THREE.CanvasTexture(canvas);
      map.colorSpace = THREE.SRGBColorSpace;
      const mesh = new THREE.InstancedMesh(
        new THREE.PlaneGeometry().rotateX(-Math.PI / 2),
        new THREE.MeshBasicMaterial({ map, transparent: true, depthWrite: false }),
        shadows.length,
      );
      shadows.forEach((m, i) => mesh.setMatrixAt(i, m));
      mesh.renderOrder = -2;
      return mesh;
    },
  };
}
export type Props = ReturnType<typeof createProps>;

// The bezel is on the left of the texture, the vented housing on the right.
// Taper the rear shell towards the back without adding any extra faces.
export function crtBox(width: number, height: number, depth: number, rear = false) {
  const box = new THREE.BoxGeometry(width, height, depth);
  const { position, normal, uv } = box.attributes;
  for (let i = 0; i < position.count; i++) {
    const front = !rear && normal.getZ(i) > 0;
    uv.setX(i, (uv.getX(i) + (front ? 0 : 1)) * 0.5);
    if (rear && position.getZ(i) < 0) {
      position.setXY(i, position.getX(i) * 0.78, position.getY(i) * 0.8);
    }
  }
  if (rear) box.computeVertexNormals();
  return box;
}
