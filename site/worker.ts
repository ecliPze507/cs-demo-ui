import { RELEASE_API, ZIP } from "./src/panorama/site";

let cached: { tag: string; expires: number } | undefined;

export default {
  async fetch(request: Request, env: { RELEASE_TOKEN?: string; ASSETS: { fetch(request: Request): Promise<Response> } }) {
    if (new URL(request.url).pathname !== "/api/release" || request.method !== "GET") {
      return env.ASSETS.fetch(request);
    }
    const unavailable = () => new Response(null, { status: 503 });
    if (!cached || cached.expires <= Date.now()) {
      const headers = new Headers({ "User-Agent": "cope.run" });
      if (env.RELEASE_TOKEN) headers.set("Authorization", "Bearer " + env.RELEASE_TOKEN);
      try {
        const response = await fetch(RELEASE_API, { headers, redirect: "error", signal: AbortSignal.timeout(5000) });
        if (!response.ok) return unavailable();
        const { tag_name: tag, assets } = await response.json();
        const names = new Set(assets.map((asset: { name: string }) => asset.name));
        if (typeof tag !== "string" || !/^v\d+\.\d+\.\d+$/.test(tag) ||
            !names.has(ZIP) || !names.has("SHA256SUMS.txt")) return unavailable();
        cached = { tag, expires: Date.now() + 60_000 };
      } catch {
        return unavailable();
      }
    }
    // Only the validated tag is public. Downloads still go directly to GitHub.
    return new Response(cached.tag, { headers: { "Cache-Control": "no-store" } });
  },
};
