package main

import "math"

// The HUD's burst rule (hud_recovery.h; finding 39).

// ln 100: CS2's recoil index falls to a hundredth a second.
const recoilIndexDecayPerSecond = 4.605170185988091

const recoveredProgress = 1 - 1e-9

// HudWeaponRecovery.
type weaponRecovery struct {
	stand, standFinal, crouch, crouchFinal     float64
	transitionStartBullet, transitionEndBullet int
}

// HudRecoveryTimeFor.
func (r weaponRecovery) time(crouched bool, recoilIndexFloor int) float64 {
	plain, final := r.stand, r.standFinal
	if crouched {
		plain, final = r.crouch, r.crouchFinal
	}
	start, end := r.transitionStartBullet, r.transitionEndBullet
	var share float64
	switch {
	case end <= start:
		if recoilIndexFloor >= end {
			share = 1
		}
	default:
		share = math.Min(math.Max(float64(recoilIndexFloor-start)/float64(end-start), 0), 1)
	}
	return plain + (final-plain)*share
}

type burstStart int

const (
	burstUnknown burstStart = iota
	burstStarts
	burstContinues
)

// HudRecoveryClock.
type recoveryClock struct {
	hasShot      bool
	lastShotTick int
	weapon       *weaponSpeed
	weaponMode   int
	recoilIndex  float32
}

// HudRecoveryClock::Shot.
func (c *recoveryClock) shot(tick int, w *weaponSpeed, weaponMode int, tickInterval float64, fallbackGap int,
	crouched func(tick int) bool) burstStart {
	if c.hasShot && tick <= c.lastShotTick {
		c.recoilIndex++
		return burstContinues
	}
	decay := math.Exp(-recoilIndexDecayPerSecond * tickInterval)
	var start burstStart
	index := 0.0
	switch {
	case !c.hasShot:
		start = burstUnknown
	case w != c.weapon:
		start = burstStarts
	case w == nil:
		start = burstContinues
		if tick-c.lastShotTick > fallbackGap {
			start = burstStarts
		}
	default:
		delay := int(math.Floor(c.weapon.cycle[clampMode(c.weaponMode)]/tickInterval + 1))
		gap := tick - c.lastShotTick
		progress := 0.0
		recovered := false
		index = float64(c.recoilIndex)
		for g := 1; g <= gap; g++ {
			// HudRecoveryTimeFor returns a float.
			time := float64(float32(c.weapon.recovery.time(crouched(c.lastShotTick+g), int(math.Floor(index)))))
			if time > 0 {
				progress += tickInterval / time
			} else {
				progress += 1
			}
			if g > delay {
				index *= decay
			}
			if !recovered && progress >= recoveredProgress {
				recovered = true
			}
			if recovered && g > delay {
				index *= math.Pow(decay, float64(gap-g))
				break
			}
		}
		start = burstContinues
		if recovered {
			start = burstStarts
		}
	}

	if w != c.weapon {
		index = 0
	}
	c.hasShot = true
	c.lastShotTick = tick
	c.weaponMode = weaponMode
	c.recoilIndex = float32(index + 1)
	c.weapon = w
	return start
}
