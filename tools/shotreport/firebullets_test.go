package main

import (
	"math"
	"testing"
)

func f32(v float64) float32 { return float32(v) }

func groundShot(tick int, inaccuracy, penaltyBefore float32) *shot {
	sh := akShot(tick)
	sh.fb = gameRecord{has: true, inaccuracy: inaccuracy, spread: 0.0005}
	sh.penaltyBefore, sh.hasPenaltyBefore = penaltyBefore, true
	sh.groundBefore = true
	return sh
}

func judged(sh *shot, speed float64, onGround bool) *shot {
	tr := &track{}
	for tick := sh.tick - 3; tick <= sh.tick; tick++ {
		tr.samples = append(tr.samples, sample{tick: tick, speed: speed, onGround: onGround || tick < sh.tick, team: 2,
			crouched: sh.ducking})
	}
	analyzeShot(tr, sh, tm64)
	return sh
}

func TestRuleVExtra(t *testing.T) {
	sh := groundShot(100, 0.0169429, 0.0084567)
	sh.fb.hasExtra, sh.fb.move = true, 0.0084862
	judged(sh, 73.1, true)
	if sh.verdict != verdictMoving || sh.source != sourceGame || math.Abs(sh.penaltyUsed-0.0084567) > 1e-7 {
		t.Errorf("term 0.0085: %v %v penalty %v", sh.verdict, sh.source, sh.penaltyUsed)
	}
	sh = groundShot(100, 0.0064100, 0.00641)
	sh.fb.hasExtra = true
	judged(sh, 73.1, true)
	if sh.verdict != verdictAccurate || sh.source != sourceGame {
		t.Errorf("no term at the line: %v %v, want accurate by the game (no AT LIMIT with a record)", sh.verdict, sh.source)
	}
	sh = groundShot(100, 0.2, 0.15)
	sh.fb.hasExtra, sh.groundBefore = true, false
	judged(sh, 0, true)
	if sh.verdict != verdictAccurate || sh.source != sourceGame || math.Abs(sh.penaltyUsed-0.2) > 1e-7 {
		t.Errorf("landing tick with Extra: %v %v %v", sh.verdict, sh.source, sh.penaltyUsed)
	}
}

func TestRuleVDerived(t *testing.T) {
	sh := judged(groundShot(100, 0.0064100, 0.0064100), 73.1, true)
	if sh.verdict != verdictAccurate || sh.moveTerm != 0 || sh.source != sourceGame {
		t.Errorf("no term: %v %v", sh.verdict, sh.moveTerm)
	}
	sh = judged(groundShot(100, f32(0.00641+0.0000011), 0.00641), 0, true)
	if sh.verdict != verdictMoving {
		t.Errorf("term 1.1e-6: %v %v, want moving", sh.verdict, sh.moveTerm)
	}
	sh = judged(groundShot(100, f32(0.00641+0.0000009), 0.00641), 200, true)
	if sh.verdict != verdictAccurate {
		t.Errorf("term 0.9e-6 at 200 u/s: %v %v, want accurate (the game's term decides)", sh.verdict, sh.moveTerm)
	}
}

func TestRuleVOneTickOfRecovery(t *testing.T) {
	w := ak()
	base := float64(float32(w.inaccuracy.stand[0]))
	p1 := 0.02
	recovered := base + (p1-base)*math.Pow(10, -1/(64*float64(float32(w.recovery.stand))))
	sh := judged(groundShot(100, f32(recovered), f32(p1)), 0, true)
	if sh.verdict != verdictAccurate || math.Abs(sh.moveTerm) > 1e-8 || math.Abs(sh.penaltyUsed-recovered) > 1e-8 {
		t.Errorf("one tick of recovery: %v term %v penalty %v, want accurate, penalty %v", sh.verdict, sh.moveTerm,
			sh.penaltyUsed, recovered)
	}
	sh = judged(groundShot(100, f32(recovered+0.001), f32(p1)), 0, true)
	if sh.verdict != verdictMoving || math.Abs(sh.moveTerm-0.001) > 1e-7 {
		t.Errorf("recovered and moving: %v %v", sh.verdict, sh.moveTerm)
	}
	cb := float64(float32(w.inaccuracy.crouch[0]))
	crecovered := cb + (p1-cb)*math.Pow(10, -1/(64*float64(float32(w.recovery.crouch))))
	sh = groundShot(100, f32(crecovered), f32(p1))
	sh.ducking = true
	judged(sh, 0, true)
	if sh.verdict != verdictAccurate || math.Abs(sh.moveTerm) > 1e-8 {
		t.Errorf("crouched recovery: %v %v", sh.verdict, sh.moveTerm)
	}
}

