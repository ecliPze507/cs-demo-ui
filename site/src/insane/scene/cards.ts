// Two floating cards flank the monitor tower. Use the same meshes for drawing and picking.
import * as THREE from "three";
import { GAMES } from "../../panorama/site";
import { BOMB_SECONDS, MAX_MULTIPLIER, STREAK_TO_DEFUSE } from "../round/game";
import type { Mode } from "../round/game";
import { glow } from "./textures";
import { shapeGeometry, shapeMaterial } from "./trace3d";
import { canvas2d, damp, FONT_HEAD, FONT_MONO } from "./util";

const CW = 4;
const CH = 5.2;
const colors = { defuse: "#56baff", rush: "#ffae37" };

function paintCard(c: HTMLCanvasElement, mode: Mode) {
  const ctx = c.getContext("2d")!;
  const accent = colors[mode];
  const defuse = mode === "defuse";
  ctx.setTransform(2, 0, 0, 2, 0, 0);
  const bg = ctx.createRadialGradient(200, 178, 0, 200, 178, 255);
  bg.addColorStop(0, defuse ? "#235d92" : "#91531d");
  bg.addColorStop(1, "#10141c");
  ctx.fillStyle = bg;
  ctx.fillRect(0, 0, 400, 520);
  ctx.fillStyle = accent + "24";
  for (let x = 8; x < 400; x += 16) {
    for (let y = 8; y < 332; y += 16) ctx.fillRect(x, y, 2, 2);
  }

  ctx.save();
  ctx.translate(200, 178);
  ctx.strokeStyle = accent;
  ctx.lineWidth = 3;
  for (let i = 0; i < 60; i++) {
    ctx.beginPath();
    ctx.moveTo(0, -126);
    ctx.lineTo(0, i % 5 ? -121 : -114);
    ctx.stroke();
    ctx.rotate(Math.PI / 30);
  }
  ctx.shadowColor = "#070b17";
  ctx.shadowBlur = 16;
  ctx.shadowOffsetY = 6;
  ctx.fillStyle = ctx.strokeStyle = "#d6d6d6";
  if (defuse) {
    ctx.lineWidth = 12;
    ctx.beginPath();
    ctx.arc(0, 10, 78, 0, Math.PI * 2);
    ctx.moveTo(-25, -94);
    ctx.lineTo(25, -94);
    ctx.moveTo(0, -94);
    ctx.lineTo(0, -68);
    ctx.moveTo(55, -45);
    ctx.lineTo(74, -64);
    ctx.moveTo(0, -40);
    ctx.lineTo(0, 10);
    ctx.lineTo(34, 30);
    ctx.stroke();
  } else {
    ctx.fill(new Path2D("M16 -93 L-70 13 H-13 L-38 96 L72 -23 H12 L46 -93 Z"));
  }
  ctx.restore();

  ctx.fillStyle = "#0e1118";
  ctx.fillRect(0, 332, 400, 188);
  ctx.fillStyle = accent;
  ctx.fillRect(0, 508, 400, 12);
  ctx.font = `500 23px ${FONT_MONO}`;
  ctx.fillText(defuse ? "01" : "02", 20, 40);
  ctx.textAlign = "right";
  ctx.fillText(`${BOMB_SECONDS} s`, 380, 40);
  ctx.textAlign = "left";
  ctx.font = `700 56px ${FONT_HEAD}`;
  ctx.fillStyle = "#d6d6d6";
  ctx.fillText(GAMES[mode].title.toUpperCase(), 24, 408, 295);
  ctx.font = `600 28px ${FONT_HEAD}`;
  ctx.fillStyle = "#b5beca";
  ctx.fillText(defuse ? `${STREAK_TO_DEFUSE} accurate first-shot kills` : `Chain hits for ${MAX_MULTIPLIER}× points`, 24, 459, 350);
  ctx.fillStyle = accent;
  ctx.fill(new Path2D("M347 370 L374 387 L347 404 Z"));
}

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

export function createCards() {
  const group = new THREE.Group();
  const geo = new THREE.PlaneGeometry(CW, CH);
  const glowGeo = new THREE.PlaneGeometry(CW * 2.1, CH * 1.6);
  const frameGeo = shapeGeometry([[0, 0, CW / 2, CH / 2]], [], 0.1);
  const glowTex = glow();
  const meshes: THREE.Mesh[] = [];
  const state = Object.values(GAMES).map(({ mode }, i) => {
    const [canvas] = canvas2d(800, 1040);
    paintCard(canvas, mode);
    const tex = new THREE.CanvasTexture(canvas);
    tex.colorSpace = THREE.SRGBColorSpace;
    tex.anisotropy = 8;
    const mat = new THREE.MeshBasicMaterial({ map: tex, side: THREE.DoubleSide });
    sharpen(mat);
    const mesh = new THREE.Mesh(geo, mat);
    mesh.userData.mode = mode;
    const accent = new THREE.Color(colors[mode]);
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
    return { mode, i, tex, mat, glowMat, frameMat, holder, hover: 0, accent };
  });

  let active: Mode | null = null;
  return {
    group,
    meshes,
    focus(mode: Mode | null) { active = mode; },
    refresh() {
      for (const s of state) {
        paintCard(s.tex.image as HTMLCanvasElement, s.mode);
        s.tex.needsUpdate = true;
      }
    },
    update(camera: THREE.PerspectiveCamera, time: number, dt: number, reduced: boolean) {
      // Size by the visible frustum at card depth. Leave the tower visible between
      // the cards on desktop and above them on narrow screens.
      const aspect = camera.aspect;
      const narrow = aspect <= 1;
      const depth = 12;
      const span = 2 * depth * Math.tan(THREE.MathUtils.degToRad(camera.fov / 2));
      const height = Math.min(0.5, aspect * (narrow ? 0.49 : 0.37));
      for (const s of state) {
        const target = active === s.mode ? 1 : 0;
        s.hover = reduced ? target : damp(s.hover, target, 12, dt);
        const side = s.i ? 1 : -1;
        const motion = reduced ? 0 : 1 - s.hover;
        const phase = time * 0.8 + s.i * 2;
        const x = side * (narrow ? 0.237 : 0.278) * Math.min(aspect, 2);
        // Counter the menu camera's vertical lens shift.
        const y = (narrow ? -0.27 : -0.10) + Math.sin(phase) * 0.012 * motion;
        const lift = 1 - s.hover * 0.08;
        s.holder.position.set(x * span, y * span, -depth).multiplyScalar(lift).applyMatrix4(camera.matrixWorld);
        s.holder.quaternion.copy(camera.quaternion);
        s.holder.rotateY((-side * 0.32 + Math.sin(phase * 0.6) * 0.06) * motion);
        s.holder.rotateZ((side * 0.04 + Math.sin(phase) * 0.025) * motion);
        s.holder.scale.setScalar(span * height / CH);
        s.glowMat.opacity = 0.3 + s.hover * 0.45;
        s.mat.color.setScalar(1 + (FACE_HOVER - 1) * s.hover);
        s.frameMat.uniforms.opacity.value = 0.6 + s.hover * 0.4;
        s.frameMat.uniforms.diffuse.value.copy(s.accent).multiplyScalar(1.4 + s.hover * 1.6);
      }
      group.updateMatrixWorld();
    },
  };
}
