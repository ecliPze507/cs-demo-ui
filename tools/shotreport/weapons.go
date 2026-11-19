package main

import "sort"

// The HUD's accuracy rules (hud_weapon.h).
const (
	accuracyThresholdFraction = 0.34
	// Findings 32 and 33.
	thresholdSlack         = 0.05
	walkSpeedFraction      = 0.52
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

// HudWeaponShowsThreshold.
func (c weaponCategory) isGun() bool {
	switch c {
	case categoryPistol, categorySmg, categoryRifle, categorySniper, categoryShotgun, categoryMachineGun:
		return true
	default:
		return false
	}
}

// HudWeaponInaccuracy.
type weaponInaccuracy struct {
	stand, crouch, fire [2]float64
}

type weaponSpeed struct {
	itemDefinitionIndex int
	className           string
	maxSpeedUnscoped    float64
	maxSpeedScoped      float64
	category            weaponCategory
	recovery            weaponRecovery
	cycle               [2]float64
	inaccuracy          weaponInaccuracy
	hasModes            bool
	unzoomsAfterShot    bool
}

func findWeapon(itemDefinitionIndex int) *weaponSpeed {
	return findWeaponIn(weaponSpeeds, itemDefinitionIndex)
}

func findWeaponIn(table []weaponSpeed, itemDefinitionIndex int) *weaponSpeed {
	i := sort.Search(len(table), func(i int) bool {
		return table[i].itemDefinitionIndex >= itemDefinitionIndex
	})
	if i < len(table) && table[i].itemDefinitionIndex == itemDefinitionIndex {
		return &table[i]
	}
	return nil
}

func (w *weaponSpeed) hasScopedSpeed() bool {
	return w.maxSpeedScoped != w.maxSpeedUnscoped
}

// SelectHudWeaponModeIndex.
func (w *weaponSpeed) limitMode(hasWeaponMode bool, weaponMode int, isScoped bool) int {
	if hasWeaponMode && weaponMode == 1 || w.hasScopedSpeed() && isScoped {
		return 1
	}
	return 0
}

func (w *weaponSpeed) maxSpeed(hasWeaponMode bool, weaponMode int, isScoped bool) (speed float64, scoped bool) {
	if w.limitMode(hasWeaponMode, weaponMode, isScoped) == 1 {
		return w.maxSpeedScoped, w.hasScopedSpeed()
	}
	return w.maxSpeedUnscoped, false
}

// The Dual Berettas: their FireBullets mode is the hand that fired.
const eliteItemDefinitionIndex = 2

func (w *weaponSpeed) inaccuracyMode(mode int) int {
	if w.itemDefinitionIndex == eliteItemDefinitionIndex {
		return 0
	}
	return clampMode(mode)
}

// The limit even for a scope-in on the shot's tick (finding 49).
func (w *weaponSpeed) recordLimit(mode int) (speed float64, scoped bool) {
	if w.inaccuracyMode(mode) == 1 {
		return w.maxSpeedScoped, w.hasScopedSpeed()
	}
	return w.maxSpeedUnscoped, false
}

func (w *weaponSpeed) modeIndex(hasWeaponMode bool, weaponMode int, isScoped bool) int {
	return w.inaccuracyMode(w.limitMode(hasWeaponMode, weaponMode, isScoped))
}

func (w *weaponSpeed) baseInaccuracy(crouched bool, k int) float64 {
	k = clampMode(k)
	if crouched {
		return float64(float32(w.inaccuracy.crouch[k]))
	}
	return float64(float32(w.inaccuracy.stand[k]))
}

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
	speedAccurate speedAccuracy = iota
	speedAtLimit
	speedMoving
)

// HudSpeedAccuracyFor.
func speedAccuracyFor(speed, threshold float64) speedAccuracy {
	if speed > threshold+thresholdSlack {
		return speedMoving
	}
	if speed >= threshold-thresholdSlack {
		return speedAtLimit
	}
	return speedAccurate
}
