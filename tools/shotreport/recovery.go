package main

import "math"

// The burst rule, as the HUD's (plugin/cs2-server-plugin/hud_recovery.h): a shot starts a new burst once the gun has
// recovered from the shot before it. The firing inaccuracy falls by a factor of 10 every recovery time: the gun's
// standing or crouched one (FL_DUCKING on the tick), moved to its final one as the recoil index of the tick before,
// rounded down, goes between the transition's bullets. The recoil index goes up by 1 a shot and, a tick after the
// gun could fire again, falls to a hundredth a second. Recovered: the ticks since the shot before, each a share of
// its recovery time, add up to one (docs/validation.md, finding 39).

// recoilIndexDecayPerSecond is kRecoilIndexDecayPerSecond in hud_recovery.cpp: 2 ln 10.
const recoilIndexDecayPerSecond = 4.605170185988091

// recoveredProgress: the ticks' shares of their recovery times have added up to one, give or take float rounding (as
// hud_recovery.cpp compares).
const recoveredProgress = 1 - 1e-9

// weaponRecovery is HudWeaponRecovery: seconds, from the game's weapon data (m_flRecoveryTime*).
type weaponRecovery struct {
	stand, standFinal, crouch, crouchFinal     float64
	transitionStartBullet, transitionEndBullet int
}

// time is HudRecoveryTimeFor: the recovery time on a tick, standing or crouched, the final one late in a spray.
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
	burstUnknown   burstStart = iota // the first shot the clock saw
	burstStarts                      // the gun had recovered from the shot before, or it was another gun's
	burstContinues                   // it hadn't
)

// recoveryClock is HudRecoveryClock: one player's gun recovery, shot by shot.
type recoveryClock struct {
	hasShot      bool
	lastShotTick int
	weapon       *weaponSpeed
	weaponMode   int
	recoilIndex  float32 // right after the last shot (a float, as the plugin keeps it)
}

// shot is HudRecoveryClock::Shot. crouched gives the player's stance on a tick; fallbackGap is the rule for a gun
// without data (kHudFallbackBurstGapTicks).
func (c *recoveryClock) shot(tick int, w *weaponSpeed, weaponMode, shots int, tickInterval float64, fallbackGap int,
	crouched func(tick int) bool) burstStart {
	if shots <= 0 {
		return burstContinues
	}
	if c.hasShot && tick <= c.lastShotTick {
		c.recoilIndex += float32(shots)
		return burstContinues
	}
	if tickInterval <= 0 {
		tickInterval = 1.0 / 64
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
		mode := 0
		if c.weaponMode == 1 {
			mode = 1
		}
		delay := int(math.Floor(c.weapon.cycle[mode]/tickInterval + 1))
		gap := tick - c.lastShotTick
		progress := 0.0
		recovered := false
		index = float64(c.recoilIndex)
		for g := 1; g <= gap; g++ {
			// In float, as HudRecoveryTimeFor returns it.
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
	c.recoilIndex = float32(index + float64(shots))
	c.weapon = w
	return start
}
