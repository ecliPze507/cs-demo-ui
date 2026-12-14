// Run from site/ with node scripts/check-release.mjs.
import assert from "node:assert/strict";
import { build } from "esbuild";

const { outputFiles } = await build({ entryPoints: ["worker.ts"], bundle: true, format: "esm", write: false });
const source = "data:text/javascript;base64," + Buffer.from(outputFiles[0].contents).toString("base64");
const { default: worker, ReleaseCache } = await import(source);
const request = new Request("https://cope.run/api/release");
const storage = new Map();
const state = { storage: { get: key => storage.get(key), put: (k, v) => storage.set(k, v) },
  blockConcurrencyWhile: fn => fn() };
const env = { RELEASE_TOKEN: "test", RELEASE_CACHE: { getByName(name) {
  assert.equal(name, "latest");
  return new ReleaseCache(state, env);
} } };
const read = () => worker.fetch(request, env);
const assets = [{ name: "cs-demo-ui-windows-x64.zip" }, { name: "SHA256SUMS.txt" }];
const hour = 3_600_000;
let now = 0;
Date.now = () => now;
let calls = 0;
let reply = new Response(null, { status: 404 });
globalThis.fetch = async (url, options) => {
  calls++;
  assert.equal(url, "https://api.github.com/repos/kauffinger/cs-demo-ui/releases/latest");
  assert.equal(options.headers.get("Authorization"), "Bearer test");
  return reply.clone();
};

assert.equal((await read()).status, 503);
assert.equal((await read()).status, 503);
assert.equal(calls, 1);
now += hour;
reply = Response.json({ tag_name: "v1.16.0", assets: assets.slice(0, 1) });
assert.equal((await read()).status, 503);
now += hour;
reply = Response.json({ tag_name: "v1.16.0/other", assets });
assert.equal((await read()).status, 503);
now += hour;
reply = Response.json({ tag_name: "v1.16.0", assets, body: "private notes" });
const first = await read();
assert.equal(await first.text(), "v1.16.0");
assert.equal(first.headers.get("Cache-Control"), "public, max-age=3600");
reply = Response.json({ tag_name: "v1.17.0", assets });
now += hour - 1000;
// A fresh Worker in another location sees the same stored result and deadline.
const other = (await import(source + "#other")).default;
const last = await other.fetch(request, env);
assert.equal(await last.text(), "v1.16.0");
assert.equal(last.headers.get("Cache-Control"), "public, max-age=1");
assert.equal(calls, 4);
now += 1000;
assert.equal(await (await read()).text(), "v1.17.0");
assert.equal(await (await other.fetch(request, env)).text(), "v1.17.0");
assert.equal(calls, 5);
console.log("Shared hourly release lookup and cache refresh passed");
