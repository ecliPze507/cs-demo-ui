// Run after astro build and preview. Set CHROMIUM to use a system browser.
import { createHash } from "node:crypto";
import assert from "node:assert/strict";
import { chromium } from "playwright";

const browser = await chromium.launch({ executablePath: process.env.CHROMIUM });
try {
  for (const javaScriptEnabled of [true, false]) {
    const page = await browser.newPage({ javaScriptEnabled, reducedMotion: "reduce" });
    const home = process.argv[2] ?? "http://localhost:4321/";
    await page.goto(home);
    await page.evaluate(() => document.fonts.ready);
    const choices = page.locator(".hm-ways a");
    assert.deepEqual(await choices.evaluateAll(links => links.map(a => a.getAttribute("href"))), [
      "/report/", "https://steamcommunity.com/sharedfiles/filedetails/?id=3854129104",
    ]);
    assert.equal(await page.locator("main .cs-btn").getAttribute("href"), "/report/");
    assert.equal(await page.locator('a[href="/insane/"]').count(), 1);
    // Both no-install options should be apparent before the Windows instructions.
    const setup = page.locator(".hm-windows > summary");
    for (const [width, height] of [[390, 844], [1280, 800]]) {
      await page.setViewportSize({ width, height });
      const bottom = await choices.last().evaluate(a => a.getBoundingClientRect().bottom);
      assert(bottom <= height, `Practice link below viewport at ${width}px`);
    }
    const download = page.locator('.hm-get a[href$="/releases/latest"]');
    assert.equal(await download.count(), 1);
    assert.equal(await download.isVisible(), false);
    await setup.press("Enter");
    await download.waitFor({ state: "visible" });
    assert.equal(await download.getAttribute("target"), "_blank");
    const before = await page.locator("#cope").innerText();
    for (const warning of ["unsigned", "VAC is off", "SHA256SUMS.txt"]) {
      assert(before.includes(warning) && before.indexOf(warning) < before.indexOf(await download.innerText()));
    }
    assert.equal(await page.locator("#zip-check").isVisible(), javaScriptEnabled);
    if (javaScriptEnabled) await checkZip(page);
    for (const summary of await page.locator("#cope summary").all()) await summary.press("Enter");
    assert.match(await page.locator("#checksum").innerText(), /Get-FileHash.*cs-demo-ui-windows-x64.zip/);
    assert.equal(await page.locator("[data-copy=checksum]").isVisible(), javaScriptEnabled);
    for (const width of [320, 390, 768, 1366]) {
      await page.setViewportSize({ width, height: 800 });
      assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), String(width));
    }
    await setup.press("Space");
    assert.equal(await download.isVisible(), false);
    // Links from the FAQ and older bookmarks should reveal the correct nested section.
    for (const hash of ["#safe", "#cope"]) {
      await page.goto(home + hash);
      await page.locator(hash).waitFor({ state: "visible" });
      assert(await download.isVisible());
      await setup.press("Enter");
    }
    console.log("Homepage passed, JavaScript enabled:", javaScriptEnabled);
    await page.close();
  }
} finally {
  await browser.close();
}

async function checkZip(page) {
  const requests = [];
  page.on("request", request => requests.push(request.url()));
  const zip = page.locator("#archive");
  const sums = page.locator("#sums");
  const output = page.locator("#zip-check output");
  const file = (name, buffer) => ({ name, buffer, mimeType: "application/octet-stream" });
  const archive = Buffer.from("504b0506" + "00".repeat(18), "hex"); // Empty ZIP
  const hash = createHash("sha256").update(archive).digest("hex").toUpperCase();
  const entry = hash + "  cs-demo-ui-windows-x64.zip\r\n";
  const manifest = text => sums.setInputFiles(file("SHA256SUMS.txt", Buffer.from(text)));
  const expectState = async state => {
    await page.locator('#zip-check output[data-state="' + state + '"]').waitFor({ timeout: 3000 });
  };

  await zip.setInputFiles(file("cs-demo-ui-windows-x64 (1).zip", archive));
  await manifest(hash + "  symbols.zip\r\n" + entry);
  await expectState("match");
  const altered = Buffer.from(archive);
  altered[5] ^= 1;
  await zip.setInputFiles(file("changed.zip", altered));
  await expectState("error");
  assert.match(await output.innerText(), /No match/);
  await zip.setInputFiles(file("original.zip", archive));
  await expectState("match");
  for (const invalid of [entry + entry, entry.slice(1), hash + "  symbols.zip"]) {
    await manifest(invalid);
    await expectState("error");
    assert.match(await output.innerText(), /unique checksum/);
  }
  await manifest(entry);
  await expectState("match");
  await manifest(entry.replace("-windows", "-1.14.1-windows"));
  await expectState("match");
  await sums.setInputFiles([]);
  assert.equal(await output.getAttribute("data-state"), "");
  assert.deepEqual(requests, []);
}
