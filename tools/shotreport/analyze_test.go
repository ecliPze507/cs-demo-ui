package main

import (
	"math"
	"testing"
)

var tm64 = newTiming(64)

func ak() *weaponSpeed { return findWeapon(7) }

// trackOf builds a track with one sample per speed, from tick start on, on the ground unless listed in air.
func trackOf(start int, speeds []float64, air ...int) *track {
	t := &track{}
	inAir := map[int]bool{}
	for _, tick := range air {
		inAir[tick] = true
	}
	for i, speed := range speeds {
		tick := start + i
		t.samples = append(t.samples, sample{tick: tick, speed: speed, onGround: !inAir[tick], team: 2})
	}
	return t
}

func akShot(tick int) *shot {
	w := ak()
	return &shot{tick: tick, player: 0, team: 2, weapon: w, maxSpeed: w.maxSpeedUnscoped,
		threshold: accuracyThreshold(w.maxSpeedUnscoped), stretchThreshold: accuracyThreshold(w.maxSpeedUnscoped)}
}

func TestWeaponTable(t *testing.T) {
	if w := ak(); w == nil || w.className != "weapon_ak47" || w.maxSpeedUnscoped != 215 {
		t.Fatalf("AK-47: %+v", w)
	}
	awp := findWeapon(9)
	if speed, scoped := awp.maxSpeed(false, 0, true); speed != 100 || !scoped {
		t.Errorf("scoped AWP: %v %v", speed, scoped)
	}
	if speed, scoped := awp.maxSpeed(true, 0, false); speed != 200 || scoped {
		t.Errorf("unscoped AWP: %v %v", speed, scoped)
	}
	if speed, scoped := ak().maxSpeed(false, 0, true); speed != 215 || scoped {
		t.Errorf("an AK has no scope: %v %v", speed, scoped)
	}
	if findWeapon(100000) != nil {
		t.Error("unknown index found")
	}
}

func TestVerdictsFollowTheHud(t *testing.T) {
	threshold := accuracyThreshold(215) // 73.1
	cases := []struct {
		speed    float64
		onGround bool
		want     verdict
		band     string
	}{
		{73.04, true, verdictAccurate, "under_line"},
		{73.06, true, verdictAtLimit, "at_limit"}, // within 0.05 u/s of the line: the demo can't tell
		{73.1, true, verdictAtLimit, "at_limit"},  // crouch-walking at full speed
		{73.14, true, verdictAtLimit, "at_limit"},
		{73.16, true, verdictMoving, "to_walk"},
		{73.5, true, verdictMoving, "to_walk"}, // accurate under the old 0.2%-of-max slack (0.43 u/s)
		{111.8, true, verdictMoving, "fast"},   // shift-walking, 52%
		{205, true, verdictMoving, "full"},
		{10, false, verdictInAir, "in_air"},
	}
	for _, c := range cases {
		v := verdictFor(c.speed, threshold, c.onGround)
		if v != c.want || speedBand(v, c.speed, 215) != c.band {
			t.Errorf("speed %v ground %v: %v %s, want %v %s", c.speed, c.onGround, v, speedBand(v, c.speed, 215),
				c.want, c.band)
		}
	}
}

func TestMovingShotTiming(t *testing.T) {
	// Counter-strafing: over the line at ticks 100-102, under it from 103.
	tr := trackOf(98, []float64{215, 180, 140, 100, 90, 60, 20, 0})
	sh := akShot(101)
	analyzeShot(tr, sh, tm64)
	if sh.verdict != verdictMoving || sh.borderline || sh.ticksUntilAccurate != 2 {
		t.Errorf("got %v borderline %v until %d, want moving, 2 ticks too early", sh.verdict, sh.borderline,
			sh.ticksUntilAccurate)
	}

	// One tick after the line: accurate, but the line was crossed during the shot's tick.
	sh = akShot(103)
	analyzeShot(tr, sh, tm64)
	if sh.verdict != verdictAccurate || !sh.borderline || sh.ticksAccurateBefore != 0 {
		t.Errorf("got %v borderline %v before %d, want accurate borderline, 0", sh.verdict, sh.borderline,
			sh.ticksAccurateBefore)
	}

	sh = akShot(105)
	analyzeShot(tr, sh, tm64)
	if sh.verdict != verdictAccurate || sh.borderline || sh.ticksAccurateBefore != 2 {
		t.Errorf("got %v borderline %v before %d, want accurate, stopped 2 ticks before", sh.verdict, sh.borderline,
			sh.ticksAccurateBefore)
	}
	if got := tm64.ms(2); math.Abs(got-31.25) > 1e-9 {
		t.Errorf("2 ticks = %v ms", got)
	}
}