func TestRuleVSpeedRuleWithoutRecordOrOnLanding(t *testing.T) {
	sh := groundShot(100, 0.3, 0.1)
	sh.groundBefore = false
	judged(sh, 73.1, true)
	if sh.verdict != verdictAtLimit || sh.source != sourceSpeed || sh.penaltyUsed != float64(float32(0.1)) {
		t.Errorf("landing tick: %v %v %v", sh.verdict, sh.source, sh.penaltyUsed)
	}
	sh = akShot(100)
	sh.penaltyBefore, sh.hasPenaltyBefore = 0.00641, true
	judged(sh, 73.1, true)
	if sh.verdict != verdictAtLimit || sh.source != sourceSpeed || sh.hasMoveTerm {
		t.Errorf("no record: %v %v", sh.verdict, sh.source)
	}
	sh = groundShot(100, 0.00641, 0.00641)
	judged(sh, 0, false)
	if sh.verdict != verdictInAir || sh.source != sourceGame {
		t.Errorf("in the air: %v %v", sh.verdict, sh.source)
	}
}

func TestDeathTickShot(t *testing.T) {
	tr := trackOf(95, []float64{200, 150, 60, 20, 10})
	sh := groundShot(100, 0.00641, 0.00641)
	sh.diedThisTick = true
	analyzeShot(tr, sh, tm64)
	if !sh.hasSample || sh.speed != 10 || sh.verdict != verdictAccurate || sh.source != sourceGame ||
		sh.ticksAccurateBefore != 3 {
		t.Errorf("death-tick shot: sample %v speed %v %v %v stopped %d, want accurate by the game, the tick "+
			"before's speed, under the line since 97", sh.hasSample, sh.speed, sh.verdict, sh.source,
			sh.ticksAccurateBefore)
	}
	sh = groundShot(100, 0.05, 0.00641)
	sh.diedThisTick = true
	analyzeShot(tr, sh, tm64)
	if sh.verdict != verdictMoving || sh.ticksUntilAccurate != unknownTicks {
		t.Errorf("moving death-tick shot: %v until %d", sh.verdict, sh.ticksUntilAccurate)
	}
	tr = trackOf(95, []float64{200, 150, 60, 20, 10}, 99)
	sh = groundShot(100, 0.05, 0.05)
	sh.diedThisTick = true
	analyzeShot(tr, sh, tm64)
	if sh.verdict != verdictInAir {
		t.Errorf("died on the tick after a jump: %v", sh.verdict)
	}
}

func TestShotSources(t *testing.T) {
	a, b, c := akShot(100), akShot(200), akShot(300)
	died := akShot(400)
	died.diedThisTick = true
	burst := akShot(201)
	var diag collectDiagnostics
	diag.fireBullets = 4
	shots, source := chooseShots([]*shot{a, b, burst, died}, []*shot{akShot(100), akShot(200), c}, &diag)
	if source != shotSourceGame || len(shots) != 4 || diag.bothSources != 2 || diag.weaponFireOnly != 1 ||
		diag.fireBulletsOnly != 2 || diag.fireBulletsOnlyDied != 1 {
		t.Errorf("both sources: %s %d %+v", source, len(shots), diag)
	}
	diag = collectDiagnostics{}
	shots, source = chooseShots(nil, []*shot{a, c}, &diag)
	if source != shotSourceWeaponFire || len(shots) != 2 {
		t.Errorf("no records: %s %d, want the weapon_fire shots", source, len(shots))
	}

	awpShot := func(tick int, flip bool) *shot {
		sh := akShot(tick)
		sh.weapon, sh.scopeFlip = findWeapon(9), flip
		return sh
	}
	game := []*shot{awpShot(100, true), awpShot(200, false), a}
	weaponFire := []*shot{awpShot(100, true), awpShot(200, true)}
	diag = collectDiagnostics{fireBullets: 3}
	chooseShots(game, weaponFire, &diag)
	if diag.sniperShots != 2 || diag.sniperScopeFlips != 1 {
		t.Errorf("records kept: %d sniper shots, %d flips, want 2 and 1", diag.sniperShots, diag.sniperScopeFlips)
	}
	diag = collectDiagnostics{}
	chooseShots(nil, weaponFire, &diag)
	if diag.sniperShots != 2 || diag.sniperScopeFlips != 2 {
		t.Errorf("weapon_fire kept: %d sniper shots, %d flips, want 2 and 2", diag.sniperShots, diag.sniperScopeFlips)
	}
}

