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
    await page.goto(origin + "/insane/?capture");
    const landing = page.locator(mode === "static" ? ".static-hero .landing" : ".intro .landing");
    await landing.waitFor();
    if (mode === "fallback") await page.waitForSelector(".insane-fallback");
    if (mode === "webgl") {
      await page.waitForFunction(() => window.__cap);
      await page.evaluate(() => window.__cap.ready);
      assert.equal(await landing.locator(".landing-actions a.cs-btn-ghost").getAttribute("href"), "/insane/?mode=round");
      assert.equal(await landing.locator(".landing-actions a.cs-btn").count(), 1);
      assert.equal(await landing.locator(".landing-sections a").count(), 6);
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
    }
    for (const [width, height] of sizes) {
      await page.setViewportSize({ width, height });
      if (mode === "webgl") {
        await page.waitForFunction(() => window.__cap.info().drawingBuffer[0] === innerWidth);
      }
      const issues = await landing.evaluate(async (root) => {
        await document.fonts.ready;
        const rect = (selector) => root.querySelector(selector).getBoundingClientRect();
        const bad = [];
        const top = rect("h1").top;
        if (rect("header").bottom > top) bad.push("header overlaps copy");
        if (rect(".landing-actions").bottom > innerHeight - 46) bad.push("actions overlap footer");
        if (document.documentElement.scrollWidth > innerWidth) bad.push("horizontal overflow");
        for (const el of root.querySelectorAll("header a, .landing-actions > *, h1")) {
          const r = el.getBoundingClientRect();
          if (!r.width) continue;
          if (r.left < 0 || r.right > innerWidth || r.top < 0 || r.bottom > innerHeight) bad.push(el.innerText);
          const hit = document.elementFromPoint(r.x + r.width / 2, r.y + r.height / 2);
          if (el.matches("a,button") && !el.contains(hit)) bad.push("obscured " + el.innerText);
        }
        if (window.__cap) {
          const cap = window.__cap;
          cap.pointer(0, 0);
          cap.step(4);
          const links = [...root.querySelectorAll(".landing-sections a")];
          const centers = links.map((_, i) => cap.cardNdc(i));
          centers.forEach(({ x, y }, i) => {
            const id = links[i].hash.slice(1);
            const hit = document.elementFromPoint((1 + x) * innerWidth / 2, (1 - y) * innerHeight / 2);
            if (!hit?.closest(".insane-hero") || hit.closest("a,button,input,[data-no-shoot]"))
              bad.push("obscured card " + id);
            cap.pointer(x, y);
            if (cap.pick() !== id || !document.getElementById(id)) bad.push("wrong card destination " + id);
          });
          cap.pointer(0, 0);
        }
        return bad;
      });
      if (issues.length) errors.push({ mode, width, height, issues });
    }
    console.log(mode, sizes.length, "sizes checked");
    if (mode === "webgl") {
      // Capture mode freezes hover. Even without a hover frame, pressing a card must not shoot.
      const [card, tower] = await page.evaluate(() => {
        const c = window.__cap;
        return [c.cardNdc(0), c.monitorNdc()].map(({ x, y }) => [(1 + x) * innerWidth / 2, (1 - y) * innerHeight / 2]);
      });
      const ammo = page.locator(".menu-ammo");
      await page.mouse.click(...card);
      assert.equal(await ammo.count(), 0, "Card press fired");
      await landing.locator(".landing-actions a.cs-btn-ghost").dispatchEvent("pointerdown", { button: 0 });
      assert.equal(await ammo.count(), 0, "Button press fired");
      await page.mouse.click(...tower);
      assert.equal(await ammo.locator("b").textContent(), "29");
      await page.mouse.down();
      await page.waitForFunction(() => Number(document.querySelector(".menu-ammo b")?.textContent) < 28);
      await page.mouse.up();
      await page.keyboard.press("r");
      await page.getByText("Reloading").waitFor();
      await ammo.waitFor({ state: "detached" });
      assert.ok(await landing.isVisible());
      console.log("Menu shooting, hold, reload and card protection passed");

      // Free flight uses A, D and Escape; they remain inert after returning to the menu.
      await page.keyboard.press("Backquote");
      await page.getByLabel("Command").fill("noclip 1");
      await page.keyboard.press("Enter");
      await page.locator(".flight").waitFor();
      await page.keyboard.press("a");
      await page.keyboard.press("d");
      await page.keyboard.press("Escape");
      await page.locator(".flight").waitFor({ state: "detached" });
      assert.ok(await landing.isVisible(), "Leaving noclip must return to the menu");
      await landing.locator(".landing-sections a").first().focus();
      await page.keyboard.press("Tab");
      assert.equal(await page.locator(":focus").getAttribute("href"), "#start");
      await landing.locator(".landing-actions a.cs-btn").focus();
      await page.keyboard.press("a");
      await page.keyboard.press("d");
      assert.ok(await landing.isVisible(), "A and D must not change the menu");
      await page.keyboard.press("Escape");
      await page.locator(".stage-reveal").waitFor();
      await page.locator('.reveal-hud a[href="#download"]').click();
      await page.waitForFunction(() => window.scrollY > 100);
      console.log("Keyboard intro and section navigation passed");
      await page.setViewportSize({ width: 680, height: 480 });
      await page.goto(origin + "/insane/?capture&mode=round");
      await page.waitForFunction(() => window.__cap);
      await page.getByRole("button", { name: /Score Rush/ }).focus();
      await page.keyboard.press("Enter");
      assert.equal(await page.locator("#round-title").textContent(), "Score Rush");
      await page.keyboard.press("Enter");
      await page.locator('.round-hud[data-live="true"]').waitFor();
      assert.equal(await page.locator(".scorebar .team.t span").textContent(), "Points");
      const score = await page.locator(".round-hud .scorebar").boundingBox();
      const combo = await page.locator(".round-defuse").boundingBox();
      assert.ok(score.y + score.height <= combo.y, "Combo obscures the score");
      console.log("Score Rush keyboard selection and compact HUD passed");
    }
    await page.close();
  }
  assert.deepEqual(errors, []);
} finally {
  await browser.close();
}
