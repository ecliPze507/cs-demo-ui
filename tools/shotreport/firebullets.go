package main

import "math"

// Shots judged by the game's own record of each one: the server's FireBullets temp entity (CMsgTEFireBullets, "FB"),
// which every CS2 demo carries per trigger pull. It holds the inaccuracy and spread the bullet was fired with and the
// recoil index; matchmaking demos add "Extra", the game's own movement and air terms. The three rules below are the
// HUD's too (docs/shot-report.md; the evidence in docs/validation.md):
//
//   - Rule V, the verdict: on the ground, the shot is moving when the game's movement term is above moveTermLimit:
//     Extra's, else the inaccuracy less the weapon's networked m_fAccuracyPenalty of the tick before (inaccuracy = that
//     penalty + movement term + air term, bit for bit on 10,501 matchmaking shots without a term). There's no AT LIMIT
//     for a shot with a record. A landing tick without Extra and a shot without a record keep the speed rule.
//   - Rule F, fresh penalties: a burst's first shot the game calls accurate is RECOVERING when its penalty is still
//     a tenth of a shot's (freshPenaltyShare) above the standing floor and it landed, drew the gun or changed its mode
//     (scope) since the shot before of the same gun, within 4 s.
//   - Rule P, the punch mark: the hit punch (aim punch from being shot) moved the bullet further than the gun's spread
//     cone. It doesn't change the verdict.
//
// Every constant here is the HUD's too; tools/test_rules_in_sync.py compares them.
const (
	// A movement term above this is one. Without Extra the term is worked out from the penalty, and on matchmaking
	// shots that has no term its model error is at most 1.9e-9; the smallest real term is 4.5e-5.
	moveTermLimit = 0.000001
	// A burst's first shot carries a fresh penalty when what's left above the base is more than this share of what the
	// shot before added (the burst rule's own tenth)...
	freshPenaltyShare = 0.1
	// ... by more than this, for float rounding.
	freshPenaltySlack = 0.0000001
	// Events are looked for this many ticks back at most (4 s; after the shot before of the same gun). There's no
	// clock on an event: the penalty test decides whether anything is left of it (a landing leaves up to 0.31 above
	// the floor, a re-draw's lasts past one recovery time).
	freshEventWindowTicks = 256
	// The aim punch, stepped every half tick: each part (own recoil, hit punch) decays by this exponential rate a
	// second...
	punchDecayExponential = 8
	// ... then by this many degrees a second along its direction (to 0 when less is left)...
	punchDecayLinear = 18
	// ... and the own-recoil part's velocity by this exponential rate a second (the hit punch has none).
	punchVelocityDecay = 4.5
	// A part whose length (pitch, yaw and roll) is under this many degrees reads 0.
	punchCutoffDegrees = 0.03125
)

const (
	// The punch is stepped every 1/128 s, twice a tick: base ticks count half ticks.
	punchStepSeconds  = 0.0078125
	punchStepsPerTick = 2
	// The bullet moves by this many times the networked punch (FB angles = eye + 2 x punch, 1,828 of 1,832 shots).
	punchBulletScale = 2
	// A shot writes its own recoil's new base time this many ticks after the attack (14,945 of 14,945 shots).
	punchBaseLeadTicks = 0.5
	// Rule P's times are found by halving the span a punch can last this many times.
	punchSolveSteps = 40
	// A punch-model tick in ms: it steps twice a 64-tick tick.
	punchTickMs = punchStepSeconds * punchStepsPerTick * 1000
	// After this many steps every punch the game can deal is long gone.
	punchMaxSteps = 3000
)

// gameRecord is a shot's FireBullets record.
type gameRecord struct {
	has         bool
	inaccuracy  float32
	spread      float32
	recoilIndex float32
	mode        int // the weapon mode fired; the hand for the Dual Berettas
	hasExtra    bool
	move, air   float32 // Extra's inaccuracy_move and inaccuracy_air
}

// cone is the spread cone's half angle in degrees: inaccuracy and spread are tangents.
func (r gameRecord) cone() float64 {
	return math.Atan(float64(r.inaccuracy)+float64(r.spread)) * 180 / math.Pi
}

