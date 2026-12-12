// Exercise the actual Three.js scene without a renderer or a running server.
// Run with npm run check:spawns after npx playwright install chromium.
import { build } from "esbuild";
import { chromium } from "playwright";

const bundle = await build({
  stdin: {
    resolveDir: process.cwd(),
    contents: `
      export * as THREE from "three";
      export { createProps } from "./src/insane/scene/props";
      export { createRound, EYE } from "./src/insane/scene/round";
      export { createTower } from "./src/insane/scene/tower";
      export { rng } from "./src/insane/scene/util";
    `,
  },
  bundle: true,
  write: false,
  globalName: "scene",
});
const browser = await chromium.launch({ executablePath: process.env.CHROMIUM });
try {
  const page = await browser.newPage();
  await page.addScriptTag({ content: bundle.outputFiles[0].text });
  await page.evaluate(() => {
    const { THREE, createProps, createRound, createTower, EYE, rng } = window.scene;
    Math.random = rng(942);
    const check = (ok, message) => { if (!ok) throw new Error(message); };
    const camera = new THREE.PerspectiveCamera(58.7, 16 / 9, 0.1, 1500);
    const props = createProps();
    const tower = createTower(props);
    const wall = new THREE.Mesh(new THREE.BoxGeometry(1, 1, 1));
    wall.scale.set(50, 8, 0.2);
    wall.position.set(0, 3, 80);
    const shots = [];
    const round = createRound(props, tower, [wall], (from, to, hit) => shots.push({ from: from.clone(), to: to.clone(), hit }));
    const bot = round.group.getObjectByName("cutout");
    const tick = (frames) => {
      camera.updateMatrixWorld();
      wall.updateMatrixWorld();
      for (let i = 0; i < frames; i++) {
        round.update({ camera, dt: 1 / 60 });
        round.group.updateMatrixWorld();
      }
    };
    const aim = (target) => round.hitTest(new THREE.Raycaster(camera.position, target.clone().sub(camera.position).normalize()));
    const start = () => {
      round.setState("off");
      round.setState("live");
      tick(65);
    };
    for (const [x, z, yaw] of [[0, 36, 0], [34, 30, Math.PI / 2], [-35, 29, -Math.PI / 2], [0, -39, Math.PI]]) {
      camera.position.set(x, EYE.y, z);
      camera.rotation.set(0, yaw, 0, "YXZ");
      for (let i = 0; i < 30; i++) {
        camera.aspect = i % 2 ? 16 / 9 : 4 / 3;
        camera.updateProjectionMatrix();
        start();
        check(bot.visible, "No target in an open lane");
        const head = bot.position.clone().setY(2.43);
        const ndc = head.clone().project(camera);
        check(Math.abs(ndc.x) < 0.8 && Math.abs(ndc.y) < 0.8 && ndc.z < 1, "Off-screen target");
        check(head.distanceTo(camera.position) >= 10, "Spawn too close");
        check(aim(head)?.head && aim(head.setY(1.55))?.kind === "enemy", "Spawn behind cover");
        check(aim(bot.localToWorld(new THREE.Vector3(0.59, 0.3, 0)))?.kind !== "enemy", "Transparent hit");
      }
    }

    camera.position.copy(EYE);
    camera.rotation.set(0, 0, 0, "YXZ");
    wall.position.z = 33;
    start();
    check(!bot.visible, "Spawn through wall");
    wall.position.z = 80;
    tick(30);
    check(bot.visible, "No retry after clearing wall");
    tick(25);
    wall.position.z = 33;
    tick(30);
    check(aim(bot.position.clone().setY(2.43))?.kind === "cover", "Player hit through wall");
    check(!shots.length, "Bot fired through wall");
    wall.position.z = 80;
    tick(35);
    round.setState("paused");
    tick(90);
    round.setState("live");
    check(!shots.length, "Reaction time carried through cover or advanced while paused");
    tick(22);
    check(shots.length === 1, "Bot failed to reacquire");
    camera.rotation.y = Math.PI;
    tick(60);
    check(shots.length === 1, "Off-screen bot fired");

    // A low obstacle can intercept the offset damage path while the eye still sees the CRT.
    camera.rotation.y = 0;
    start();
    wall.position.set(0, 1.16, 35);
    wall.scale.y = 2.32;
    Math.random = () => 0.1;
    tick(56);
    check(shots.length === 2 && !shots[1].hit && Math.abs(shots[1].to.z - 34.9) < 0.001, "Low cover miss expected, got " + JSON.stringify(shots));
    wall.position.z = 80;
    round.kill();
    tick(85);
    check(bot.visible && shots.length === 2, "Slow replacement or dead bot fired");

    // Score Rush accelerates between hits, including after a pause. The radar follows
    // the current cutout only and must clear immediately on a hit.
    Math.random = rng(405);
    round.setState("off");
    round.setState("live", true);
    tick(65);
    for (let i = 0; i < 10; i++) {
      check(round.target()?.equals(bot.position), "Radar missing the Score Rush target");
      round.kill();
      check(!round.target(), "Dead target remained on radar");
      tick(60);
    }
    round.setState("paused");
    tick(180);
    round.setState("live");
    round.kill();
    tick(35);
    check(round.target() && shots.length === 2, "Score Rush lost its accelerated pace on resume");
  });
  console.log("120 spawns, cover, reaction, pause, hitboxes, respawn and Score Rush radar passed");
} finally {
  await browser.close();
}