func TestGlockBurstBullets(t *testing.T) {
	glock := findWeapon(4)
	var shots []*shot
	for _, tick := range []int{100, 103, 106, 116} {
		sh := akShot(tick)
		sh.weapon, sh.weaponMode = glock, 1
		shots = append(shots, sh)
	}
	assignBursts(shots, []*track{{}}, tm64)
	for i, sh := range shots {
		if sh.burst != 1 || sh.burstShot != i+1 {
			t.Errorf("tick %d: burst %d shot %d", sh.tick, sh.burst, sh.burstShot)
		}
	}
	if shots[1].previous != shots[0] {
		t.Error("the clock's shot before isn't kept")
	}
}

func TestModeIndexAndElite(t *testing.T) {
	awp, elite := findWeapon(9), findWeapon(eliteItemDefinitionIndex)
	if awp.modeIndex(true, 1, true) != 1 || awp.modeIndex(true, 0, true) != 1 || awp.modeIndex(true, 0, false) != 0 {
		t.Error("AWP mode index")
	}
	if elite.modeIndex(true, 1, false) != 0 || elite.inaccuracyMode(1) != 0 {
		t.Error("Dual Berettas: their mode is the hand, the inaccuracy row is always the first")
	}
	if awp.inaccuracyMode(1) != 1 {
		t.Error("AWP fired scoped: mode 1")
	}
	if awp.baseInaccuracy(false, 1) != float64(float32(0.002)) || awp.baseInaccuracy(true, 0) != float64(float32(0.0606)) {
		t.Error("AWP bases")
	}
	if speed, scoped := awp.recordLimit(1); speed != 100 || !scoped {
		t.Errorf("AWP fired scoped: %v %v", speed, scoped)
	}
	if speed, scoped := awp.recordLimit(0); speed != 200 || scoped {
		t.Errorf("AWP fired unscoped: %v %v", speed, scoped)
	}
	if speed, scoped := findWeapon(7).recordLimit(1); speed != 215 || scoped {
		t.Errorf("an AK-47's mode 1 has no scoped speed: %v %v", speed, scoped)
	}
	if speed, _ := elite.recordLimit(1); speed != elite.maxSpeedUnscoped {
		t.Errorf("Dual Berettas' right hand: %v", speed)
	}
}

func freshTrack(from, to int, change func(s *sample)) *track {
	tr := &track{}
	for tick := from; tick <= to; tick++ {
		s := sample{tick: tick, onGround: true, item: 7, team: 2}
		change(&s)
		tr.samples = append(tr.samples, s)
	}
	return tr
}

func freshShot(tick int, p float64, previousTick int, previousUsed float64) *shot {
	sh := groundShot(tick, f32(p), f32(p))
	sh.hasSample, sh.onGround, sh.verdict, sh.burstShot = true, true, verdictAccurate, 1
	sh.penaltyUsed, sh.hasPenaltyUsed = p, true
	if previousTick >= 0 {
		prev := akShot(previousTick)
		prev.penaltyUsed, prev.hasPenaltyUsed = previousUsed, true
		sh.previous = prev
	}
	return sh
}

func TestRuleFLanding(t *testing.T) {
	w := ak()
	base := w.baseInaccuracy(false, 0)
	tr := freshTrack(90, 199, func(s *sample) { s.onGround = s.tick < 150 || s.tick >= 190 })
	sh := freshShot(200, base+0.003, 100, base)
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictRecovering || sh.cause != causeLanding || sh.causeTicks != 10 || sh.recovered {
		t.Errorf("landing: %v %v %d", sh.verdict, sh.cause, sh.causeTicks)
	}
	sh = freshShot(200, base+0.00078, 100, base)
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictAccurate || !sh.recovered || !sh.freshTested {
		t.Errorf("recovered: %v %v", sh.verdict, sh.recovered)
	}
	tr = freshTrack(90, 199, func(s *sample) { s.onGround = s.tick < 150 })
	sh = freshShot(200, base+0.05, 100, base)
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictRecovering || sh.cause != causeLanding || sh.causeTicks != 0 {
		t.Errorf("landing on the shot's tick: %v %v %d", sh.verdict, sh.cause, sh.causeTicks)
	}
	tr = freshTrack(10, 199, func(s *sample) { s.onGround = s.tick < 40 || s.tick >= 90 })
	sh = freshShot(200, base+0.003, 100, base)
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictAccurate || sh.recovered {
		t.Errorf("landing before the shot before: %v %v, want accurate, not recovered", sh.verdict, sh.recovered)
	}
}

