// Run from site/ with node scripts/check-release.mjs.
import assert from "node:assert/strict";
import { build } from "esbuild";

const { outputFiles } = await build({ entryPoints: ["worker.ts"], bundle: true, format: "esm", write: false });
const { default: worker } = await import("data:text/javascript;base64," + Buffer.from(outputFiles[0].contents).toString("base64"));
const request = new Request("https://cope.run/api/release");
const read = () => worker.fetch(request, { RELEASE_TOKEN: "test" });
const assets = [{ name: "cs-demo-ui-windows-x64.zip" }, { name: "SHA256SUMS.txt" }];
let now = 0;
Date.now = () => now;
let reply = new Response(null, { status: 404 });
globalThis.fetch = async (url, options) => {
  assert.equal(url, "https://api.github.com/repos/kauffinger/cs-demo-ui/releases/latest");
  assert.equal(options.headers.get("Authorization"), "Bearer test");
  return reply.clone();
};

assert.equal((await read()).status, 503);
reply = Response.json({ tag_name: "v1.16.0", assets: assets.slice(0, 1) });
assert.equal((await read()).status, 503);
reply = Response.json({ tag_name: "v1.16.0/other", assets });
assert.equal((await read()).status, 503);
reply = Response.json({ tag_name: "v1.16.0", assets, body: "private notes" });
assert.equal(await (await read()).text(), "v1.16.0");
reply = Response.json({ tag_name: "v1.17.0", assets });
assert.equal(await (await read()).text(), "v1.16.0");
now += 60_000;
assert.equal(await (await read()).text(), "v1.17.0");
console.log("Release lookup and cache refresh passed");
