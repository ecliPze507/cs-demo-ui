package main

import (
	"math"
	"sort"
)

// The analysis is pure: it works on what the collector read from the demo (collect.go), so the tests feed it made-up
// tracks and shots.

type result struct {
	data  *demoData
	tm    timing
	duels []*duel
	hits  hitStats
}

// analyze judges a demo's shots in three passes, each reading what the one before set: every shot on its own (Rule V,
// Rule P, the enemies around it), each player's shots in order (bursts, Rule F), then the hurt events and deaths
// (hits, targets, duels).
func analyze(data *demoData) *result {
	tm := newTiming(data.tickRate)
	shots := data.shots
	sort.SliceStable(shots, func(i, j int) bool { return shots[i].tick < shots[j].tick })
	sort.SliceStable(data.deaths, func(i, j int) bool { return data.deaths[i].tick < data.deaths[j].tick })
	for _, sh := range shots {
		analyzeShot(data.tracks[sh.player], sh, tm)
		punchMark(sh)
		findCandidates(sh, data.tracks)
	}
	assignBursts(shots, data.tracks, tm)
	hits := matchHits(shots, data.hurts, data.deaths, tm)
	duels := buildDuels(shots, data.deaths, data.roundEnds, tm)
	return &result{data: data, tm: tm, duels: duels, hits: hits}
}

// sample is one player's state at the end of one server tick, while alive.
type sample struct {
	tick int
	// Horizontal speed in units per second.
	speed    float64
	onGround bool
	crouched bool // FL_DUCKING: the gun recovers at its crouched rate (recovery.go)
	team     int
	// Bit i: the player in track i had this player spotted (m_bSpottedByMask, the radar's). Informational only: in
	// the M4 corpus a third of the hits landed on enemies it never marked as spotted, so it's no visibility test.
	spottedBy uint64
	eye       [3]float32
	// Height of the pawn's origin (its feet); the body's middle is halfway to the eyes.
	feetZ float32
	// Eye angles in degrees, as networked (m_angEyeAngles).
	pitch, yaw float32
	// The active weapon: its item definition index (any item; -1 when nothing is held or its def can't be read,
	// unknown as in the HUD), mode index (weaponSpeed.modeIndex, 0 for an item not in the table) and firing penalty
	// (m_fAccuracyPenalty), for the fresh-penalty rule and shots without the game's record.
	item       int
	mode       int8
	penalty    float32
	hasPenalty bool
	// The pawn's entity index: a new one is a new life.
	pawn int32
	// The player was dead on a tick since the sample before: this one starts a life, even on the same pawn.
	newLife bool
}

// view is the direction the player looked at the end of the tick.
func (s sample) view() [3]float64 {
	return viewVector(float64(s.pitch), float64(s.yaw))
}

func (s sample) eyes() [3]float64 {
	return [3]float64{float64(s.eye[0]), float64(s.eye[1]), float64(s.eye[2])}
}

// aimAt is the angle between a view from eye and the closer of the target's head and body, and the distance.
func aimAt(eye, view [3]float64, target sample) (angle, distance float64) {
	head := target.eyes()
	body := [3]float64{head[0], head[1], (head[2] + float64(target.feetZ)) / 2}
	angleHead, distance := angleTo(eye, view, head)
	angleBody, _ := angleTo(eye, view, body)
	return math.Min(angleHead, angleBody), distance
}

// accurateWith says whether the player was accurate for a shot with this threshold: on the ground and clearly under
// it. A tick at the limit isn't, as for the HUD's timing.
func (s sample) accurateWith(threshold float64) bool {
	return s.onGround && speedAccuracyFor(s.speed, threshold) == speedAccurate
}

type track struct {
	steamID uint64
	name    string
	// The controller's entity index (last seen): the number spec_player takes in CS2.
	slot int
	// In tick order, one per tick alive; a gap means the player was dead or not in the demo.
	samples []sample
	// For each sample, which life of the player's it's in (sameLife); built on first use.
	lives []int32
}

// lifeGapTicks is the HUD's kHudMaxTickJump: samples further apart than this are different lives, as are samples
// either side of a death or of another pawn: the HUD's clock restarts there (a death, a new pawn, a seek).
const lifeGapTicks = 32