func TestTimingTakesTheTickBeforesLine(t *testing.T) {
	// MM_1 73345's case: the record's mode has a lower line than the tick before's (an AWP scoped in on the shot's
	// tick). The verdict takes the record's (30), the stopped-before stretch the tick before's (73.1), as the HUD reads
	// the unscoped ticks before.
	tr := trackOf(95, []float64{200, 60, 50, 20, 10})
	sh := akShot(99)
	sh.threshold = 30
	analyzeShot(tr, sh, tm64)
	if sh.verdict != verdictAccurate || sh.ticksAccurateBefore != 3 {
		t.Errorf("got %v before %d, want accurate, under the tick before's line since 96", sh.verdict,
			sh.ticksAccurateBefore)
	}
}

func TestKeptMovingAndUnknown(t *testing.T) {
	speeds := make([]float64, 40)
	for i := range speeds {
		speeds[i] = 200
	}
	tr := trackOf(0, speeds)
	sh := akShot(2)
	analyzeShot(tr, sh, tm64)
	if sh.ticksUntilAccurate != keptMoving {
		t.Errorf("running for 0.6 s: %d, want kept moving", sh.ticksUntilAccurate)
	}

	// Died 10 ticks later without stopping: unknown.
	tr = trackOf(0, speeds[:12])
	sh = akShot(2)
	analyzeShot(tr, sh, tm64)
	if sh.ticksUntilAccurate != unknownTicks {
		t.Errorf("died moving: %d, want unknown", sh.ticksUntilAccurate)
	}

	// Accurate since the track began: unknown how long.
	tr = trackOf(0, []float64{0, 0, 0, 0})
	sh = akShot(3)
	analyzeShot(tr, sh, tm64)
	if sh.verdict != verdictAccurate || sh.ticksAccurateBefore != unknownTicks {
		t.Errorf("standing since spawn: %v %d", sh.verdict, sh.ticksAccurateBefore)
	}

	// No sample at or right before the shot.
	sh = akShot(50)
	analyzeShot(tr, sh, tm64)
	if sh.hasSample {
		t.Error("a shot 47 ticks after the track ends has a sample")
	}
}

func TestAtLimitShot(t *testing.T) {
	// Crouch-walking along the line, then stopping: an at-limit shot has no timing, and the ticks at the limit aren't
	// accurate for the shots after them.
	tr := trackOf(0, []float64{73.1, 73.1, 73.1, 40, 20, 0})
	sh := akShot(1)
	analyzeShot(tr, sh, tm64)
	if sh.verdict != verdictAtLimit || sh.ticksUntilAccurate != unknownTicks || sh.ticksAccurateBefore != unknownTicks {
		t.Errorf("at the limit: %v until %d before %d, want at_limit without timing", sh.verdict, sh.ticksUntilAccurate,
			sh.ticksAccurateBefore)
	}
	sh = akShot(5)
	analyzeShot(tr, sh, tm64)
	if sh.verdict != verdictAccurate || sh.ticksAccurateBefore != 2 {
		t.Errorf("after the limit: %v before %d, want accurate, stopped 2 ticks before", sh.verdict,
			sh.ticksAccurateBefore)
	}
	// A moving shot waits for a tick clearly under the line, not one at it.
	tr = trackOf(0, []float64{120, 90, 73.1, 73.1, 50})
	sh = akShot(0)
	analyzeShot(tr, sh, tm64)
	if sh.verdict != verdictMoving || sh.ticksUntilAccurate != 4 {
		t.Errorf("moving into the limit: %v until %d, want moving, 4", sh.verdict, sh.ticksUntilAccurate)
	}
}

func TestInAirShot(t *testing.T) {
	tr := trackOf(0, []float64{0, 250, 250, 240, 0, 0}, 1, 2, 3)
	sh := akShot(2)
	analyzeShot(tr, sh, tm64)
	if sh.verdict != verdictInAir || sh.ticksUntilAccurate != 2 {
		t.Errorf("jump shot: %v until %d, want in_air, 2", sh.verdict, sh.ticksUntilAccurate)
	}
}

