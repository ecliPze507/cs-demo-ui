// Run with Node 24. No demo files, browser or WebAssembly build needed.
import assert from "node:assert/strict";
import fs from "node:fs";
import { compareShots, displayNames, noStop, noTiming, timingGroup, weaponName } from "../src/lib/report/stats.ts";

const first = {
  in_match: 1, round: 2, weapon: "weapon_ak47", verdict: "accurate",
  keys: "counter_strafing", until_accurate: -1,
};
const moving = { ...first, verdict: "moving", until_accurate: 2 };
const shots = [
  first, moving, { ...moving, in_match: 0 }, { ...first, verdict: "unknown" },
  { ...first, verdict: "borderline" }, { ...first, round: 1, keys: "holding", verdict: "in_air" },
  { ...first, round: 0, keys: "unknown", verdict: "recovering", weapon: "" },
];
const groups = compareShots(shots, "Movement");
assert.deepEqual(groups.map(({ name, accurate, moving, total }) => [name, accurate, moving, total]), [
  ["Counter-strafe", 1, 1, 2], ["Key held", 0, 0, 1], ["No key data", 0, 0, 1],
]);
assert.deepEqual(compareShots([], "Movement"), []);
assert.deepEqual(compareShots(shots, "Round").map((g) => g.name), ["No round data", "Round 1", "Round 2"]);
assert.deepEqual(compareShots(shots, "Weapon").map((g) => g.total), [3, 1]);

// Bucket the rounded milliseconds players see in the shot list.
for (const [ticks, expected] of [[-2, noStop], [-1, noTiming], [1, "1–30 ms"], [2, "31–60 ms"], [4, "61–100 ms"], [7, "Over 100 ms"]]) {
  assert.equal(timingGroup({ ...moving, until_accurate: ticks }, 1 / 64), expected);
}
for (const shot of shots.filter((s) => s !== moving)) assert.equal(timingGroup(shot, 1 / 64), null);
console.log("Report groups, exclusions, timing windows and unavailable data passed.");

// Weapons are named as on the panel.
const panel = fs.readFileSync(new URL("../../plugin/cs2-server-plugin/hud_panel_model.cpp", import.meta.url), "utf8");
const table = panel.split("displayNames[] = {")[1].split("};")[0];
assert.deepEqual(displayNames, Object.fromEntries(Array.from(table.matchAll(/\{"(weapon_\w+)", "([^"]+)"\}/g), (m) => [m[1], m[2]])));
assert.equal(weaponName("weapon_knife_karambit"), "Knife");
assert.equal(weaponName(""), "Unknown");
console.log("Weapon names match the panel's.");
