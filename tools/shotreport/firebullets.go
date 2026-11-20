package main

import "math"

// The HUD's Rules V, F and P (docs/shot-report.md). tools/test_rules_in_sync.py checks the constants against the HUD's.
const (
	moveTermLimit         = 0.000001
	freshPenaltyShare     = 0.1
	freshPenaltySlack     = 0.0000001
	freshEventWindowTicks = 256 // at 64 ticks: 4 s
	punchDecayExponential = 8
	punchDecayLinear      = 18
	punchVelocityDecay    = 4.5
	punchCutoffDegrees    = 0.03125
)

const (
	// Base ticks count these half-tick steps.
	punchStepSeconds   = 0.0078125
	punchStepsPerTick  = 2
	punchBulletScale   = 2
	punchBaseLeadTicks = 0.5
	punchSolveSteps    = 40
	punchTickMs        = punchStepSeconds * punchStepsPerTick * 1000
	punchMaxSteps      = 3000
)

type gameRecord struct {
	has         bool
	inaccuracy  float32
	spread      float32
	recoilIndex float32
	mode        int
	hasExtra    bool
	move, air   float32
}

func (r gameRecord) cone() float64 {
	return math.Atan(float64(r.inaccuracy)+float64(r.spread)) * 180 / math.Pi
}

func (r gameRecord) extraTerms() (term, penalty float64) {
	return float64(r.move), float64(r.inaccuracy) - float64(r.move) - float64(r.air)
}

type verdictSource int

const (
	sourceSpeed verdictSource = iota
	sourceGame
)

func (s verdictSource) String() string {
	if s == sourceGame {
		return "fb"
	}
	return "speed"
}

// Without Extra, a landing tick's penalty can't be told from a term. A negative term means the shot tick's own recovery
// ran first (finding 39).
func gameMoveTerm(r gameRecord, penaltyBefore, recoilBefore float32, hasPenaltyBefore, groundBefore bool,
	w *weaponSpeed, crouched bool, k int, tickInterval float64) (term, penalty float64, ok bool) {
	if !r.has {
		return 0, 0, false
	}
	if r.hasExtra {
		term, penalty = r.extraTerms()
		return term, penalty, true
	}
	if !groundBefore || !hasPenaltyBefore {
		return 0, 0, false
	}
	inaccuracy := float64(r.inaccuracy)
	p := float64(penaltyBefore)
	if d := inaccuracy - p; d >= 0 {
		return d, p, true
	}
	base := w.baseInaccuracy(crouched, k)
	time := float64(float32(w.recovery.time(crouched, int(math.Floor(float64(recoilBefore))))))
	if time > 0 {
		p = base + (p-base)*math.Pow(10, -tickInterval/time)
	}
	return inaccuracy - p, p, true
}

func judgeShot(sh *shot, tm timing) {
	sh.source = sourceSpeed
	sh.penaltyUsed, sh.hasPenaltyUsed = float64(sh.penaltyBefore), sh.hasPenaltyBefore
	sh.hasMoveTerm = false
	if !sh.fb.has || !sh.hasSample {
		return
	}
	if !sh.onGround {
		sh.source = sourceGame
		if sh.fb.hasExtra {
			sh.moveTerm, sh.penaltyUsed = sh.fb.extraTerms()
			sh.hasMoveTerm, sh.hasPenaltyUsed = true, true
		}
		return
	}
	recoil := sh.recoilBefore
	if !sh.hasRecoilBefore {
		recoil = sh.fb.recoilIndex
	}
	term, penalty, ok := gameMoveTerm(sh.fb, sh.penaltyBefore, recoil, sh.hasPenaltyBefore, sh.groundBefore,
		sh.weapon, sh.ducking, sh.modeIndex, 1/tm.tickRate)
	if !ok {
		return
	}
	sh.source = sourceGame
	sh.moveTerm, sh.hasMoveTerm = term, true
	sh.penaltyUsed, sh.hasPenaltyUsed = penalty, true
	sh.verdict = verdictAccurate
	if term > moveTermLimit {
		sh.verdict = verdictMoving
	}
}