func TestRuleFEventWindow(t *testing.T) {
	w := ak()
	base := w.baseInaccuracy(false, 0)
	tr := freshTrack(0, 199, func(s *sample) { s.onGround = s.tick < 100 || s.tick >= 110 })
	sh := freshShot(200, base+0.003, 50, base)
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictRecovering || sh.cause != causeLanding || sh.causeTicks != 90 {
		t.Errorf("landing 90 ticks back: %v %v %d", sh.verdict, sh.cause, sh.causeTicks)
	}
	for _, c := range []struct {
		landing int
		want    verdict
	}{{300 - 256, verdictRecovering}, {300 - 257, verdictAccurate}} {
		tr := freshTrack(0, 299, func(s *sample) { s.onGround = s.tick >= c.landing })
		sh := freshShot(300, base+0.003, -1, 0)
		freshPenalty(sh, tr, tm64)
		if sh.verdict != c.want {
			t.Errorf("landing %d ticks back, no shot before: %v, want %v", 300-c.landing, sh.verdict, c.want)
		}
		sh = freshShot(300, base+0.003, 20, base)
		freshPenalty(sh, tr, tm64)
		if sh.verdict != c.want {
			t.Errorf("landing %d ticks back, shot before at 20: %v, want %v", 300-c.landing, sh.verdict, c.want)
		}
	}
	// The same 4 s at 128 ticks, a CS:GO demo's rate.
	for _, c := range []struct {
		landing int
		want    verdict
	}{{600 - 512, verdictRecovering}, {600 - 513, verdictAccurate}} {
		tr := freshTrack(0, 599, func(s *sample) { s.onGround = s.tick >= c.landing })
		sh := freshShot(600, base+0.003, -1, 0)
		freshPenalty(sh, tr, newTiming(128))
		if sh.verdict != c.want {
			t.Errorf("128 ticks: landing %d ticks back: %v, want %v", 600-c.landing, sh.verdict, c.want)
		}
	}
	states := []tickState{{tick: 98, onGround: false, item: 42}, {tick: 100, onGround: true, item: 7},
		{tick: 140, onGround: true, item: 7}}
	if cause, _ := latestEvent(states, 0, 7, 1); cause != causeNone {
		t.Errorf("across a gap: %v", cause)
	}
	states[0].tick = 99
	if cause, at := latestEvent(states, 0, 7, 1); cause != causeDrew || at != 100 {
		t.Errorf("drew and landed on one tick: %v %d, want drew", cause, at)
	}
	if cause, _ := latestEvent(states, 101, 7, 1); cause != causeNone {
		t.Errorf("an event before the window: %v", cause)
	}
	// A CS:GO demo with a sample every other tick: two ticks apart is no gap, three is.
	states[0].tick = 98
	if cause, at := latestEvent(states, 0, 7, 2); cause != causeDrew || at != 100 {
		t.Errorf("every other tick: %v %d, want drew", cause, at)
	}
	states[0].tick = 97
	if cause, _ := latestEvent(states, 0, 7, 2); cause != causeNone {
		t.Errorf("every other tick, across a gap: %v", cause)
	}
}

func TestSnapshotTicks(t *testing.T) {
	every := func(step, n int) *track {
		tr := &track{}
		for i := 0; i < n; i++ {
			tr.samples = append(tr.samples, sample{tick: 100 + i*step})
		}
		return tr
	}
	if got := snapshotTicks([]*track{every(1, 50)}); got != 1 {
		t.Errorf("every tick: %d", got)
	}
	tr := every(2, 50)
	tr.samples = append(tr.samples, sample{tick: tr.samples[len(tr.samples)-1].tick + 3})
	tr.snapshot = snapshotTicks([]*track{tr})
	if tr.snapshot != 2 || !tr.contiguous(1) || tr.contiguous(len(tr.samples)-1) {
		t.Errorf("every other tick: step %d, 2 apart %v, 3 apart %v", tr.snapshot, tr.contiguous(1),
			tr.contiguous(len(tr.samples)-1))
	}
	if one := every(2, 3); one.contiguous(1) {
		t.Error("a 2-tick step on a demo of every tick is a gap")
	}
}

