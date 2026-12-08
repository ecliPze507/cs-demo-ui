// Checks src/lib/movement.ts against KSCERATO's demo ticks (src/lib/trace.ts): from each tick's speed, one tick of
// movement with the key he held should give the next tick's speed. Run: npm run check:movement (Node 23.6 and later;
// Node 22 needs --experimental-strip-types).
import { moveTick } from "../src/lib/movement.ts";
import { FIRST, SPEED, accurateSpeed } from "../src/lib/trace.ts";

const at = (tick) => SPEED[tick - FIRST];
// Velocity along the key: +1 when he moves with the key he holds, -1 against it (a counter-strafe).
const windows = [
  { name: "D held, full speed", from: -52, to: -39, sign: 1 },
  { name: "A held, full speed", from: -11, to: -6, sign: 1 },
  { name: "Counter-strafe, D against A", from: -4, to: -4, sign: -1 },
  { name: "Counter-strafe, D against A", from: -2, to: -2, sign: -1 },
];
const TOLERANCE = 0.25; // the demo rounds to 0.1 u/s; aligned ticks only

let worst = 0;
for (const w of windows) {
  for (let t = w.from; t <= w.to; t++) {
    const got = Math.abs(moveTick(at(t) * w.sign, 1));
    const err = got - at(t + 1);
    worst = Math.max(worst, Math.abs(err));
    console.log(`${w.name.padEnd(28)} tick ${t}: ${at(t)} -> ${got.toFixed(2)}, demo ${at(t + 1)}, ${err.toFixed(2)}`);
  }
}

// How long a stop takes in the model, for the record.
const ticksUnder = (wish) => {
  let v = 215;
  let n = 0;
  while (!accurateSpeed(Math.abs(v))) {
    v = moveTick(v, wish);
    n++;
  }
  return n;
};
console.log(`From 215 u/s to accurate: counter-strafe ${ticksUnder(-1)} ticks, key released ${ticksUnder(0)} ticks`);
console.log(`Worst error ${worst.toFixed(2)} u/s, tolerance ${TOLERANCE}`);
if (worst > TOLERANCE) process.exit(1);
