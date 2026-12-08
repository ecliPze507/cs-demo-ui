// Capture mode for frame-by-frame checks: `?capture` on localhost stops the clock, seeds Math.random and hands the
// scene to window.__cap, so a script can stage it and step time in fixed steps. Off everywhere else.
import { rng } from "./util";

const params = typeof location === "undefined" ? null : new URLSearchParams(location.search);
const local = typeof location !== "undefined" && /^(localhost|127\.0\.0\.1|\[::1\])$/.test(location.hostname);

export const CAPTURE: { seed: number } | null =
  local && params?.has("capture") ? { seed: Number(params.get("seed") ?? 1) || 1 } : null;

let next = rng(1);
/** Restarts Math.random from a point derived from the seed and `k`, so a change in one part's draws can't shift
 *  another's past the next step or event. */
export function reseed(k: number) {
  if (CAPTURE) next = rng((CAPTURE.seed * 7919 + k * 104729) >>> 0);
}
if (CAPTURE) {
  reseed(0);
  Math.random = () => next();
}