func TestBursts(t *testing.T) {
	// By the AK-47's recovery: after three shots a cycle apart it needs 25 ticks, after a fourth 24. So 29, 17 ticks
	// after 12, goes on the burst the 250 ms rule split there, and 53 starts one.
	var shots []*shot
	for _, tick := range []int{0, 6, 12, 29, 53, 100} {
		shots = append(shots, akShot(tick))
	}
	other := akShot(13)
	other.player = 1
	shots = append(shots[:3], append([]*shot{other}, shots[3:]...)...)
	assignBursts(shots, []*track{{}, {}}, tm64)
	want := map[int][2]int{0: {1, 1}, 6: {1, 2}, 12: {1, 3}, 29: {1, 4}, 53: {3, 1}, 100: {4, 1}}
	for _, sh := range shots {
		if sh.player == 1 {
			if sh.burstShot != 1 || sh.burst != 2 {
				t.Errorf("other player's shot: burst %d shot %d", sh.burst, sh.burstShot)
			}
			continue
		}
		if got := [2]int{sh.burst, sh.burstShot}; got != want[sh.tick] {
			t.Errorf("tick %d: burst %v, want %v", sh.tick, got, want[sh.tick])
		}
	}
}

// The recovery clock's cases of tests/test_recovery.cpp, copied by hand: nothing checks the two stay alike.
func TestBurstRecovery(t *testing.T) {
	firstShots := func(ticks []int, crouched bool, weapons ...*weaponSpeed) []int {
		tr := &track{}
		for tick := -10; tick <= 200; tick++ {
			tr.samples = append(tr.samples, sample{tick: tick, crouched: crouched})
		}
		var shots []*shot
		for i, tick := range ticks {
			sh := akShot(tick)
			if i < len(weapons) {
				sh.weapon = weapons[i]
			}
			shots = append(shots, sh)
		}
		assignBursts(shots, []*track{tr}, tm64)
		var firsts []int
		for _, sh := range shots {
			if sh.burstShot == 1 {
				firsts = append(firsts, sh.tick)
			}
		}
		return firsts
	}
	check := func(name string, got, want []int) {
		t.Helper()
		if len(got) != len(want) {
			t.Errorf("%s: first shots %v, want %v", name, got, want)
			return
		}
		for i := range got {
			if got[i] != want[i] {
				t.Errorf("%s: first shots %v, want %v", name, got, want)
				return
			}
		}
	}
	check("AK tap, standing: 0.368 s is 23.6 ticks", firstShots([]int{0, 23, 47}, false), []int{0, 47})
	check("AK tap, crouched: 0.305 s", firstShots([]int{0, 19, 39}, true), []int{0, 39})
	spray := []int{0, 6, 13, 19, 26, 32, 38, 45, 51, 58}
	check("after ten AK shots: 30 ticks", firstShots(append(append([]int{}, spray...), 58+29, 58+29+30), false),
		[]int{0, 58 + 29 + 30})
	deagle := findWeapon(1)
	check("Deagle: 52 ticks", firstShots([]int{0, 51, 103}, false, deagle, deagle, deagle), []int{0, 103})
	check("another gun", firstShots([]int{0, 5}, false, ak(), deagle), []int{0, 5})
	check("no data: 250 ms", firstShots([]int{0, 16, 33}, false, nil, nil, nil), []int{0, 33})
}

func TestHitsAndKills(t *testing.T) {
	a, b := akShot(100), akShot(110)
	shots := []*shot{a, b}
	hurts := []hurt{
		{tick: 100, attacker: 0, victim: 1, damage: 27, hitGroup: 2},
		{tick: 110, attacker: 0, victim: 1, damage: 111, hitGroup: 1},
		{tick: 110, attacker: 0, victim: 3, damage: 20, hitGroup: 2, teammate: true},
		{tick: 300, attacker: 0, victim: 1, damage: 5},
	}
	deaths := []death{{tick: 110, killer: 0, victim: 1, headshot: true}}
	stats := matchHits(shots, hurts, deaths, tm64)
	if stats.unmatched != 1 || stats.offsets[0] != 3 {
		t.Errorf("stats %+v", stats)
	}
	if a.hitDamage != 27 || a.kill || a.hitGroup != 2 {
		t.Errorf("first shot: %+v", a)
	}
	if b.hitDamage != 111 || !b.kill || !b.headshot || b.hitGroup != 1 {
		t.Errorf("killing shot: damage %d kill %v headshot %v group %d", b.hitDamage, b.kill, b.headshot, b.hitGroup)
	}
}

func TestTargets(t *testing.T) {
	sh := akShot(100)
	sh.candidates = []candidate{{player: 1, angle: 3, distance: 1000}, {player: 2, angle: 1, distance: 1500}}
	pickTargets([]*shot{sh})
	if sh.target != 2 {
		t.Errorf("closest to the crosshair: %d", sh.target)
	}

	sh.candidates = []candidate{{player: 1, angle: 12, distance: 1000}}
	pickTargets([]*shot{sh})
	if sh.target != -1 {
		t.Errorf("12 degrees off at 25 m: %d, want none", sh.target)
	}
	sh.candidates = []candidate{{player: 1, angle: 12, distance: 150}}
	pickTargets([]*shot{sh})
	if sh.target != 1 {
		t.Errorf("12 degrees off at 4 m: %d, want 1", sh.target)
	}

	sh.candidates = []candidate{{player: 1, angle: 1, distance: 1000}, {player: 2, angle: 20, distance: 900}}
	sh.hits = []hurt{{victim: 2, damage: 30}}
	pickTargets([]*shot{sh})
	if sh.target != 2 || sh.targetAngle != 20 {
		t.Errorf("the hit decides: %d at %v", sh.target, sh.targetAngle)
	}
}