// sameLife says whether the player was alive without a break from tick a to tick b (a <= b): the samples at or before
// each are of the same life, and no further back than a break would be (a shot's tick can be its shooter's death tick,
// without a sample).
func (t *track) sameLife(a, b int) bool {
	t.buildLives()
	i, j := t.at(a), t.at(b)
	return i >= 0 && j >= 0 && t.lives[i] == t.lives[j] && a-t.samples[i].tick <= lifeGapTicks &&
		b-t.samples[j].tick <= lifeGapTicks
}

// lifeFrom is from, or the tick after the first of the shot's life when that's later: an event's tick before has to
// be in the life too. A shot more than lifeGapTicks after the sample before it starts a life.
func (t *track) lifeFrom(tick, from int) int {
	t.buildLives()
	i := t.at(tick)
	if i >= 0 && tick-t.samples[i].tick > lifeGapTicks {
		return tick + 1
	}
	for i > 0 && t.samples[i].tick >= from && t.lives[i-1] == t.lives[i] {
		i--
	}
	if i >= 0 && t.samples[i].tick >= from {
		return t.samples[i].tick + 1
	}
	return from
}

func (t *track) buildLives() {
	if t.lives != nil {
		return
	}
	t.lives = make([]int32, len(t.samples))
	for i := 1; i < len(t.samples); i++ {
		t.lives[i] = t.lives[i-1]
		s, before := t.samples[i], t.samples[i-1]
		if s.newLife || s.tick-before.tick > lifeGapTicks || s.pawn != before.pawn {
			t.lives[i]++
		}
	}
}

// at is the index of the last sample at or before tick, -1 when there's none.
func (t *track) at(tick int) int {
	return sort.Search(len(t.samples), func(i int) bool { return t.samples[i].tick > tick }) - 1
}

func (t *track) contiguous(i int) bool {
	return i > 0 && i < len(t.samples) && t.samples[i].tick-t.samples[i-1].tick == 1
}

type verdict int

// The speed rule's verdicts: accurate under the threshold by more than the slack, moving over it by more than the
// slack, at limit within the slack (may or may not be inaccurate, the HUD's AT LIMIT).
const (
	verdictAccurate verdict = iota // on the ground, no movement term
	verdictMoving                  // on the ground, a movement term
	verdictInAir                   // airborne: inaccurate whatever the speed
	verdictAtLimit                 // speed rule only
	// A burst's first shot without a movement term that still carried a fresh penalty: a landing, a re-draw or a scope
	// change (Rule F, firebullets.go). Not accurate, like moving.
	verdictRecovering
)

func (v verdict) String() string {
	switch v {
	case verdictAccurate:
		return "accurate"
	case verdictMoving:
		return "moving"
	case verdictAtLimit:
		return "at_limit"
	case verdictRecovering:
		return "recovering"
	default:
		return "in_air"
	}
}

// overTheLine: the verdicts with a "too early" timing.
func (v verdict) overTheLine() bool {
	return v == verdictMoving || v == verdictInAir
}

// verdictFor is HudShotVerdictFor.
func verdictFor(speed, threshold float64, onGround bool) verdict {
	if !onGround {
		return verdictInAir
	}
	switch speedAccuracyFor(speed, threshold) {
	case speedAccurate:
		return verdictAccurate
	case speedAtLimit:
		return verdictAtLimit
	default:
		return verdictMoving
	}
}

// speedBand names where the speed sits relative to the weapon's max speed.
func speedBand(v verdict, speed, maxSpeed float64) string {
	switch {
	case v == verdictInAir:
		return "in_air"
	case v == verdictAccurate || v == verdictRecovering:
		return "under_line"
	case v == verdictAtLimit:
		return "at_limit"
	case maxSpeed <= 0:
		return ""
	case speed < walkSpeedFraction*maxSpeed:
		return "to_walk"
	case speed < fullInaccuracyFraction*maxSpeed:
		return "fast"
	default:
		return "full"
	}
}

const (
	unknownTicks = -1 // the timing can't be known (the track starts or stops first)
	keptMoving   = -2 // no stop within lateStop
)

