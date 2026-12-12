// Fixed camera views on the built site. Pass a localhost origin and an optional screenshot folder.
import assert from "node:assert/strict";
import { mkdir, writeFile } from "node:fs/promises";
import { chromium } from "playwright";

const origin = process.argv[2] ?? "http://localhost:4321";
const output = process.argv[3];
if (output) await mkdir(output, { recursive: true });
const browser = await chromium.launch({
  executablePath: process.env.CHROMIUM,
  args: ["--enable-unsafe-swiftshader"],
});
const errors = [];
try {
  for (const round of [false, true]) {
    const page = await browser.newPage({ viewport: { width: 1366, height: 768 } });
    page.on("pageerror", (e) => errors.push(e.message));
    page.on("console", (message) => {
      if (message.type() === "error") errors.push(message.text());
    });
    await page.goto(origin + "/insane/?capture" + (round ? "&mode=round" : ""));
    await page.waitForFunction(() => window.__cap);
    await page.evaluate(() => window.__cap.ready);
    for (const view of round ? ["lobby", "round", "street"] : ["menu", "reveal"]) {
      const { stats, image } = await page.evaluate(({ view, output }) => {
        const c = window.__cap;
        if (view === "menu" || view === "lobby" || view === "reveal") {
          c.stage(view === "menu" ? "dark" : "reveal");
          c.step(5);
        } else if (view === "round") {
          c.setView(60, 900, 0, 0.06);
          c.setRound("live", true);
          c.step(1.3);
        } else {
          c.setView(-550, 210, 0.95, 0.14);
          c.step(0.25);
        }
        c.render();
        const canvas = document.querySelector(".insane-canvas");
        return { stats: c.info(), image: output && canvas.toDataURL("image/jpeg", 0.94) };
      }, { view, output });
      console.log(view, stats.scene.calls, "calls", stats.scene.triangles, "triangles", stats.textureBytes, "texture bytes");
      // Allow some headroom for font rasterization and frustum-edge differences.
      // Scene counts exclude post-processing and its render targets.
      const { calls, triangles } = stats.scene;
      assert.ok(calls > 0 && calls <= 90, view + " draw calls");
      assert.ok(triangles > 0 && triangles <= 32000, view + " triangles");
      assert.ok(stats.textureBytes < (round ? 22 : 32) * 1024 ** 2, view + " texture budget");
      if (image) await writeFile(output + "/" + view + ".jpg", Buffer.from(image.split(",")[1], "base64"));
    }
    const disposed = await page.evaluate(() => window.__cap.dispose());
    assert.equal(disposed.geometries, 0);
    assert.equal(disposed.textures, 0);
    await page.close();
  }
  assert.deepEqual(errors, []);
} finally {
  await browser.close();
}
