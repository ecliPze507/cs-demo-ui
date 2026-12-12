// The floating menu cards: one per section, bobbing around the throne; hover lifts one toward the camera.
import * as THREE from "three";
import type { CardDef } from "../contract";
import { CARD_H, CARD_W, cardTexture, glow, paintCard, rarityColor } from "./textures";
import { shapeGeometry, shapeMaterial } from "./trace3d";
import { damp, smooth } from "./util";

export interface Cards {
  group: THREE.Group;
  meshes: THREE.Mesh[];
  update(o: { time: number; dt: number; menu: number; appear: number; chaos: number; reduced: boolean; hovered: string | null; camera: THREE.PerspectiveCamera }): void;
  refresh(): void;
}

const CW = 4;
const CH = (CW * CARD_H) / CARD_W;
/** The face's whites are painted just under the bloom threshold (0.7), so its text doesn't smear: hover can only
 * brighten it a little. */
const FACE_HOVER = 1.03;

/** Samples the card a little sharper than plain trilinear: the cards are seen several times smaller than painted. */
function sharpen(mat: THREE.MeshBasicMaterial) {
  mat.onBeforeCompile = (shader) => {
    shader.fragmentShader = shader.fragmentShader.replace(
      "#include <map_fragment>",
      "#ifdef USE_MAP\n  diffuseColor *= texture2D( map, vMapUv, -0.5 );\n#endif",
    );
  };
  mat.customProgramCacheKey = () => "card-sharp";
}

// Two arcs around the tower. Each column has a different depth so the cards move
// against each other as the camera follows the pointer.
const SLOTS = [
  [-0.35, 0, 20], [-0.225, -1, 23], [-0.20, 1, 26],
  [0.20, 1, 26], [0.225, -1, 23], [0.35, 0, 20],
] as const;