// timing holds the tick counts the analysis uses, from durations at the demo's tick rate.
type timing struct {
	tickRate float64
	// Without the gun's data, shots less than this far apart form one burst (kHudFallbackBurstGapTicks, 250 ms).
	fallbackBurstGap int
	// A moving shot waits this long for the player to stop (kHudLateStopTicks, 0.5 s).
	lateStop int
	// Shots between the same two players further apart than this start a new duel (2 s).
	duelGap int
	// A hurt event counts for a shot up to this many ticks after it.
	hitWindow int
}

func newTiming(tickRate float64) timing {
	ticks := func(seconds float64) int { return int(math.Round(seconds * tickRate)) }
	return timing{tickRate: tickRate, fallbackBurstGap: ticks(0.25), lateStop: ticks(0.5), duelGap: ticks(2),
		hitWindow: 2}
}

func (t timing) ms(ticks int) float64 {
	return float64(ticks) * 1000 / t.tickRate
}

// candidate is an enemy alive when a shot was fired, as seen from the shooter.
type candidate struct {
	player int
	// Degrees between the shooter's view and the closer of the enemy's head and body.
	angle float64
	// Eye to eye, in units.
	distance float64
	// The enemy was spotted by the shooter (radar spotting, informational: see sample.spottedBy).
	spotted bool
}

// hurt is a player_hurt event from a gun.
type hurt struct {
	tick     int
	attacker int
	victim   int
	damage   int // health damage, including over-damage
	hitGroup int
	teammate bool // the victim was on the attacker's team
}

// death is a player_death event, from any weapon or the world.
type death struct {
	tick     int
	round    int
	killer   int // -1 for the world or an unknown player
	victim   int
	weapon   string
	headshot bool
}

type shot struct {
	tick          int
	round         int
	roundTime     float64 // seconds since the freeze time ended
	afterRoundEnd bool
	player        int
	slot          int // the shooter's controller entity index at the shot (spec_player)
	team          int
	weapon        *weaponSpeed
	weaponMode    int // m_weaponMode, 0 or 1; for the burst rule's cycle
	// The inaccuracy row of the mode the shot used (weaponSpeed.inaccuracyMode): the record's, else the limit's of the
	// tick before.
	modeIndex int
	scoped    bool
	// The scope state on the shot's tick differs from the tick before's (scoped): a bolt-action sniper drops out of its
	// scope as it fires. meta.json counts it for guns with a scoped speed.
	scopeFlip bool
	maxSpeed  float64 // the limit the shot is judged by: its record's mode's, else the tick before's
	threshold float64
	// The line the timing measures by: the tick before's, the gun as held before and after the shot (the HUD takes
	// each tick's own; an AWP that scopes in on the shot's tick reads unscoped before and after it).
	stretchThreshold float64
	ducking          bool // FL_DUCKING on the shot's tick
	walking          bool
	// m_fAccuracyPenalty of the weapon (shot recovery), as networked at the shot's tick, after the shot.
	accuracyPenalty float64
	// The same field on the tick before (P1), as the game's float, and the weapon's m_flRecoilIndex on the tick before.
	penaltyBefore    float32
	hasPenaltyBefore bool
	recoilBefore     float32
	hasRecoilBefore  bool
	// The shooter's eyes and view direction (a unit vector) at the shot's tick.
	eye  [3]float64
	view [3]float64

	// The game's record of the shot, and the shooter's state around it.
	fb gameRecord
	// On the ground on the tick before the shot (the latest state the demo has before it).
	groundBefore bool
	punch        punchState
	// The shooter died on the shot's tick. The track has no sample for it, and the dead pawn's flags (ground, stance)
	// are cleared on it, so the tick before's state stands in.
	diedThisTick bool

	// From findCandidates.
	candidates []candidate

	// From analyzeShot and judgeShot (Rule V).
	hasSample  bool
	speed      float64
	onGround   bool
	verdict    verdict
	source     verdictSource
	borderline bool // the line was crossed between the previous tick and this one
	// The game's movement term (Extra's, or worked out from the penalty), and the penalty the shot used.
	moveTerm       float64
	hasMoveTerm    bool
	penaltyUsed    float64
	hasPenaltyUsed bool
	// Accurate shot: ticks since the player got under the line. Moving or airborne shot: ticks until they did.
	ticksAccurateBefore int
	ticksUntilAccurate  int

	// From assignBursts.
	burst              int
	burstShot          int // 1 for a burst's first shot
	ticksSincePrevious int
	previous           *shot // the player's shot before, the one the recovery clock compared with

	// From freshPenalty (Rule F, in assignBursts): tested (an accurate burst's first shot), whether its penalty was
	// down to a tenth, and for a recovering one the cause and how many ticks before the shot it was.
	freshTested bool
	recovered   bool
	cause       freshCause
	causeTicks  int

	// From punchMark (Rule P).
	hasPunch    bool
	hitPunchDeg float64
	coneDeg     float64
	punched     bool
	// A punched shot's times after the hit (the hit punch's base time Rule P took), in ticks: the shot, when the offset
	// came within the cone (clean), and when the punch read 0 (gone).
	punchShotTicks  float64
	punchCleanTicks float64
	punchGoneTicks  float64

	// From matchHits.
	hits          []hurt
	hitDamage     int  // to enemies
	hitGroup      int  // of the hurt with the most damage, -1 without a hit
	kill          bool // killed an enemy
	headshot      bool
	target        int // -1: no enemy near the crosshair and no hit
	targetSpotted bool
	targetAngle   float64
	targetDist    float64

	// From buildDuels; -1 outside duels.
	duel int
}