// extraTerms are Extra's movement term and the penalty the shot used: the inaccuracy less the movement and air terms.
func (r gameRecord) extraTerms() (term, penalty float64) {
	return float64(r.move), float64(r.inaccuracy) - float64(r.move) - float64(r.air)
}

type verdictSource int

const (
	sourceSpeed verdictSource = iota // the speed rule: no record, or a landing tick without Extra
	sourceGame                       // the game's record (Rule V)
)

func (s verdictSource) String() string {
	if s == sourceGame {
		return "fb"
	}
	return "speed"
}

// gameMoveTerm is Rule V's movement term for a shot on the ground on its tick, and the penalty the shot used. ok is
// false when only the speed rule can tell: no record, a landing tick without Extra (the landing penalty went in
// before the shot and can't be told from a term), or no penalty for the tick before.
//
// Without Extra the term is the inaccuracy less the penalty of the tick before; when that's negative the shot tick's
// own recovery ran first (2.5% of shots), so one tick of recovery is taken off the penalty: by the shot tick's stance
// and the recovery time of the weapon's recoil index of the tick before (as every tick's recovery, finding 39; the
// record's own index has often decayed a tick further on these shots: 281 of 281 matchmaking shots right with the
// tick before's, 277 with the record's).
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

// judgeShot applies Rule V to a shot whose speed verdict analyzeShot has set, and records the penalty the shot used.
func judgeShot(sh *shot, tm timing) {
	sh.source = sourceSpeed
	sh.penaltyUsed, sh.hasPenaltyUsed = float64(sh.penaltyBefore), sh.hasPenaltyBefore
	sh.hasMoveTerm = false
	if !sh.fb.has || !sh.hasSample {
		return
	}
	if !sh.onGround {
		sh.source = sourceGame // in the air, whatever the record says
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

// freshCause is what put a fresh penalty on a burst's first shot.
type freshCause int

const (
	causeNone    freshCause = iota
	causeLanding            // landed: the jump's or fall's penalty
	causeScoped             // the gun's mode changed (scoped in or out): the other mode's penalty
	causeDrew               // the gun was drawn: its deploy penalty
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

// tickState is what Rule F reads of a shooter on one tick.
type tickState struct {
	tick     int
	onGround bool
	crouched bool // FL_DUCKING
	item     int  // the active weapon's item definition index, -1 for none (sample.item)
	mode     int  // its mode index (weaponSpeed.modeIndex)
}

// latestEvent finds the latest event among states (in tick order, the last one the shot's tick, with the shot's gun in
// the mode it fired in, so a sniper's unscoping as it fires is none) on a tick from on: landing (on the ground, not on
// the tick before), drew (the gun active, not on the tick before) or scoped (the gun active on both, its mode index
// changed). A tick whose tick before the demo lacks (a dropped frame, a respawn) has none. On one tick a drew comes
// before a scope change, and both before a landing. The cause and its tick; causeNone when there's none.
func latestEvent(states []tickState, from, item int) (freshCause, int) {
	cause, at := causeNone, 0
	for i := 1; i < len(states); i++ {
		g, before := states[i], states[i-1]
		if g.tick < from || before.tick != g.tick-1 {
			continue
		}
		c := causeNone
		held := g.item >= 0 && before.item >= 0 // nothing held is unknown, as in the HUD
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

// freshPenalty applies Rule F to a burst's first shot the game called accurate (assignBursts calls it once the burst
// is known): RECOVERING when what's left of its penalty above the gun's standing floor for its mode, X, is more than a
// tenth of what the clock's shot before added (shotAdded, if it was the same gun in the same life; else what a shot in
// this mode adds) and there was an event (latestEvent) on a tick within freshEventWindowTicks and after that shot
// before. X is measured from the standing floor whatever the stance, so a crouch, whose lower floor the penalty takes
// a recovery time to reach, never makes a shot unrecovered; nor is a shot before a tick short of its own recovery a
// cause.
func freshPenalty(sh *shot, t *track) {
	sh.freshTested, sh.recovered, sh.cause, sh.causeTicks = false, false, causeNone, 0
	if sh.burstShot != 1 || sh.verdict != verdictAccurate || !sh.hasPenaltyUsed {
		return
	}
	sh.freshTested = true
	w, k := sh.weapon, sh.modeIndex
	excess := sh.penaltyUsed - w.baseInaccuracy(false, k)
	added := w.fireInaccuracy(k)
	// The shot before counts in the same life only, as on the HUD, whose clock restarts on a death or a new pawn.
	previous := sh.previous
	sameGun := previous != nil && previous.weapon == w && t.sameLife(previous.tick, sh.tick)
	if sameGun && previous.hasPenaltyUsed {
		added = shotAdded(previous, w)
	}
	sh.recovered = excess <= freshPenaltyShare*added+freshPenaltySlack
	if sh.recovered {
		return
	}
	from := sh.tick - freshEventWindowTicks
	if sameGun && previous.tick+1 > from {
		from = previous.tick + 1
	}
	from = t.lifeFrom(sh.tick, from) // events in the shot's life only: the HUD's clock restarts at its start
	cause, at := latestEvent(shooterStates(t, sh, from-1), from, w.itemDefinitionIndex)
	if cause == causeNone {
		return
	}
	sh.verdict, sh.cause, sh.causeTicks = verdictRecovering, cause, sh.tick-at
}

// shotAdded is what the shot before, of the same gun, left above the gun's standing floor: the penalty it was fired
// with plus what a shot adds (m_flInaccuracyFire), less the standing floor, all of the mode it fired in. Not the
// networked penalty after it: a bolt-action sniper unscopes as it fires and its penalty jumps to the unscoped floor,
// which swallows the shot's own (all 731 scoped AWP and SSG 08 shots in the corpus end exactly on it).
func shotAdded(previous *shot, w *weaponSpeed) float64 {
	return previous.penaltyUsed + w.fireInaccuracy(previous.modeIndex) - w.baseInaccuracy(false, previous.modeIndex)
}

// shooterStates are the shooter's states from tick first (or the last one before it) to the shot's tick, which is the
// shot's own: on the ground and crouched as at the shot, holding its gun in its mode.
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

// punchState is the shooter pawn's aim punch fields around a shot (m_pAimPunchServices).
type punchState struct {
	has bool // the demo networks them (not before July 2025)
	// The hit punch: m_unpredictableBaseAngle (pitch, yaw, roll) and m_unpredictableBaseTick, which counts half ticks,
	// on the tick before the shot and on the shot's tick.
	before, after         [3]float32
	beforeTick, afterTick int
	// The own recoil's base time on the shot's tick, which the shot writes: m_predictableBaseTick (half ticks) and
	// m_predictableBaseTickInterpAmount (ticks).
	predictableTick   int
	predictableInterp float32
}

// attackTime is the shot's moment in ticks, from the base time it wrote; false when it isn't known.
func (p punchState) attackTime() (float64, bool) {
	if !p.has || p.predictableTick <= 0 {
		return 0, false
	}
	return float64(p.predictableTick)/punchStepsPerTick + float64(p.predictableInterp) - punchBaseLeadTicks, true
}

// punchStep is one half-tick step of a punch part: its angle decays exponentially, then linearly along its direction
// (to nothing when less is left), then moves by its velocity, which decays too.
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

// punchValue is a punch part's angle n half-tick steps after its base time (its base angle before it), linear between
// steps; under punchCutoffDegrees long, past punchMaxSteps or for a step that isn't a number it reads 0.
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

// hitPunchOffset is how far, in degrees, a hit punch (base angle u, base tick in half ticks, no velocity) moved a
// bullet fired at time t (ticks): twice the punch, pitch and yaw only (roll turns the view, not the bullet).
func hitPunchOffset(u [3]float32, baseTick int, t float64) float64 {
	a := [3]float64{float64(u[0]), float64(u[1]), float64(u[2])}
	if a == ([3]float64{}) {
		return 0
	}
	p := punchValue(a, [3]float64{}, punchStepsPerTick*(t-float64(baseTick)/punchStepsPerTick))
	return punchBulletScale * math.Hypot(p[0], p[1])
}

// hitPunchTicksUntil is how many ticks after its base time a hit punch's offset is down to degrees or less (0 when it
// already is; degrees 0: when it reads 0). The offset only shrinks, so the first such time is found by halving.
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

// punchMark applies Rule P: the hit punch's offset at the shot, from the tick before's hit punch and, when the shot's
// tick has another (a hit in the shot's own tick), the smaller of the two, since the game used one or the other.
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