func TestRuleFDrewAndScoped(t *testing.T) {
	w := ak()
	base := w.baseInaccuracy(false, 0)
	tr := freshTrack(0, 199, func(s *sample) {
		if s.tick < 195 {
			s.item = 42
		}
	})
	sh := freshShot(200, base+0.001, -1, 0)
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictRecovering || sh.cause != causeDrew || sh.causeTicks != 5 {
		t.Errorf("drew: %v %v %d", sh.verdict, sh.cause, sh.causeTicks)
	}
	sh = freshShot(200, base+0.00077, -1, 0)
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictAccurate || !sh.recovered {
		t.Errorf("drew, recovered: %v", sh.verdict)
	}
	tr = freshTrack(0, 199, func(s *sample) {
		if s.tick < 195 {
			s.item, s.onGround = 42, false
		}
	})
	sh = freshShot(200, base+0.001, -1, 0)
	freshPenalty(sh, tr, tm64)
	if sh.cause != causeDrew {
		t.Errorf("drew and landed on one tick: %v", sh.cause)
	}
	tr = freshTrack(0, 199, func(s *sample) {
		s.item = 7
		if s.tick < 195 {
			s.item = 42
		}
		s.onGround = s.tick < 196 || s.tick >= 198
	})
	sh = freshShot(200, base+0.001, -1, 0)
	freshPenalty(sh, tr, tm64)
	if sh.cause != causeLanding || sh.causeTicks != 2 {
		t.Errorf("drew, then landed: %v %d", sh.cause, sh.causeTicks)
	}

	awp := findWeapon(9)
	tr = &track{}
	for tick := 100; tick < 200; tick++ {
		mode := int8(0)
		if tick >= 190 {
			mode = 1
		}
		tr.samples = append(tr.samples, sample{tick: tick, onGround: true, item: 9, mode: mode})
	}
	sh = freshShot(200, 0.02, -1, 0)
	sh.weapon, sh.modeIndex = awp, 1
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictRecovering || sh.cause != causeScoped || sh.causeTicks != 10 {
		t.Errorf("scoped in: %v %v %d", sh.verdict, sh.cause, sh.causeTicks)
	}
	tr = &track{}
	for tick := 100; tick < 200; tick++ {
		tr.samples = append(tr.samples, sample{tick: tick, onGround: true, item: 9})
	}
	sh = freshShot(200, 0.0808, -1, 0)
	sh.weapon, sh.modeIndex = awp, 1
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictRecovering || sh.cause != causeScoped || sh.causeTicks != 0 {
		t.Errorf("scoped in on the shot's tick: %v %v %d", sh.verdict, sh.cause, sh.causeTicks)
	}
	tr = &track{}
	for tick := 0; tick <= 200; tick++ {
		tr.samples = append(tr.samples, sample{tick: tick, onGround: true, item: 9, mode: 1})
	}
	tr.samples[200].mode = 0
	sh = freshShot(200, 0.02, -1, 0)
	sh.weapon, sh.modeIndex = awp, 1
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictAccurate || sh.recovered {
		t.Errorf("scoped all along: %v %v, want accurate (no event), not recovered", sh.verdict, sh.cause)
	}
}

