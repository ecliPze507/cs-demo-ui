// Ground movement along the strafe axis, as CS2 runs it on a 64-tick server with its default convars: friction, then
// acceleration toward the held key, once a tick. scripts/check-movement.mjs compares it with KSCERATO's demo ticks.
// No imports, so that script can load it in Node.

export const TICK = 1 / 64;
export const ACCELERATE = 5.5; // sv_accelerate
export const FRICTION = 5.2; // sv_friction
export const STOP_SPEED = 80; // sv_stopspeed
export const AK_SPEED = 215; // the AK-47's max speed, its wish speed (sv_accelerate_use_weapon_speed)

/** One tick. `v` is the velocity along the axis in u/s, `wish` -1, 0 or 1 (A, none or both, D). */
export function moveTick(v: number, wish: number, maxSpeed = AK_SPEED): number {
  const speed = Math.abs(v);
  if (speed >= 0.1) {
    const drop = Math.max(speed, STOP_SPEED) * FRICTION * TICK;
    v *= Math.max(0, speed - drop) / speed;
  }
  if (wish !== 0) {
    const add = maxSpeed - v * wish;
    if (add > 0) v += Math.min(ACCELERATE * TICK * maxSpeed, add) * wish;
  }
  return v;
}