type freshCause int

const (
	causeNone freshCause = iota
	causeLanding
	causeScoped
	causeDrew
)

func (c freshCause) String() string {
	switch c {
	case causeLanding:
		return "landing"
	case causeScoped:
		return "scoped"
	case causeDrew:
		return "drew"
	default:
		return ""
	}
}

type tickState struct {
	tick     int
	onGround bool
	crouched bool
	item     int
	mode     int
}

// step is the demo's ticks between samples: an event lies between two samples that far apart.
func latestEvent(states []tickState, from, item, step int) (freshCause, int) {
	cause, at := causeNone, 0
	for i := 1; i < len(states); i++ {
		g, before := states[i], states[i-1]
		if g.tick < from || before.tick >= g.tick || before.tick < g.tick-step {
			continue
		}
		c := causeNone
		held := g.item >= 0 && before.item >= 0
		switch {
		case held && g.item == item && before.item != item:
			c = causeDrew
		case held && g.item == item && g.mode != before.mode:
			c = causeScoped
		case g.onGround && !before.onGround:
			c = causeLanding
		}
		if c != causeNone {
			cause, at = c, g.tick
		}
	}
	return cause, at
}

func freshPenalty(sh *shot, t *track, tm timing) {
	sh.freshTested, sh.recovered, sh.cause, sh.causeTicks = false, false, causeNone, 0
	if sh.burstShot != 1 || sh.verdict != verdictAccurate || !sh.hasPenaltyUsed {
		return
	}
	sh.freshTested = true
	w, k := sh.weapon, sh.modeIndex
	excess := sh.penaltyUsed - w.baseInaccuracy(false, k)
	added := w.fireInaccuracy(k)
	previous := sh.previous
	sameGun := previous != nil && previous.weapon == w && t.sameLife(previous.tick, sh.tick)
	if sameGun && previous.hasPenaltyUsed {
		added = shotAdded(previous, w)
	}
	sh.recovered = excess <= freshPenaltyShare*added+freshPenaltySlack
	if sh.recovered {
		return
	}
	from := sh.tick - tm.freshEventWindow
	if sameGun && previous.tick+1 > from {
		from = previous.tick + 1
	}
	from = t.lifeFrom(sh.tick, from)
	cause, at := latestEvent(shooterStates(t, sh, from-1), from, w.itemDefinitionIndex, t.step())
	if cause == causeNone {
		return
	}
	sh.verdict, sh.cause, sh.causeTicks = verdictRecovering, cause, sh.tick-at
}

// Not the networked penalty after the shot: a bolt-action sniper unscopes as it fires, and the unscoped floor swallows
// the shot's own.
func shotAdded(previous *shot, w *weaponSpeed) float64 {
	return previous.penaltyUsed + w.fireInaccuracy(previous.modeIndex) - w.baseInaccuracy(false, previous.modeIndex)
}

func shooterStates(t *track, sh *shot, first int) []tickState {
	var states []tickState
	for i := max(t.at(first), 0); i < len(t.samples) && t.samples[i].tick < sh.tick; i++ {
		s := t.samples[i]
		states = append(states, tickState{tick: s.tick, onGround: s.onGround, crouched: s.crouched, item: s.item,
			mode: int(s.mode)})
	}
	return append(states, tickState{tick: sh.tick, onGround: sh.onGround, crouched: sh.ducking,
		item: sh.weapon.itemDefinitionIndex, mode: sh.modeIndex})
}

type punchState struct {
	has                   bool
	before, after         [3]float32
	beforeTick, afterTick int
	predictableTick       int
	predictableInterp     float32
}

