import type { Shot } from "./types";

export const movement = {
  counter_strafing: "Counter-strafe",
  holding: "Key held",
  gliding: "Key released",
  other: "Other input",
  unknown: "No key data",
};

const displayNames: Record<string, string> = {
  weapon_ak47: "AK-47", weapon_m4a1_silencer: "M4A1-S", weapon_m4a1: "M4A4",
  weapon_usp_silencer: "USP-S", weapon_elite: "Dual Berettas", weapon_hkp2000: "P2000",
};
export const weaponName = (weapon: string) =>
  displayNames[weapon] ?? (weapon.replace(/^weapon_/, "").replace(/_/g, " ").toUpperCase() || "Unknown");
export type Dimension = "Movement" | "Weapon" | "Round";

export function groupName(shot: Shot, by: Dimension) {
  switch (by) {
    case "Movement": return movement[shot.keys];
    case "Weapon": return weaponName(shot.weapon);
    case "Round": return shot.round ? `Round ${shot.round}` : "No round data";
  }
}

// Match SummarizeBursts. The native summary's key counts only cover moving shots,
// so use the shot records to include successful attempts in each denominator.
export function compareShots(shots: Shot[], by: Dimension) {
  const groups = new Map<string, { name: string; total: number; ready: number; moving: number; round: number }>();
  for (const shot of shots) {
    if (!shot.in_match || shot.verdict === "unknown" || shot.verdict === "borderline") continue;
    const name = groupName(shot, by);
    const group = groups.get(name) ?? { name, total: 0, ready: 0, moving: 0, round: shot.round };
    group.total++;
    if (shot.verdict === "accurate") group.ready++;
    if (shot.verdict === "moving") group.moving++;
    groups.set(name, group);
  }
  return [...groups.values()].sort((a, b) => by === "Round" ? a.round - b.round : b.total - a.total);
}

export const windows = ["1–30 ms", "31–60 ms", "61–100 ms", "Over 100 ms"];

export const noStop = "No stop within 0.5 s";
export const noTiming = "Timing unavailable";

export function timingGroup(shot: Shot, interval: number) {
  if (!shot.in_match || shot.verdict !== "moving") return null;
  if (shot.until_accurate === -2) return noStop; // kHudKeptMoving
  if (shot.until_accurate <= 0) return noTiming;
  const ms = Math.round(shot.until_accurate * interval * 1000);
  return windows[ms <= 30 ? 0 : ms <= 60 ? 1 : ms <= 100 ? 2 : 3];
}