func TestRuleFHeldAndLife(t *testing.T) {
	w := ak()
	base := w.baseInaccuracy(false, 0)
	tr := freshTrack(0, 199, func(s *sample) {
		if s.tick < 195 {
			s.item = -1
		}
	})
	sh := freshShot(200, base+0.001, -1, 0)
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictAccurate || sh.recovered {
		t.Errorf("nothing held, then the AK: %v %v", sh.verdict, sh.cause)
	}
	tr.samples[194].onGround = false
	sh = freshShot(200, base+0.001, -1, 0)
	freshPenalty(sh, tr, tm64)
	if sh.cause != causeLanding || sh.causeTicks != 5 {
		t.Errorf("nothing held, landed: %v %d", sh.cause, sh.causeTicks)
	}
	tr = freshTrack(0, 199, func(s *sample) {
		s.onGround = s.tick != 100
		s.newLife = s.tick == 160
	})
	tr.samples = append(tr.samples[:150], tr.samples[160:]...)
	sh = freshShot(200, base+0.001, -1, 0)
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictAccurate || sh.recovered {
		t.Errorf("landed in the life before: %v %v", sh.verdict, sh.cause)
	}
	tr.samples[150].onGround = false
	sh = freshShot(200, base+0.001, -1, 0)
	freshPenalty(sh, tr, tm64)
	if sh.cause != causeLanding || sh.causeTicks != 39 {
		t.Errorf("landed on the life's second tick: %v %d", sh.cause, sh.causeTicks)
	}
	tr = freshTrack(0, 109, func(s *sample) { s.onGround = s.tick != 100 })
	sh = freshShot(150, base+0.001, -1, 0)
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictAccurate || sh.recovered {
		t.Errorf("a shot after a gap: %v %v", sh.verdict, sh.cause)
	}
	for _, c := range []struct {
		from  int
		cause freshCause
	}{{142, causeNone}, {141, causeLanding}} {
		tr = freshTrack(0, 199, func(s *sample) { s.onGround = s.tick != 100 })
		tr.samples = append(tr.samples[:110], tr.samples[c.from:]...)
		sh = freshShot(150, base+0.001, -1, 0)
		freshPenalty(sh, tr, tm64)
		if sh.cause != c.cause {
			t.Errorf("samples again from %d: %v, want %v", c.from, sh.cause, c.cause)
		}
	}
}

func TestRuleFNotCauses(t *testing.T) {
	w := ak()
	tr := freshTrack(90, 199, func(s *sample) {
		s.crouched = s.tick > 150
		s.onGround = s.tick < 120 || s.tick >= 130
	})
	sh := freshShot(200, w.baseInaccuracy(false, 0), 100, w.baseInaccuracy(false, 0))
	sh.ducking = true
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictAccurate || !sh.recovered || !sh.freshTested {
		t.Errorf("crouched since: %v recovered %v", sh.verdict, sh.recovered)
	}
	sh = freshShot(200, w.baseInaccuracy(false, 0)+0.002, 100, w.baseInaccuracy(false, 0))
	sh.ducking = true
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictRecovering || sh.cause != causeLanding {
		t.Errorf("crouched after a landing: %v %v", sh.verdict, sh.cause)
	}
	sh = freshShot(200, 0.2, 100, 0.0142)
	sh.burstShot = 2
	freshPenalty(sh, tr, tm64)
	if sh.freshTested || sh.verdict != verdictAccurate {
		t.Error("a spray shot is tested")
	}
	sh = freshShot(200, 0.2, 100, 0.0142)
	sh.verdict = verdictMoving
	freshPenalty(sh, tr, tm64)
	if sh.freshTested || sh.verdict != verdictMoving {
		t.Error("a moving shot is tested")
	}
}

func TestRuleFPreviousShotOfAnotherGun(t *testing.T) {
	w := ak()
	base := w.baseInaccuracy(false, 0)
	tr := freshTrack(0, 199, func(s *sample) { s.onGround = s.tick < 60 || s.tick >= 185 })
	sh := freshShot(200, base+0.001, -1, 0)
	prev := akShot(190)
	prev.weapon, prev.penaltyUsed, prev.hasPenaltyUsed = findWeapon(1), 0.5, true
	sh.previous = prev
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictRecovering || sh.cause != causeLanding {
		t.Errorf("after a Deagle shot: %v %v", sh.verdict, sh.cause)
	}
}