// analyzeShot fills the shot's speed, verdict (judgeShot: the game's record where there is one, else the speed rule)
// and timing from the shooter's track. The timing judges each tick against the tick before's line (stretchThreshold):
// how long before the shot the player had been under it, or how long after it they got there. (The HUD uses each
// tick's weapon, which differs only around a weapon switch or scope.)
func analyzeShot(t *track, sh *shot, tm timing) {
	sh.ticksAccurateBefore, sh.ticksUntilAccurate = unknownTicks, unknownTicks
	i := t.at(sh.tick)
	// A player who fires and dies on the same tick has no sample for it: use the tick before.
	if i < 0 || sh.tick-t.samples[i].tick > 1 {
		sh.hasSample = false
		judgeShot(sh, tm)
		return
	}
	sh.hasSample = true
	s := t.samples[i]
	sh.speed, sh.onGround = s.speed, s.onGround
	sh.verdict = verdictFor(s.speed, sh.threshold, s.onGround)
	if t.contiguous(i) {
		sh.borderline = t.samples[i-1].accurateWith(sh.threshold) != (sh.verdict == verdictAccurate)
	}
	judgeShot(sh, tm)
	if sh.verdict == verdictAtLimit {
		return // no timing, as on the HUD: neither accurate nor not
	}

	if sh.verdict == verdictAccurate {
		j := i
		for t.contiguous(j) && t.samples[j-1].accurateWith(sh.stretchThreshold) {
			j--
		}
		// Stopped at a tick that wasn't accurate: known. At the start of the track or after a gap, the player might
		// have been accurate before it.
		if t.contiguous(j) {
			sh.ticksAccurateBefore = sh.tick - t.samples[j].tick
		}
		return
	}

	for j := i + 1; t.contiguous(j); j++ {
		elapsed := t.samples[j].tick - sh.tick
		if elapsed > tm.lateStop {
			sh.ticksUntilAccurate = keptMoving
			return
		}
		if t.samples[j].accurateWith(sh.stretchThreshold) {
			sh.ticksUntilAccurate = elapsed
			return
		}
	}
	// The player died, or the demo ended, before stopping or running out the wait.
}

