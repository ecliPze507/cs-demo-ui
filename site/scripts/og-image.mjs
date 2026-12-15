// Makes public/og.jpg, the link preview image: the homepage's hero at 1200x630.
// Run after astro build and preview; pass another origin as the first argument. Set CHROMIUM for a system browser.
import { chromium } from "playwright";

const origin = process.argv[2] ?? "http://localhost:4321";
const browser = await chromium.launch({ executablePath: process.env.CHROMIUM });
try {
  // A 960 px layout at 1.25x, so the text is large enough in a small preview. Reduced motion: the example shot's trace
  // is drawn whole, not caught mid-animation.
  const page = await browser.newPage({ viewport: { width: 960, height: 504 }, deviceScaleFactor: 1.25, bypassCSP: true, reducedMotion: "reduce" });
  await page.goto(origin + "/");
  await page.evaluate(() => document.fonts.ready);
  await page.addStyleTag({
    content: `
      .pg-bar, .pg-skip, .hm-launch, .hm-ways, .ft, #cope { display: none !important; }
      main { min-height: 504px; display: grid; align-content: center; }
      .hm-intro { padding: 0 !important; margin: 0 !important; }
      .hm-intro a { text-decoration: none !important; }
    `,
  });
  await page.waitForTimeout(500);
  await page.screenshot({ path: new URL("../public/og.jpg", import.meta.url).pathname, type: "jpeg", quality: 88 });
} finally {
  await browser.close();
}