func TestPunchModel(t *testing.T) {
	u := [3]float32{3.56, 0, 0}
	if got := hitPunchOffset(u, 200, 100); math.Abs(got-2*3.56) > 1e-6 {
		t.Errorf("at its base time: %v", got)
	}
	if got := hitPunchOffset(u, 200, 90); math.Abs(got-2*3.56) > 1e-6 {
		t.Errorf("before its base time it sits at its base: %v", got)
	}
	u0 := float64(u[0])
	one := u0*math.Exp(-8.0/128) - 18.0/128
	if got := hitPunchOffset(u, 200, 100.5); math.Abs(got-2*one) > 1e-12 {
		t.Errorf("one step: %v, want %v", got, 2*one)
	}
	if got := hitPunchOffset(u, 200, 100.25); math.Abs(got-(u0+one)) > 1e-12 {
		t.Errorf("half a step: %v", got)
	}
	if got := hitPunchOffset(u, 200, 100+7.0); got == 0 {
		t.Error("gone too soon")
	}
	if got := hitPunchOffset(u, 200, 100+7.5); got != 0 {
		t.Errorf("still there after 117 ms: %v", got)
	}
	if got := hitPunchOffset([3]float32{0.03, 0, 0}, 200, 100); got != 0 {
		t.Errorf("under the cut-off: %v", got)
	}
	if got := hitPunchOffset([3]float32{0.02, 0, 0.025}, 200, 100); math.Abs(got-0.04) > 1e-7 {
		t.Errorf("roll keeps it over the cut-off but doesn't move the bullet: %v", got)
	}
	if a := punchValue([3]float64{}, [3]float64{-10, 0, 0}, 1); math.Abs(a[0]-(-10.0/256*(1+math.Exp(-4.5/128)))) > 1e-12 {
		t.Errorf("velocity step: %v", a)
	}
	big := [3]float64{-36, 0, 27}
	if a := punchValue(big, [3]float64{}, punchMaxSteps+1); a != ([3]float64{}) {
		t.Errorf("past the end: %v", a)
	}
	if a := punchValue(big, [3]float64{}, math.NaN()); a != ([3]float64{}) {
		t.Errorf("not a number: %v", a)
	}
}

func TestPunchMark(t *testing.T) {
	sh := groundShot(100, 0.006, 0.006)
	sh.fb.spread = 0.0005
	sh.punch = punchState{has: true, before: [3]float32{3.56, 0, 0}, beforeTick: 200, after: [3]float32{3.56, 0, 0},
		afterTick: 200, predictableTick: 201, predictableInterp: 0.25}
	punchMark(sh)
	cone := math.Atan(float64(float32(0.006))+float64(float32(0.0005))) * 180 / math.Pi
	if !sh.hasPunch || !sh.punched || math.Abs(sh.coneDeg-cone) > 1e-9 || sh.hitPunchDeg < 6 {
		t.Errorf("punched: %+v", sh.punch)
	}
	if math.Abs(sh.punchShotTicks-0.25) > 1e-12 || !(sh.punchCleanTicks > sh.punchShotTicks) ||
		!(sh.punchGoneTicks > sh.punchCleanTicks) || hitPunchOffset(sh.punch.before, 0, sh.punchCleanTicks) > sh.coneDeg {
		t.Errorf("punch times: %v %v %v", sh.punchShotTicks, sh.punchCleanTicks, sh.punchGoneTicks)
	}
	// tests/test_game_shot.cpp's cases.
	p2000Cone := math.Atan(float64(float32(0.0278836228))+float64(float32(0.002))) * 180 / math.Pi
	for _, c := range []struct {
		u           [3]float32
		cone        float64
		clean, gone float64
	}{
		{[3]float32{-3.5332916, 0, 0}, p2000Cone, 4.892894, 7.369144},
		{[3]float32{-36, 0, 27}, 0, 24.052692, 24.052692},
	} {
		if got := hitPunchTicksUntil(c.u, 0); math.Abs(got-c.gone) > 1e-4 {
			t.Errorf("gone %v: %v, want %v", c.u, got, c.gone)
		}
		if got := hitPunchTicksUntil(c.u, c.cone); math.Abs(got-c.clean) > 1e-4 {
			t.Errorf("clean %v: %v, want %v", c.u, got, c.clean)
		}
	}
	if got := hitPunchTicksUntil([3]float32{-3, 0, 0}, 100); got != 0 {
		t.Errorf("already within: %v", got)
	}
	sh.punch.before, sh.punch.beforeTick = [3]float32{}, 0
	punchMark(sh)
	if sh.punched || sh.hitPunchDeg != 0 {
		t.Errorf("hit after the shot in its tick: %v %v", sh.punched, sh.hitPunchDeg)
	}
	sh.punch = punchState{}
	punchMark(sh)
	if sh.hasPunch {
		t.Error("a mark without punch fields")
	}
}

