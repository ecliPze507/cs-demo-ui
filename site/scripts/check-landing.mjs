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
try {
  for (const mode of ["static", "fallback", "webgl"]) {
    const page = await browser.newPage({ javaScriptEnabled: mode !== "static" });
    page.on("pageerror", (e) => errors.push(e.message));
    if (mode === "fallback") {
      await page.addInitScript(() => {
        const get = HTMLCanvasElement.prototype.getContext;
        HTMLCanvasElement.prototype.getContext = function (type, ...args) {
          return type.startsWith("webgl") ? null : get.call(this, type, ...args);
        };
      });
    }
    await page.goto(origin + "/?capture");
    const landing = page.locator(mode === "static" ? ".static-hero .landing" : ".intro .landing");
    await landing.waitFor();
    if (mode === "fallback") await page.waitForSelector(".insane-fallback");
    if (mode === "webgl") {
      await page.waitForFunction(() => window.__cap);
      await page.evaluate(() => window.__cap.ready);
      assert.equal(await landing.locator(".landing-actions a").getAttribute("href"), "/?mode=round");
    }
    for (const [width, height] of sizes) {
      await page.setViewportSize({ width, height });
      const issues = await landing.evaluate(async (root) => {
        await document.fonts.ready;
        const rect = (selector) => root.querySelector(selector).getBoundingClientRect();
        const bad = [];
        const kicker = rect(".landing-kicker");
        const top = kicker.height ? kicker.top : rect("h1").top;
        if (rect("header").bottom > top) bad.push("header overlaps copy");
        if (rect(".landing-actions").bottom > innerHeight - 46) bad.push("actions overlap footer");
        if (document.documentElement.scrollWidth > innerWidth) bad.push("horizontal overflow");
        for (const el of root.querySelectorAll("a,button,h1")) {
          const r = el.getBoundingClientRect();
          if (!r.width) continue;
          if (r.left < 0 || r.right > innerWidth || r.top < 0 || r.bottom > innerHeight) bad.push(el.innerText);
          const hit = document.elementFromPoint(r.x + r.width / 2, r.y + r.height / 2);
          if (el.matches("a,button") && !el.contains(hit)) bad.push("obscured " + el.innerText);
        }
        return bad;
      });
      if (issues.length) errors.push({ mode, width, height, issues });
    }
    console.log(mode, sizes.length, "sizes checked");
    if (mode === "webgl") {
      await page.setViewportSize({ width: 1366, height: 768 });
      await page.waitForFunction(() => window.__cap.info().drawingBuffer[0] === 1366);
      const stats = await page.evaluate(() => {
        window.__cap.stage("dark");
        window.__cap.step(5);
        window.__cap.render();
        return window.__cap.info();
      });
      console.log("Opening scene", stats.scene, "texture bytes", stats.textureBytes);
      assert.ok(stats.scene.calls > 0);
      await page.keyboard.press("a");
      await page.keyboard.press("d");
      await page.locator(".stage-stop").waitFor();
      await page.keyboard.press("Space");
      await page.locator(".stage-reveal").waitFor();
      await page.locator('.reveal-hud a[href="#download"]').click();
      await page.waitForFunction(() => window.scrollY > 100);
      console.log("Keyboard intro and section navigation passed");
    }
    await page.close();
  }
  assert.deepEqual(errors, []);
} finally {
  await browser.close();
}