func (p punchState) attackTime() (float64, bool) {
	if !p.has || p.predictableTick <= 0 {
		return 0, false
	}
	return float64(p.predictableTick)/punchStepsPerTick + float64(p.predictableInterp) - punchBaseLeadTicks, true
}

func punchStep(a, v [3]float64) ([3]float64, [3]float64) {
	const h = punchStepSeconds
	e := math.Exp(-punchDecayExponential * h)
	for i := range a {
		a[i] *= e
	}
	length := math.Sqrt(a[0]*a[0] + a[1]*a[1] + a[2]*a[2])
	if linear := punchDecayLinear * h; length > linear {
		f := 1 - linear/length
		for i := range a {
			a[i] *= f
		}
	} else {
		a = [3]float64{}
	}
	ev := math.Exp(-punchVelocityDecay * h)
	for i := range a {
		next := v[i] * ev
		a[i] += h / 2 * (v[i] + next)
		v[i] = next
	}
	return a, v
}

func punchValue(a0, v0 [3]float64, n float64) [3]float64 {
	if n < 0 {
		n = 0
	}
	if n > punchMaxSteps || math.IsNaN(n) {
		return [3]float64{}
	}
	steps := int(math.Floor(n))
	a, v := a0, v0
	for k := 0; k < steps; k++ {
		if a == ([3]float64{}) && v == ([3]float64{}) {
			break
		}
		a, v = punchStep(a, v)
	}
	b, _ := punchStep(a, v)
	r := n - float64(steps)
	var p [3]float64
	for i := range p {
		p[i] = a[i]*(1-r) + b[i]*r
	}
	if math.Sqrt(p[0]*p[0]+p[1]*p[1]+p[2]*p[2]) < punchCutoffDegrees {
		return [3]float64{}
	}
	return p
}

// Roll turns the view, not the bullet.
func hitPunchOffset(u [3]float32, baseTick int, t float64) float64 {
	a := [3]float64{float64(u[0]), float64(u[1]), float64(u[2])}
	if a == ([3]float64{}) {
		return 0
	}
	p := punchValue(a, [3]float64{}, punchStepsPerTick*(t-float64(baseTick)/punchStepsPerTick))
	return punchBulletScale * math.Hypot(p[0], p[1])
}

func hitPunchTicksUntil(u [3]float32, degrees float64) float64 {
	lo, hi := 0.0, float64(punchMaxSteps)/punchStepsPerTick
	if hitPunchOffset(u, 0, lo) <= degrees {
		return 0
	}
	for i := 0; i < punchSolveSteps; i++ {
		mid := 0.5 * (lo + hi)
		if hitPunchOffset(u, 0, mid) <= degrees {
			hi = mid
		} else {
			lo = mid
		}
	}
	return hi
}

func punchMark(sh *shot) {
	sh.hasPunch, sh.hitPunchDeg, sh.coneDeg, sh.punched = false, 0, 0, false
	sh.punchShotTicks, sh.punchCleanTicks, sh.punchGoneTicks = 0, 0, 0
	if !sh.fb.has {
		return
	}
	t, ok := sh.punch.attackTime()
	if !ok {
		return
	}
	p := sh.punch
	offset := hitPunchOffset(p.before, p.beforeTick, t)
	u, baseTick := p.before, p.beforeTick
	if p.after != p.before || p.afterTick != p.beforeTick {
		if o := hitPunchOffset(p.after, p.afterTick, t); o < offset {
			offset, u, baseTick = o, p.after, p.afterTick
		}
	}
	sh.hasPunch, sh.hitPunchDeg, sh.coneDeg = true, offset, sh.fb.cone()
	sh.punched = offset > 0 && offset > sh.coneDeg
	if sh.punched {
		sh.punchShotTicks = t - float64(baseTick)/punchStepsPerTick
		sh.punchCleanTicks = hitPunchTicksUntil(u, sh.coneDeg)
		sh.punchGoneTicks = hitPunchTicksUntil(u, 0)
	}
}
