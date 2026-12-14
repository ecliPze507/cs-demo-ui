// Ground movement as CS2 runs it on a 64-tick server with its default convars: friction, then acceleration toward
// the held keys' direction, once a tick, on the horizontal plane. scripts/check-movement.mjs compares it with
// KSCERATO's demo ticks. No imports, so that script can load it in Node.

export const TICK = 1 / 64;
export const ACCELERATE = 5.5; // sv_accelerate
export const FRICTION = 5.2; // sv_friction
export const STOP_SPEED = 80; // sv_stopspeed
export const AK_SPEED = 215; // the AK-47's max speed, its wish speed (sv_accelerate_use_weapon_speed)

export interface Vec2 {
  x: number;
  z: number;
}

/** One tick on the plane. `v` is the velocity in u/s and changes in place; `wish` is the keys' direction, a unit
 *  vector or zero (no keys, or opposite keys together). A diagonal is no faster than a straight line. */
export function moveTick2(v: Vec2, wish: Vec2, maxSpeed = AK_SPEED, accelerationSpeed = maxSpeed): Vec2 {
  const speed = Math.hypot(v.x, v.z);
  if (speed >= 0.1) {
    const drop = Math.max(speed, STOP_SPEED) * FRICTION * TICK;
    const k = Math.max(0, speed - drop) / speed;
    v.x *= k;
    v.z *= k;
  }
  if (wish.x !== 0 || wish.z !== 0) {
    const add = maxSpeed - (v.x * wish.x + v.z * wish.z);
    if (add > 0) {
      const a = Math.min(ACCELERATE * TICK * accelerationSpeed, add);
      v.x += a * wish.x;
      v.z += a * wish.z;
    }
  }
  return v;
}

/** The same along one axis: `wish` -1, 0 or 1. */
export function moveTick(v: number, wish: number, maxSpeed = AK_SPEED): number {
  return moveTick2({ x: v, z: 0 }, { x: wish, z: 0 }, maxSpeed).x;
}