// assignBursts numbers each player's shots into bursts, by the burst rule (recovery.go), the stance from the shooter's
// track, and applies Rule F to each (freshPenalty), which compares a burst's first shot with the clock's shot before.
// shots must be in tick order, judged by analyzeShot.
func assignBursts(shots []*shot, tracks []*track, tm timing) {
	last := map[int]*shot{}
	clocks := map[int]*recoveryClock{}
	burst := 0
	for _, sh := range shots {
		previous := last[sh.player]
		sh.ticksSincePrevious = -1
		if previous != nil {
			sh.ticksSincePrevious = sh.tick - previous.tick
		}
		clock := clocks[sh.player]
		if clock == nil {
			clock = &recoveryClock{}
			clocks[sh.player] = clock
		}
		t := tracks[sh.player]
		crouched := func(tick int) bool {
			i := t.at(tick)
			return i >= 0 && t.samples[i].tick == tick && t.samples[i].crouched
		}
		start := clock.shot(sh.tick, sh.weapon, sh.weaponMode, 1/tm.tickRate, tm.fallbackBurstGap, crouched)
		sh.previous = previous
		if previous == nil || start != burstContinues {
			burst++
			sh.burst, sh.burstShot = burst, 1
		} else {
			sh.burst, sh.burstShot = previous.burst, previous.burstShot+1
		}
		last[sh.player] = sh
		freshPenalty(sh, t)
	}
}

// hitStats counts how hurt events lined up with shots, for the report's diagnostics.
type hitStats struct {
	offsets   map[int]int // hurt tick minus shot tick
	unmatched int
}

// matchHits gives each gun hurt event to the attacker's nearest shot on its tick or up to hitWindow ticks before,
// else one tick after, marks the shots that killed and names each shot's target (pickTargets). shots must be in tick
// order, with their candidates (findCandidates).
func matchHits(shots []*shot, hurts []hurt, deaths []death, tm timing) hitStats {
	stats := hitStats{offsets: map[int]int{}}
	byPlayer := map[int][]*shot{}
	for _, sh := range shots {
		sh.hitGroup = -1
		sh.hits = sh.hits[:0]
		byPlayer[sh.player] = append(byPlayer[sh.player], sh)
	}

	for _, h := range hurts {
		own := byPlayer[h.attacker]
		i := sort.Search(len(own), func(i int) bool { return own[i].tick > h.tick }) - 1
		var best *shot
		if i >= 0 && h.tick-own[i].tick <= tm.hitWindow {
			best = own[i]
		} else if i+1 < len(own) && own[i+1].tick-h.tick <= 1 {
			best = own[i+1]
		}
		if best == nil {
			stats.unmatched++
			continue
		}
		stats.offsets[h.tick-best.tick]++
		best.hits = append(best.hits, h)
	}

	type killKey struct{ tick, killer, victim int }
	kills := map[killKey]death{}
	for _, d := range deaths {
		if d.killer >= 0 {
			kills[killKey{d.tick, d.killer, d.victim}] = d
		}
	}

	for _, sh := range shots {
		most := -1
		for _, h := range sh.hits {
			if h.teammate || h.victim == sh.player {
				continue
			}
			sh.hitDamage += h.damage
			if h.damage > most {
				most, sh.hitGroup = h.damage, h.hitGroup
			}
			if d, ok := kills[killKey{h.tick, sh.player, h.victim}]; ok {
				sh.kill = true
				sh.headshot = sh.headshot || d.headshot
			}
		}
	}
	pickTargets(shots)
	return stats
}

// targetTolerance is how far from the crosshair, in degrees, an enemy can be and still count as the shot's target:
// 5 degrees, or the angle a body's width takes up at close range.
func targetTolerance(distance float64) float64 {
	return math.Max(5, math.Atan2(40, distance)*180/math.Pi)
}

// angleTo is the angle in degrees between the unit vector view and the direction from eye to point.
func angleTo(eye, view, point [3]float64) (angle, distance float64) {
	d := [3]float64{point[0] - eye[0], point[1] - eye[1], point[2] - eye[2]}
	distance = math.Sqrt(d[0]*d[0] + d[1]*d[1] + d[2]*d[2])
	if distance == 0 {
		return 0, 0
	}
	cos := (d[0]*view[0] + d[1]*view[1] + d[2]*view[2]) / distance
	return math.Acos(math.Max(-1, math.Min(1, cos))) * 180 / math.Pi, distance
}

// viewVector turns eye angles in degrees (pitch positive looking down, as Source has it) into a unit vector.
func viewVector(pitch, yaw float64) [3]float64 {
	if pitch > 180 {
		pitch -= 360
	}
	p, y := pitch*math.Pi/180, yaw*math.Pi/180
	return [3]float64{math.Cos(p) * math.Cos(y), math.Cos(p) * math.Sin(y), -math.Sin(p)}
}