func TestRuleFReference(t *testing.T) {
	w, awp := ak(), findWeapon(9)
	prev := akShot(100)
	prev.penaltyUsed, prev.hasPenaltyUsed = 0.01, true
	prev.accuracyPenalty = 0.5
	if got, want := shotAdded(prev, w), 0.01+w.fireInaccuracy(0)-w.baseInaccuracy(false, 0); got != want {
		t.Errorf("AK: %v, want %v", got, want)
	}
	prev = akShot(100)
	prev.weapon, prev.modeIndex = awp, 1
	prev.accuracyPenalty = 0.0808
	prev.penaltyUsed, prev.hasPenaltyUsed = 0.002, true
	want := 0.002 + awp.fireInaccuracy(1) - awp.baseInaccuracy(false, 1)
	if got := shotAdded(prev, awp); math.Abs(got-want) > 1e-12 {
		t.Errorf("scoped AWP: %v, want %v", got, want)
	}
	tr := &track{}
	for tick := 100; tick < 300; tick++ {
		mode := int8(0)
		if tick >= 270 {
			mode = 1
		}
		tr.samples = append(tr.samples, sample{tick: tick, onGround: true, item: 9, mode: mode})
	}
	sh := freshShot(300, awp.baseInaccuracy(false, 1)+0.0065, -1, 0)
	sh.weapon, sh.modeIndex, sh.previous = awp, 1, prev
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictRecovering || sh.cause != causeScoped || sh.causeTicks != 30 {
		t.Errorf("AWP scoped in 30 ticks before: %v %v %d", sh.verdict, sh.cause, sh.causeTicks)
	}
	sh = freshShot(300, awp.baseInaccuracy(false, 1)+0.005, -1, 0)
	sh.weapon, sh.modeIndex, sh.previous = awp, 1, prev
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictAccurate || !sh.recovered {
		t.Errorf("AWP 0.005 over its floor: %v, want accurate", sh.verdict)
	}
	prev.hasPenaltyUsed = false
	sh = freshShot(300, awp.baseInaccuracy(false, 1)+0.005, -1, 0)
	sh.weapon, sh.modeIndex, sh.previous = awp, 1, prev
	freshPenalty(sh, tr, tm64)
	if sh.verdict != verdictAccurate || !sh.recovered {
		t.Errorf("no penalty used before: %v, want accurate against a tenth of 0.054", sh.verdict)
	}
}

func TestRuleFShotBeforeInAnotherLife(t *testing.T) {
	w := ak()
	base := w.baseInaccuracy(false, 0)
	died := &track{}
	for tick := 0; tick < 400; tick++ {
		if tick >= 100 && tick < 200 {
			continue
		}
		died.samples = append(died.samples, sample{tick: tick, onGround: tick < 370 || tick >= 380, item: 7, pawn: 1})
	}
	newPawn := freshTrack(0, 399, func(s *sample) {
		s.onGround = s.tick < 370 || s.tick >= 380
		if s.tick >= 200 {
			s.pawn = 2
		}
	})
	sameLife := freshTrack(0, 399, func(s *sample) { s.onGround = s.tick < 370 || s.tick >= 380 })
	for _, c := range []struct {
		name string
		tr   *track
		want verdict
	}{{"died between", died, verdictRecovering}, {"new pawn", newPawn, verdictRecovering},
		{"same life", sameLife, verdictAccurate}} {
		sh := freshShot(390, base+0.003, 50, 0.2)
		freshPenalty(sh, c.tr, tm64)
		if sh.verdict != c.want {
			t.Errorf("%s: %v, want %v", c.name, sh.verdict, c.want)
		}
	}
	if !died.sameLife(0, 99) || died.sameLife(50, 390) || !died.sameLife(250, 399) || newPawn.sameLife(150, 250) {
		t.Error("sameLife")
	}
	quick := freshTrack(0, 399, func(s *sample) { s.newLife = s.tick == 120 })
	quick.samples = append(quick.samples[:110], quick.samples[120:]...)
	unseen := freshTrack(0, 399, func(s *sample) {})
	unseen.samples = append(unseen.samples[:110], unseen.samples[141:]...)
	away := freshTrack(0, 399, func(s *sample) {})
	away.samples = append(away.samples[:110], away.samples[142:]...)
	if quick.sameLife(100, 130) || !quick.sameLife(120, 130) || !unseen.sameLife(100, 150) || away.sameLife(100, 150) {
		t.Error("sameLife: a quick respawn or a gap")
	}
	long := freshTrack(0, 399, func(s *sample) {})
	long.samples = append(long.samples[:110], long.samples[200:]...)
	if !unseen.sameLife(120, 150) || away.sameLife(120, 150) || !long.sameLife(100, 141) || long.sameLife(100, 142) {
		t.Error("sameLife: a shot inside a gap")
	}
}
