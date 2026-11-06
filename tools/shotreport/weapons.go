package main

import "sort"

// The accuracy rules, the same as the HUD's (plugin/cs2-server-plugin/hud_weapon.h), so the report and the panel give
// the same verdict for a shot.
const (
	// Up to this fraction of the weapon's current max speed, movement adds no inaccuracy.
	accuracyThresholdFraction = 0.34
	// How far, in u/s, the demo's speed can be from the game's (kHudThresholdSlack, docs/validation.md findings 32
	// and 33). Within this of the threshold either way, the demo can't show which side the game's speed was on, and
	// the side decides: the shot is at the limit. Crouch-walking at full speed is right there.
	thresholdSlack = 0.05
	// Shift-walking speed as a fraction of the max speed (CS:GO's value; meta.json's walk_speed_peak_percent
	// checks it against each demo). Only a band edge in the report.
	walkSpeedFraction = 0.52
	// Movement inaccuracy reaches its maximum here (CS:GO's weapon_csbase.cpp, as the HUD's amber gradient).
	fullInaccuracyFraction = 0.95
)

type weaponCategory int

const (
	categoryOther weaponCategory = iota
	categoryPistol
	categorySmg
	categoryRifle
	categorySniper
	categoryShotgun
	categoryMachineGun
	categoryKnife
	categoryGrenade
	categoryC4
	categoryTaser
)

func (c weaponCategory) String() string {
	switch c {
	case categoryPistol:
		return "pistol"
	case categorySmg:
		return "smg"
	case categoryRifle:
		return "rifle"
	case categorySniper:
		return "sniper"
	case categoryShotgun:
		return "shotgun"
	case categoryMachineGun:
		return "machinegun"
	case categoryKnife:
		return "knife"
	case categoryGrenade:
		return "grenade"
	case categoryC4:
		return "c4"
	case categoryTaser:
		return "taser"
	default:
		return "other"
	}
}

// isGun says whether the category has an accuracy threshold (HudWeaponShowsThreshold).
func (c weaponCategory) isGun() bool {
	switch c {
	case categoryPistol, categorySmg, categoryRifle, categorySniper, categoryShotgun, categoryMachineGun:
		return true
	default:
		return false
	}
}

// weaponInaccuracy is HudWeaponInaccuracy: per weapon mode, the floor the firing penalty falls to standing and
// crouched (m_flInaccuracyStand, m_flInaccuracyCrouch), and what one shot adds (m_flInaccuracyFire).
type weaponInaccuracy struct {
	stand, crouch, fire [2]float64
}

// weaponSpeed is a row of the game's weapon data: max speeds, recovery (recovery.go), cycle and inaccuracy per weapon
// mode.
type weaponSpeed struct {
	itemDefinitionIndex int
	className           string
	maxSpeedUnscoped    float64
	maxSpeedScoped      float64
	category            weaponCategory
	recovery            weaponRecovery
	cycle               [2]float64
	inaccuracy          weaponInaccuracy
	// A second mode, and leaving the scope as it fires: the HUD's Rule F without the scope fields (the report reads
	// them).
	hasModes         bool
	unzoomsAfterShot bool
}

// findWeapon looks a weapon up by item definition index; nil when the table doesn't have it.
func findWeapon(itemDefinitionIndex int) *weaponSpeed {
	i := sort.Search(len(weaponSpeeds), func(i int) bool {
		return weaponSpeeds[i].itemDefinitionIndex >= itemDefinitionIndex
	})
	if i < len(weaponSpeeds) && weaponSpeeds[i].itemDefinitionIndex == itemDefinitionIndex {
		return &weaponSpeeds[i]
	}
	return nil
}

func (w *weaponSpeed) hasScopedSpeed() bool {
	return w.maxSpeedScoped != w.maxSpeedUnscoped
}

// limitMode is SelectHudWeaponModeIndex: the mode the limit is taken in, 0 or 1. The secondary mode when m_weaponMode
// says so, else the pawn's scope flag when the weapon has a scoped speed.
func (w *weaponSpeed) limitMode(hasWeaponMode bool, weaponMode int, isScoped bool) int {
	if hasWeaponMode && weaponMode == 1 || w.hasScopedSpeed() && isScoped {
		return 1
	}
	return 0
}

// maxSpeed is the max speed in limitMode's mode, and whether it's the scoped speed.
func (w *weaponSpeed) maxSpeed(hasWeaponMode bool, weaponMode int, isScoped bool) (speed float64, scoped bool) {
	if w.limitMode(hasWeaponMode, weaponMode, isScoped) == 1 {
		return w.maxSpeedScoped, w.hasScopedSpeed()
	}
	return w.maxSpeedUnscoped, false
}

// eliteItemDefinitionIndex is the Dual Berettas: their FireBullets mode is the hand that fired, and their inaccuracy
// always uses the first mode's row.
const eliteItemDefinitionIndex = 2

// inaccuracyMode is the row of the inaccuracy table a weapon mode uses, 0 or 1.
func (w *weaponSpeed) inaccuracyMode(mode int) int {
	if w.itemDefinitionIndex == eliteItemDefinitionIndex {
		return 0
	}
	return clampMode(mode)
}

// recordLimit is the max speed in the mode a FireBullets record says the shot was fired in (inaccuracyMode's row),
// and whether it's the scoped speed: the shot's limit, a scope-in on the shot's tick too (finding 49).
func (w *weaponSpeed) recordLimit(mode int) (speed float64, scoped bool) {
	if w.inaccuracyMode(mode) == 1 {
		return w.maxSpeedScoped, w.hasScopedSpeed()
	}
	return w.maxSpeedUnscoped, false
}

// modeIndex is the inaccuracy row of limitMode's mode.
func (w *weaponSpeed) modeIndex(hasWeaponMode bool, weaponMode int, isScoped bool) int {
	return w.inaccuracyMode(w.limitMode(hasWeaponMode, weaponMode, isScoped))
}

// baseInaccuracy is the floor the firing penalty recovers to in mode k, standing or crouched, as the game's float.
func (w *weaponSpeed) baseInaccuracy(crouched bool, k int) float64 {
	k = clampMode(k)
	if crouched {
		return float64(float32(w.inaccuracy.crouch[k]))
	}
	return float64(float32(w.inaccuracy.stand[k]))
}

// fireInaccuracy is what one shot in mode k adds to the firing penalty.
func (w *weaponSpeed) fireInaccuracy(k int) float64 {
	return float64(float32(w.inaccuracy.fire[clampMode(k)]))
}

func clampMode(k int) int {
	if k == 1 {
		return 1
	}
	return 0
}

func accuracyThreshold(maxSpeed float64) float64 {
	return accuracyThresholdFraction * maxSpeed
}

type speedAccuracy int

const (
	speedAccurate speedAccuracy = iota // under the threshold by more than the slack
	speedAtLimit                       // within the slack of it: may or may not be inaccurate
	speedMoving                        // over it by more than the slack
)

// speedAccuracyFor is HudSpeedAccuracyFor: the speed against the threshold, give or take the slack.
func speedAccuracyFor(speed, threshold float64) speedAccuracy {
	if speed > threshold+thresholdSlack {
		return speedMoving
	}
	if speed >= threshold-thresholdSlack {
		return speedAtLimit
	}
	return speedAccurate
}
