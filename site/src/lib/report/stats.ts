import type { Shot } from "./types";

export const movement = {
  counter_strafing: "Counter-strafe",
  holding: "Key held",
  gliding: "Key released",
  other: "Other input",
  unknown: "No key data",
};

// The panel's names (HudWeaponDisplayName in hud_panel_model.cpp; scripts/check-report.mjs compares the two).
export const displayNames: Record<string, string> = {
  weapon_ak47: "AK-47", weapon_m4a1: "M4A4", weapon_m4a1_silencer: "M4A1-S", weapon_awp: "AWP",
  weapon_ssg08: "SSG 08", weapon_aug: "AUG", weapon_sg556: "SG 553", weapon_famas: "FAMAS",
  weapon_galilar: "Galil AR", weapon_scar20: "SCAR-20", weapon_g3sg1: "G3SG1", weapon_glock: "Glock-18",
  weapon_usp_silencer: "USP-S", weapon_hkp2000: "P2000", weapon_p250: "P250", weapon_fiveseven: "Five-SeveN",
  weapon_tec9: "Tec-9", weapon_cz75a: "CZ75-Auto", weapon_elite: "Dual Berettas", weapon_deagle: "Desert Eagle",
  weapon_revolver: "R8 Revolver", weapon_mac10: "MAC-10", weapon_mp9: "MP9", weapon_mp7: "MP7",
  weapon_mp5sd: "MP5-SD", weapon_ump45: "UMP-45", weapon_p90: "P90", weapon_bizon: "PP-Bizon", weapon_nova: "Nova",
  weapon_xm1014: "XM1014", weapon_sawedoff: "Sawed-Off", weapon_mag7: "MAG-7", weapon_m249: "M249",
  weapon_negev: "Negev", weapon_taser: "Zeus x27", weapon_hegrenade: "HE Grenade", weapon_flashbang: "Flashbang",
  weapon_smokegrenade: "Smoke", weapon_molotov: "Molotov", weapon_incgrenade: "Incendiary", weapon_decoy: "Decoy",
  weapon_c4: "C4", weapon_healthshot: "Medi-Shot",
};
export const weaponName = (weapon: string) =>
  displayNames[weapon] ??
  (weapon.includes("knife") || weapon === "weapon_bayonet" ? "Knife" : weapon.replace(/^weapon_/, "") || "Unknown");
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
  const groups = new Map<string, { name: string; total: number; accurate: number; moving: number; round: number }>();
  for (const shot of shots) {
    if (!shot.in_match || shot.verdict === "unknown" || shot.verdict === "borderline") continue;
    const name = groupName(shot, by);
    const group = groups.get(name) ?? { name, total: 0, accurate: 0, moving: 0, round: shot.round };
    group.total++;
    if (shot.verdict === "accurate") group.accurate++;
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