func TestViewVectorAndAim(t *testing.T) {
	v := viewVector(0, 90)
	if math.Abs(v[0]) > 1e-9 || math.Abs(v[1]-1) > 1e-9 {
		t.Errorf("yaw 90: %v", v)
	}
	if v := viewVector(350, 0); v[2] <= 0 {
		t.Errorf("pitch 350 (-10) looks up: %v", v)
	}
	target := sample{eye: [3]float32{1000, 0, 64}, feetZ: 0}
	angle, distance := aimAt([3]float64{0, 0, 64}, viewVector(0, 0), target)
	if angle > 1e-6 || math.Abs(distance-1000) > 1e-6 {
		t.Errorf("head on: %v at %v", angle, distance)
	}
}

func duelShot(tick, player, target int, hit bool) *shot {
	sh := akShot(tick)
	sh.player, sh.target, sh.round, sh.hasSample = player, target, 1, true
	sh.team = 2 + player%2
	if hit {
		sh.hits = []hurt{{tick: tick, attacker: player, victim: target, damage: 30}}
		sh.hitDamage = 30
	}
	return sh
}

func TestDuels(t *testing.T) {
	shots := []*shot{
		duelShot(100, 1, 0, false), // B fires first and misses
		duelShot(105, 0, 1, true),
		duelShot(112, 0, 1, true),  // A kills B
		duelShot(200, 2, 3, false), // C and D only miss: no duel
		duelShot(210, 3, 2, false),
		duelShot(400, 0, 3, true),
		duelShot(700, 0, 3, true), // more than 2 s later: a new duel
	}
	deaths := []death{{tick: 112, round: 1, killer: 0, victim: 1}}
	duels := buildDuels(shots, deaths, map[int]int{1: 2000}, tm64)
	if len(duels) != 3 {
		t.Fatalf("%d duels, want 3", len(duels))
	}
	d := duels[0]
	if d.a != 1 || d.b != 0 || d.winner != 0 || d.ended != "kill" || d.start != 100 || d.end != 112 || len(d.shots) != 3 {
		t.Errorf("first duel: %+v", d)
	}
	if shots[3].duel != -1 || shots[4].duel != -1 {
		t.Error("shots of a duel without damage keep a duel")
	}
	if duels[1].ended != "timeout" || duels[2].start != 700 || duels[1].id != 2 || duels[2].id != 3 {
		t.Errorf("split duels: %+v / %+v", duels[1], duels[2])
	}
}

func TestDuelEndsWhenSomeoneElseKills(t *testing.T) {
	shots := []*shot{duelShot(100, 0, 1, true), duelShot(104, 1, 0, false)}
	deaths := []death{{tick: 120, round: 1, killer: 5, victim: 1}}
	duels := buildDuels(shots, deaths, map[int]int{}, tm64)
	if len(duels) != 1 || duels[0].ended != "other_death" || duels[0].winner != -1 || duels[0].end != 120 {
		t.Errorf("traded: %+v", duels[0])
	}
}

func TestOnTarget(t *testing.T) {
	shooter, target := &track{}, &track{}
	for tick := 0; tick < 20; tick++ {
		yaw := float32(0)
		if tick < 10 {
			yaw = 30 // looking elsewhere until tick 10
		}
		shooter.samples = append(shooter.samples, sample{tick: tick, eye: [3]float32{0, 0, 64}, yaw: yaw})
		target.samples = append(target.samples, sample{tick: tick, eye: [3]float32{1000, 0, 64}, feetZ: 0})
	}
	if got := onTargetTicks(shooter, target, 15, 192); got != 5 {
		t.Errorf("on target from tick 10, shot at 15: %d ticks", got)
	}
	if got := onTargetTicks(shooter, target, 10, 192); got != 0 {
		t.Errorf("flick at tick 10: %d", got)
	}
	if got := onTargetTicks(shooter, target, 15, 3); got != 3 {
		t.Errorf("limited to 3: %d", got)
	}
	if got := onTargetTicks(shooter, target, 30, 192); got != -1 {
		t.Errorf("no samples: %d", got)
	}
}