// findCandidates lists the enemies alive at the shot, from each one's sample at the shot's tick, or the tick before
// for one the shot killed.
func findCandidates(sh *shot, tracks []*track) {
	sh.candidates = sh.candidates[:0]
	for y, t := range tracks {
		if y == sh.player {
			continue
		}
		i := t.at(sh.tick)
		if i < 0 || sh.tick-t.samples[i].tick > 1 || t.samples[i].team == sh.team {
			continue
		}
		s := t.samples[i]
		spotted := false
		if sh.player < 64 {
			bit := uint64(1) << uint(sh.player)
			spotted = s.spottedBy&bit != 0 || (t.contiguous(i) && t.samples[i-1].spottedBy&bit != 0)
		}
		angle, distance := aimAt(sh.eye, sh.view, s)
		sh.candidates = append(sh.candidates, candidate{player: y, angle: angle, distance: distance, spotted: spotted})
	}
}

// pickTargets names whom each shot was aimed at: the enemy it hit (the one with most damage), else the enemy closest
// to the crosshair within targetTolerance. There's no line-of-sight test (the demo has no map geometry), so a shot at
// a wall with an enemy behind it counts as aimed at them; buildDuels keeps only pairs that hurt each other.
func pickTargets(shots []*shot) {
	for _, sh := range shots {
		sh.target, sh.targetSpotted, sh.targetAngle, sh.targetDist = -1, false, 0, 0
		victim, most := -1, -1
		for _, h := range sh.hits {
			if !h.teammate && h.victim != sh.player && h.damage > most {
				victim, most = h.victim, h.damage
			}
		}
		if victim >= 0 {
			sh.target = victim
			for _, c := range sh.candidates {
				if c.player == victim {
					sh.targetSpotted, sh.targetAngle, sh.targetDist = c.spotted, c.angle, c.distance
				}
			}
			continue
		}

		best := -1
		for k, c := range sh.candidates {
			if c.angle <= targetTolerance(c.distance) && (best < 0 || c.angle < sh.candidates[best].angle) {
				best = k
			}
		}
		if best >= 0 {
			c := sh.candidates[best]
			sh.target, sh.targetSpotted, sh.targetAngle, sh.targetDist = c.player, c.spotted, c.angle, c.distance
		}
	}
}

type duel struct {
	id    int
	round int
	// a fired first; b fired later, on the same tick (sameTick) or not at all.
	a, b     int
	sameTick bool
	shots    []*shot
	start    int
	end      int
	last     int // the last shot's tick
	// kill, other_death (one of them died to someone or something else), round_end or timeout.
	ended  string
	winner int // a, b or -1
	kill   *death
}

// firstShot is the player's first shot in the duel, nil when they didn't fire.
func (d *duel) firstShot(player int) *shot {
	for _, sh := range d.shots {
		if sh.player == player {
			return sh
		}
	}
	return nil
}

// hurtOn is the shot's first hurt event on the enemy other, and whether there is one.
func (sh *shot) hurtOn(other int) (hurt, bool) {
	for _, h := range sh.hits {
		if h.victim == other && !h.teammate {
			return h, true
		}
	}
	return hurt{}, false
}

func (sh *shot) hurtOther(other int) bool {
	_, ok := sh.hurtOn(other)
	return ok
}

// buildDuels groups the shots between two enemies into duels: from the first shot either fires at the other to a
// kill between them, a death of one of them, or duelGap without a shot. Only duels where one hurt or killed the other
// are kept, which leaves out spam at a smoke and shots at walls with someone behind. shots and deaths must be in tick
// order. roundEnds maps a round to the tick it ended on.
func buildDuels(shots []*shot, deaths []death, roundEnds map[int]int, tm timing) []*duel {
	all := groupDuels(shots, deaths, roundEnds, tm)
	var kept []*duel
	for _, d := range all {
		damaged := d.kill != nil
		for _, sh := range d.shots {
			damaged = damaged || sh.hurtOther(sh.target)
		}
		if !damaged {
			for _, sh := range d.shots {
				sh.duel = -1
			}
			continue
		}
		d.id = len(kept) + 1
		for _, sh := range d.shots {
			sh.duel = d.id
		}
		kept = append(kept, d)
	}
	return kept
}

