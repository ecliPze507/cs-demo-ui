// Run against the built site, e.g. npm run preview, then npm run check:landing.
// Pass a different localhost origin as the first argument. Set CHROMIUM for a system installation.
import assert from "node:assert/strict";
import { chromium } from "playwright";

const origin = process.argv[2] ?? "http://localhost:4321";
const sizes = [
  [320, 568], [375, 667], [390, 844], [430, 932], [568, 320], [667, 375],
  [844, 390], [768, 1024], [1024, 768], [1024, 600], [1366, 768], [1920, 1080],
];
const browser = await chromium.launch({
  executablePath: process.env.CHROMIUM,
  args: ["--enable-unsafe-swiftshader"],
});
const errors = [];
const games = [
  { title: "Defuse", path: "/play/defuse/", counter: "Moving", legacy: "?mode=round" },
  { title: "Score Rush", path: "/play/score-rush/", counter: "Points", legacy: "?mode=round&challenge=rush" },
];

try {
  const page = await browser.newPage({ viewport: { width: 680, height: 480 }, hasTouch: true });
  page.on("pageerror", e => errors.push(e.message));
  await page.goto(origin + "/play/?capture");
  await page.waitForFunction(() => window.__cap);
  await page.evaluate(() => window.__cap.ready);
  assert.equal(await page.locator("h1").textContent(), "Play online");
  const links = page.locator("nav a");
  assert.deepEqual(await links.evaluateAll(items => items.map(a => a.pathname)), games.map(g => g.path));

  for (const [width, height] of sizes) {
    await page.setViewportSize({ width, height });
    await page.waitForFunction(() => window.__cap.info().drawingBuffer[0] === innerWidth);
    const centers = await page.evaluate(() => {
      const c = window.__cap;
      c.step(0.5);
      return [0, 1].map(i => {
        const { x, y } = c.cardNdc(i);
        return [(1 + x) * innerWidth / 2, (1 - y) * innerHeight / 2];
      });
    });
    for (const [x, y] of centers) {
      await page.mouse.move(x, y);
      assert(await page.locator("canvas.over").count(), `Card missed at ${width} × ${height}`);
      await page.mouse.move(width / 2, height / 2);
      assert.equal(await page.locator("canvas.over").count(), 0);
    }
  }
  console.log("Both 3D cards picked at", sizes.length, "sizes");
  await page.setViewportSize({ width: 680, height: 480 });
  await page.goto(origin + "/insane/");
  await page.waitForURL(origin + "/play/");
  for (const [i, { title, path, counter, legacy }] of games.entries()) {
    await page.locator("main.live canvas").waitFor();
    await page.locator(".home").focus();
    for (let tab = 0; tab <= i; tab++) await page.keyboard.press("Tab");
    assert.equal(await page.locator(":focus").getAttribute("href"), path);
    // Hit the meshes in the running courtyard. A tap has no preceding mouse move.
    if (i === 0) await page.mouse.click(140, 240);
    else await page.touchscreen.tap(540, 240);
    await page.waitForURL(origin + path);
    assert.equal(await page.locator("#round-title").textContent(), title);
    await page.locator(".round-menu .cs-btn:enabled").waitFor();
    await page.keyboard.press("Enter");
    await page.locator('.round-hud[data-live="true"]').waitFor();
    assert.equal(await page.locator(".scorebar .team.t span").textContent(), counter);
    const score = await page.locator(".round-hud .scorebar").boundingBox();
    const combo = await page.locator(".round-defuse").boundingBox();
    assert.ok(score.y + score.height <= combo.y, "Progress obscures the score");
    await page.goto(origin + "/insane/" + legacy, { waitUntil: "commit" });
    await page.waitForURL(origin + path);
    assert.equal(await page.locator("#round-title").textContent(), title);
    await page.getByRole("link", { name: "Back to games" }).click();
    await page.waitForURL(origin + "/play/");
    console.log(title, "start, legacy link and return passed");
  }

  await page.addInitScript(() => {
    const get = HTMLCanvasElement.prototype.getContext;
    HTMLCanvasElement.prototype.getContext = function(type, ...args) {
      return type.startsWith("webgl") ? null : get.call(this, type, ...args);
    };
  });
  await page.goto(origin + "/play/");
  await page.getByText(/WebGL is unavailable/).waitFor();
  await links.first().press("Enter");
  await page.getByText("WebGL unavailable").waitFor();
  await page.getByRole("link", { name: "Back to games" }).click();
  await page.waitForURL(origin + "/play/");
  assert.deepEqual(errors, []);
} finally {
  await browser.close();
}