export function createCards(defs: CardDef[]): Cards {
  const group = new THREE.Group();
  const geo = new THREE.PlaneGeometry(CW, CH);
  const glowGeo = new THREE.PlaneGeometry(CW * 2.1, CH * 1.6);
  const frameGeo = shapeGeometry([[0, 0, CW / 2, CH / 2]], [], 0.1);
  const glowTex = glow();
  const meshes: THREE.Mesh[] = [];
  const state = defs.map((def, i) => {
    const tex = cardTexture(def, i);
    const mat = new THREE.MeshBasicMaterial({ map: tex, transparent: true, side: THREE.DoubleSide, depthWrite: true });
    sharpen(mat);
    const mesh = new THREE.Mesh(geo, mat);
    mesh.userData.id = def.id;
    const accent = new THREE.Color(rarityColor(def));
    const glowMat = new THREE.MeshBasicMaterial({
      map: glowTex,
      color: accent.clone(),
      blending: THREE.AdditiveBlending,
      transparent: true,
      depthWrite: false,
      opacity: 0,
    });
    const halo = new THREE.Mesh(glowGeo, glowMat);
    halo.position.z = -0.05;
    // A thin bright frame on the card's edge, about a pixel wide: it also covers the edge's stair-steps.
    const frameMat = shapeMaterial({ color: accent.clone().multiplyScalar(1.6), outline: 0.012 });
    const frame = new THREE.Mesh(frameGeo, frameMat);
    frame.position.z = 0.01;
    const holder = new THREE.Group();
    holder.add(halo, mesh, frame);
    group.add(holder);
    meshes.push(mesh);
    const slot = SLOTS[i % SLOTS.length];
    return { def, i, tex, mat, glowMat, frameMat, holder, mesh, slot, hover: 0, accent };
  });

  const look = new THREE.Quaternion();
  const baseQ = new THREE.Quaternion();
  const e = new THREE.Euler();
  const m = new THREE.Matrix4();
  const up = new THREE.Vector3(0, 1, 0);
  const pos = new THREE.Vector3();
  const camPos = new THREE.Vector3();
  const heart = new THREE.Vector3(0, 14, 0);
  const ring = new THREE.Vector3();
  const spin = new THREE.Quaternion();
  let orbit = 0;

  return {
    group,
    meshes,
    refresh() {
      for (const s of state) {
        paintCard(s.tex.image as HTMLCanvasElement, s.def, s.i);
        s.tex.needsUpdate = true;
      }
    },
    update(o) {
      orbit += o.dt * o.chaos * 1.6;
      o.camera.getWorldPosition(camPos);
      const aspect = o.camera.aspect;
      const narrow = aspect <= 1;
      const at = o.menu;
      const fov = THREE.MathUtils.degToRad(o.camera.fov);
      const height = 2 * Math.tan(fov / 2);
      const scale = narrow ? Math.min(0.137, aspect * 0.29) : Math.min(0.202, aspect * 0.15);
      for (const s of state) {
        const target = o.hovered === s.def.id ? 1 : 0;
        s.hover = damp(s.hover, target, 10, o.dt);
        const appear = smooth((o.appear - 0.15 - s.i * 0.09) / 0.4);
        const t = o.time;
        const k = o.reduced ? 0 : narrow ? 0.45 : 1;
        // Place the arcs in the camera frustum, in front of the courtyard lettering.
        // Leave the lens offset intact and let the scene sway a little behind them.
        const [column, row, depth] = s.slot;
        const span = depth * height;
        const x = narrow ? Math.sign(column) * (row === 0 ? 0.325 : 0.29) : column;
        const y = row * (narrow ? 0.165 : 0.155) + (narrow ? 0.105 : 0.045) * (1 - at);
        pos.set(x * span * Math.min(aspect, 2), y * span, -depth);
        pos.x += (Math.sin(t * 0.31 + s.i * 1.9) * 0.012 - camPos.x * 0.002) * span * k;
        pos.y += Math.sin(t * 0.8 + s.i * 1.3) * span * 0.01 * k;
        pos.applyMatrix4(o.camera.matrixWorld);
        if (o.chaos > 0.001) {
          const a = Math.atan2(pos.x, pos.z) + orbit * (1 + s.i * 0.15);
          const rad = 15;
          pos.lerp(ring.set(Math.sin(a) * rad, pos.y + Math.sin(orbit * 2 + s.i) * 3, Math.cos(a) * rad), o.chaos);
        }
        // Fly out of the tower's heart.
        pos.lerp(heart, 1 - appear);
        // Lift toward the camera when hovered.
        pos.lerp(camPos, s.hover * 0.12);
        s.holder.position.copy(pos);
        // Facing: angled outward, square to the camera when hovered.
        e.set(Math.sin(t * 0.5 + s.i) * 0.06 * k, -x * 1.1 + Math.sin(t * 0.4 + s.i * 2.1) * 0.22 * k, Math.sin(t * 0.6 + s.i) * 0.05 * k);
        baseQ.setFromEuler(e);
        m.lookAt(camPos, pos, up);
        look.setFromRotationMatrix(m);
        if (o.chaos > 0.001) baseQ.multiply(spin.setFromAxisAngle(up, orbit * 3 * o.chaos));
        s.holder.quaternion.copy(baseQ).slerp(look, s.hover);
        const sc = Math.max(0.001, appear * (1 + s.hover * 0.28));
        s.holder.scale.setScalar(sc * span * scale / CH);
        s.holder.visible = appear > 0.001;
        const pulse = 0.5 + 0.5 * Math.sin(t * 2 + s.i);
        s.glowMat.opacity = appear * (0.28 + 0.1 * pulse + s.hover * 0.45);
        s.mat.color.setScalar(1 + (FACE_HOVER - 1) * s.hover);
        s.frameMat.uniforms.opacity.value = appear * (0.6 + s.hover * 0.4);
        s.frameMat.uniforms.diffuse.value.copy(s.accent).multiplyScalar(1.4 + s.hover * 1.6);
      }
    },
  };
}