func groupDuels(shots []*shot, deaths []death, roundEnds map[int]int, tm timing) []*duel {
	type pair struct{ low, high int }
	key := func(x, y int) pair {
		if x < y {
			return pair{x, y}
		}
		return pair{y, x}
	}

	var duels []*duel
	open := map[pair]*duel{}
	finish := func(d *duel) {
		if d.ended == "" {
			if end, ok := roundEnds[d.round]; ok && end >= d.last && end-d.last <= tm.duelGap {
				d.ended = "round_end"
			} else {
				d.ended = "timeout"
			}
			d.end = d.last
		}
		delete(open, key(d.a, d.b))
	}

	si, di := 0, 0
	for si < len(shots) || di < len(deaths) {
		// On the same tick the shot comes first: it's what killed.
		if si < len(shots) && (di >= len(deaths) || shots[si].tick <= deaths[di].tick) {
			sh := shots[si]
			si++
			sh.duel = -1
			if sh.target < 0 {
				continue
			}
			k := key(sh.player, sh.target)
			d := open[k]
			if d != nil && (d.round != sh.round || sh.tick-d.last > tm.duelGap) {
				finish(d)
				d = nil
			}
			if d == nil {
				d = &duel{id: len(duels) + 1, round: sh.round, a: sh.player, b: sh.target, start: sh.tick, winner: -1}
				duels = append(duels, d)
				open[k] = d
			}
			d.shots = append(d.shots, sh)
			d.last = sh.tick
			sh.duel = d.id
			continue
		}

		dd := deaths[di]
		di++
		// Sorted, so which duel closes first doesn't depend on map order.
		var involved []*duel
		for k, d := range open {
			if k.low == dd.victim || k.high == dd.victim {
				involved = append(involved, d)
			}
		}
		sort.Slice(involved, func(i, j int) bool { return involved[i].id < involved[j].id })
		for _, d := range involved {
			other := d.a
			if other == dd.victim {
				other = d.b
			}
			switch {
			case d.round != dd.round || dd.tick-d.last > tm.duelGap:
				finish(d)
			case dd.killer == other:
				d.ended, d.winner, d.end = "kill", other, dd.tick
				kill := dd
				d.kill = &kill
				finish(d)
			default:
				d.ended, d.end = "other_death", dd.tick
				finish(d)
			}
		}
	}
	remaining := make([]*duel, 0, len(open))
	for _, d := range open {
		remaining = append(remaining, d)
	}
	for _, d := range remaining {
		finish(d)
	}

	for _, d := range duels {
		firstA, firstB := d.firstShot(d.a), d.firstShot(d.b)
		if firstB != nil && (firstA == nil || firstB.tick < firstA.tick) {
			d.a, d.b = d.b, d.a
			firstA, firstB = firstB, firstA
		}
		d.sameTick = firstB != nil && firstB.tick == firstA.tick
	}
	return duels
}

// onTargetTolerance is how close to the crosshair, in degrees, the target has to be to count as on it: 2 degrees, or
// the angle a head and shoulders take up at close range.
func onTargetTolerance(distance float64) float64 {
	return math.Max(2, math.Atan2(16, distance)*180/math.Pi)
}

// onTargetTicks is how long, up to limit ticks, the target had been on the shooter's crosshair (onTargetTolerance)
// without a break before the shot at tick: tick by tick from both players' samples. It can't tell a wall from open
// view, so holding an angle on someone walking up behind cover counts too. 0 when the target wasn't on the crosshair
// the tick before the shot (a flick); -1 when the samples for that tick are missing.
func onTargetTicks(shooter, target *track, tick, limit int) int {
	for ticks := 0; ticks < limit; ticks++ {
		at := tick - 1 - ticks
		i, j := shooter.at(at), target.at(at)
		if i < 0 || j < 0 || shooter.samples[i].tick != at || target.samples[j].tick != at {
			if ticks == 0 {
				return -1
			}
			return ticks
		}
		s := shooter.samples[i]
		angle, distance := aimAt(s.eyes(), s.view(), target.samples[j])
		if angle > onTargetTolerance(distance) {
			return ticks
		}
	}
	return limit
}
