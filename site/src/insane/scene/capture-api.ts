// window.__cap in capture mode (see capture.ts): stage the scene, step time, render the full frame or one part alone,
// and read the renderer's figures.
import * as THREE from "three";
import type { SceneHandle, Stage } from "../contract";
import { FIRST, TICK_MS, judge, speedAt } from "../../lib/trace";
import { reseed } from "./capture";

const PLAYBACK = 1.6; // as Insane.tsx plays the strafe
const STOP_TICK = judge(0).from;

export interface CaptureCtx {
  handle: SceneHandle;
  renderer: THREE.WebGLRenderer;
  scene: THREE.Scene;
  camera: THREE.PerspectiveCamera;
  composer: { passes: object[]; renderTarget1: THREE.WebGLRenderTarget; renderTarget2: THREE.WebGLRenderTarget };
  step(dt: number): void;
  render(): void;
  /** Sets the pointer for parallax and card hover, in screen normalized device coordinates. */
  pointer(x: number, y: number): void;
  pick(): string | null;
  /** Screen to scene coordinates (the final pass's barrel), in place. */
  unwarp(v: THREE.Vector2): THREE.Vector2;
  ready: Promise<void>;
  /** The objects each part draws. */
  layers: Record<string, THREE.Object3D[]>;
  cards: THREE.Object3D[];
  baguette: THREE.Object3D;
  hitsTower(raycaster: THREE.Raycaster): boolean;
}

const DRAWN = (o: THREE.Object3D) =>
  (o as THREE.Mesh).isMesh || (o as THREE.Points).isPoints || (o as THREE.Line).isLine || (o as THREE.Sprite).isSprite;

function textureBytes(t: THREE.Texture): number {
  const img = t.image as { width?: number; height?: number; data?: ArrayLike<number> } | null;
  const w = img?.width ?? 0;
  const h = img?.height ?? 0;
  const mips = t.generateMipmaps && t.minFilter !== THREE.LinearFilter && t.minFilter !== THREE.NearestFilter;
  return Math.round(w * h * 4 * (mips ? 4 / 3 : 1));
}

function targetBytes(rt: THREE.WebGLRenderTarget): number {
  const per = rt.texture.type === THREE.HalfFloatType ? 8 : rt.texture.type === THREE.FloatType ? 16 : 4;
  return rt.width * rt.height * per + (rt.depthBuffer ? rt.width * rt.height * 4 : 0);
}

