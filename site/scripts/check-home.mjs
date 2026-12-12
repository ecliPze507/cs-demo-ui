// Run after astro build and preview. Set CHROMIUM to use a system browser.
import assert from "node:assert/strict";
import { chromium } from "playwright";

const browser = await chromium.launch({ executablePath: process.env.CHROMIUM });
try {
  for (const javaScriptEnabled of [true, false]) {
    const page = await browser.newPage({ javaScriptEnabled, reducedMotion: "reduce" });
    await page.goto(process.argv[2] ?? "http://localhost:4321/");
    const choices = page.locator(".hm-ways a");
    assert.deepEqual(await choices.evaluateAll(links => links.map(a => a.getAttribute("href"))), [
      "/report/", "https://steamcommunity.com/sharedfiles/filedetails/?id=3854129104", "#cope",
    ]);
    assert.equal(await page.locator("main .cs-btn").getAttribute("href"), "/report/");
    assert.equal(await page.locator('a[href="/insane/"]').count(), 1);
    await choices.last().press("Enter");
    await page.waitForURL("**/#cope");
    const download = page.locator('a[href$=".zip"]');
    assert.equal(await download.count(), 1);
    const before = await page.locator("#cope").innerText();
    for (const warning of ["unsigned", "VAC is off", "SHA256SUMS.txt"]) {
      assert(before.includes(warning) && before.indexOf(warning) < before.indexOf(await download.innerText()));
    }
    assert.match(await page.locator("#checksum").innerText(), /Get-FileHash.*cs-demo-ui-windows-x64.zip/);
    assert.equal(await page.locator("[data-copy=checksum]").isVisible(), javaScriptEnabled);
    for (const summary of await page.locator("summary").all()) await summary.press("Enter");
    for (const width of [320, 390, 768, 1366]) {
      await page.setViewportSize({ width, height: 800 });
      assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), String(width));
    }
    console.log("Homepage passed, JavaScript enabled:", javaScriptEnabled);
    await page.close();
  }
} finally {
  await browser.close();
}
