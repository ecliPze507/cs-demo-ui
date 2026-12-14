import { RELEASE_API, ZIP } from "./src/panorama/site";

type Entry = { tag: string | null; expires: number };
type State = {
  storage: {
    get(key: string): Promise<Entry | undefined>;
    put(key: string, value: Entry): Promise<void>;
  };
  blockConcurrencyWhile<T>(callback: () => Promise<T>): Promise<T>;
};
type Env = {
  RELEASE_TOKEN?: string;
  ASSETS: { fetch(request: Request): Promise<Response> };
  RELEASE_CACHE: { getByName(name: string): { fetch(url: string): Promise<Response> } };
};

async function latestTag(token?: string): Promise<string | null> {
  const headers = new Headers({ "User-Agent": "cope.run" });
  if (token) headers.set("Authorization", "Bearer " + token);
  try {
    const response = await fetch(RELEASE_API, { headers, redirect: "error", signal: AbortSignal.timeout(5000) });
    if (!response.ok) return null;
    const { tag_name: tag, assets } = await response.json();
    const names = new Set(assets.map((asset: { name: string }) => asset.name));
    if (typeof tag === "string" && /^v\d+\.\d+\.\d+$/.test(tag) &&
        names.has(ZIP) && names.has("SHA256SUMS.txt")) return tag;
  } catch {
    // Use GitHub's latest links until the next refresh.
  }
  return null;
}

// One named Durable Object serializes refreshes across all locations. Persist
// failures too, so a GitHub outage can't turn every visit into a retry.
export class ReleaseCache {
  constructor(private state: State, private env: Env) {}

  async fetch() {
    return this.state.blockConcurrencyWhile(async () => {
      let entry = await this.state.storage.get("release");
      if (!entry || entry.expires <= Date.now()) {
        const tag = await latestTag(this.env.RELEASE_TOKEN);
        entry = { tag, expires: Date.now() + 3_600_000 };
        await this.state.storage.put("release", entry);
      }
      return Response.json(entry);
    });
  }
}

// Warm Workers and browsers can reuse the result up to the same deadline.
let cached: Entry | undefined;

export default {
  async fetch(request: Request, env: Env) {
    if (new URL(request.url).pathname !== "/api/release" || request.method !== "GET") {
      return env.ASSETS.fetch(request);
    }
    if (!cached || cached.expires <= Date.now()) {
      const cache = env.RELEASE_CACHE.getByName("latest");
      const response = await cache.fetch("https://cache/release");
      if (!response.ok) return new Response(null, { status: 503 });
      cached = await response.json() as Entry;
    }
    const seconds = Math.max(0, Math.floor((cached.expires - Date.now()) / 1000));
    return new Response(cached.tag, {
      status: cached.tag ? 200 : 503,
      headers: { "Cache-Control": `public, max-age=${seconds}` },
    });
  },
};