export function installCapture(ctx: CaptureCtx): SceneHandle {
  const { renderer, scene, camera } = ctx;
  renderer.info.autoReset = false;
  let events = 0;
  let steps = 0;
  let strafeT = -1;
  let current: Stage = "dark";
  const ray = new THREE.Raycaster();
  const v = new THREE.Vector3();
  const w2 = new THREE.Vector2();
  // Where on screen an object shows: its scene position, mapped back through the barrel by fixed-point iteration.
  const ndc = (o: THREE.Object3D) => {
    o.updateWorldMatrix(true, false);
    o.getWorldPosition(v).project(camera);
    const s = new THREE.Vector2(v.x, v.y);
    for (let i = 0; i < 20; i++) {
      ctx.unwarp(w2.copy(s));
      s.x += v.x - w2.x;
      s.y += v.y - w2.y;
    }
    return { x: s.x, y: s.y };
  };
  const event = () => reseed(1_000_000 + ++events);

  const stage = (s: Stage) => {
    event();
    current = s;
    strafeT = s === "strafe" ? 0 : -1;
    ctx.handle.setStage(s);
  };

  let sceneInfo = { calls: 0, triangles: 0, points: 0, lines: 0 };
  const renderPass = ctx.composer.passes[0] as { render: (...a: unknown[]) => void };
  const passRender = renderPass.render.bind(renderPass);
  renderPass.render = (...a: unknown[]) => {
    passRender(...a);
    sceneInfo = { ...renderer.info.render };
  };

  const textures = () => {
    const set = new Set<THREE.Texture>();
    scene.traverse((o) => {
      const mat = (o as THREE.Mesh).material as THREE.Material | THREE.Material[] | undefined;
      if (!mat) return;
      for (const m of Array.isArray(mat) ? mat : [mat]) {
        for (const x of Object.values(m)) if (x instanceof THREE.Texture) set.add(x);
        if (m instanceof THREE.ShaderMaterial)
          for (const u of Object.values(m.uniforms)) if (u.value instanceof THREE.Texture) set.add(u.value);
      }
    });
    return set;
  };
  const targets = () => {
    const set = new Set<THREE.WebGLRenderTarget>([ctx.composer.renderTarget1, ctx.composer.renderTarget2]);
    for (const pass of ctx.composer.passes)
      for (const x of Object.values(pass))
        for (const y of Array.isArray(x) ? x : [x]) if (y instanceof THREE.WebGLRenderTarget) set.add(y);
    return set;
  };

  const api = {
    // A task later, so every texture's own repaint after the fonts load has run too.
    ready: ctx.ready.then(() => new Promise<void>((r) => setTimeout(r, 50))),
    stage,
    setRound: ctx.handle.setRound,
    setView: ctx.handle.setView,
    /** Steps `seconds` of time at `dt`, playing the strafe's speeds as Insane.tsx does and stopping at its end. */
    step(seconds: number, dt = 1 / 60) {
      const n = Math.max(0, Math.round(seconds / dt));
      for (let i = 0; i < n; i++) {
        reseed(++steps);
        if (current === "strafe" && strafeT >= 0) {
          const tick = Math.min(STOP_TICK, FIRST + Math.max(0, Math.floor((strafeT * 1000) / (TICK_MS * PLAYBACK))));
          ctx.handle.setSpeed(speedAt(tick));
          if (tick >= STOP_TICK) stage("stop");
        }
        ctx.step(dt);
        if (strafeT >= 0) strafeT += dt;
      }
    },
    /** The strafe's length in seconds before it stops on its own. */
    strafeSeconds: ((STOP_TICK - FIRST) * TICK_MS * PLAYBACK) / 1000,
    speed(s: number) {
      ctx.handle.setSpeed(s);
    },
    pointer(x: number, y: number) {
      ctx.pointer(x, y);
    },
    fire() {
      event();
      ctx.handle.setSpeed(speedAt(0));
      ctx.handle.fire();
    },
    shoot(x: number, y: number) {
      event();
      return ctx.handle.shoot(x, y);
    },
    sparkle() {
      event();
      ctx.handle.sparkle();
    },
    dataIsSexy() {
      event();
      ctx.handle.dataIsSexy();
    },
    /** Renders the full frame, or with `layer` only that part's objects, unprocessed (lights stay on). */
    render(layer?: string) {
      renderer.info.reset();
      if (!layer || layer === "full") {
        ctx.render();
        return;
      }
      const hidden: THREE.Object3D[] = [];
      for (const [name, objs] of Object.entries(ctx.layers)) {
        if (name === layer) continue;
        for (const o of objs)
          o.traverse((x) => {
            if (DRAWN(x) && x.visible) {
              x.visible = false;
              hidden.push(x);
            }
          });
      }
      renderer.setRenderTarget(null);
      renderer.render(scene, camera);
      sceneInfo = { ...renderer.info.render };
      for (const o of hidden) o.visible = true;
    },
    layers: Object.keys(ctx.layers),
    info() {
      const tex = textures();
      let texBytes = 0;
      for (const t of tex) texBytes += textureBytes(t);
      let rtBytes = 0;
      for (const rt of targets()) rtBytes += targetBytes(rt);
      return {
        total: { ...renderer.info.render },
        scene: sceneInfo,
        geometries: renderer.info.memory.geometries,
        textures: renderer.info.memory.textures,
        programs: renderer.info.programs?.length ?? 0,
        sceneTextures: tex.size,
        textureBytes: texBytes,
        targetBytes: rtBytes,
        pixelRatio: renderer.getPixelRatio(),
        drawingBuffer: renderer.getDrawingBufferSize(new THREE.Vector2()).toArray(),
      };
    },
    /** A point on screen where a round would hit the throne, nearest the given point. */
    monitorNdc(x = 0, y = 0.15) {
      const cand: [number, number][] = [];
      for (let gy = -0.9; gy <= 0.9; gy += 0.03) for (let gx = -0.9; gx <= 0.9; gx += 0.03) cand.push([gx, gy]);
      cand.sort((a, b) => Math.hypot(a[0] - x, a[1] - y) - Math.hypot(b[0] - x, b[1] - y));
      for (const [gx, gy] of cand) {
        ray.setFromCamera(ctx.unwarp(new THREE.Vector2(gx, gy)), camera);
        if (ctx.hitsTower(ray)) return { x: gx, y: gy };
      }
      return null;
    },
    pick: ctx.pick,
    cardNdc(i: number) {
      return ndc(ctx.cards[i]);
    },
    baguetteNdc() {
      return ndc(ctx.baguette);
    },
    dispose() {
      ctx.handle.dispose();
      return { ...renderer.info.memory, programs: renderer.info.programs?.length ?? 0 };
    },
  };
  (window as unknown as { __cap: typeof api }).__cap = api;

  // The page's own calls are ignored: the script drives the scene.
  const none = () => {};
  return {
    setStage: none,
    setPointer: none,
    cardAt: ctx.handle.cardAt,
    setSpeed: none,
    fire: none,
    shoot: () => null,
    dataIsSexy: none,
    sparkle: none,
    setChaos: none,
    setNoclip: none,
    setScroll: none,
    setView: none,
    roundTarget: () => null,
    setRound: none,
    roundSolids: () => [],
    resize: (w, h) => ctx.handle.resize(w, h),
    dispose: none,
  };
}
