package main

import (
	"math"
	"sort"
)

type result struct {
	data  *demoData
	tm    timing
	duels []*duel
	hits  hitStats
}

func analyze(data *demoData) *result {
	tm := newTiming(data.tickRate)
	data.snapshot = snapshotTicks(data.tracks)
	for _, t := range data.tracks {
		t.snapshot = data.snapshot
	}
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

type sample struct {
	tick       int
	speed      float64
	onGround   bool
	crouched   bool
	team       int
	spottedBy  uint64
	eye        [3]float32
	feetZ      float32
	pitch, yaw float32
	item       int
	mode       int8
	penalty    float32
	hasPenalty bool
	pawn       int32
	newLife    bool
}

func (s sample) view() [3]float64 {
	return viewVector(float64(s.pitch), float64(s.yaw))
}

func (s sample) eyes() [3]float64 {
	return [3]float64{float64(s.eye[0]), float64(s.eye[1]), float64(s.eye[2])}
}

func aimAt(eye, view [3]float64, target sample) (angle, distance float64) {
	head := target.eyes()
	body := [3]float64{head[0], head[1], (head[2] + float64(target.feetZ)) / 2}
	angleHead, distance := angleTo(eye, view, head)
	angleBody, _ := angleTo(eye, view, body)
	return math.Min(angleHead, angleBody), distance
}

func (s sample) accurateWith(threshold float64) bool {
	return s.onGround && speedAccuracyFor(s.speed, threshold) == speedAccurate
}

type track struct {
	steamID  uint64
	name     string
	slot     int
	samples  []sample
	lives    []int32
	snapshot int // the demo's ticks between samples; 0 means 1
}

// snapshotTicks is the commonest step between a player's samples: 1, or 2 where GOTV recorded every other tick.
func snapshotTicks(tracks []*track) int {
	var steps [9]int
	for _, t := range tracks {
		for i := 1; i < len(t.samples); i++ {
			if d := t.samples[i].tick - t.samples[i-1].tick; d >= 1 && d < len(steps) {
				steps[d]++
			}
		}
	}
	best := 1
	for d := range steps {
		if steps[d] > steps[best] {
			best = d
		}
	}
	return best
}

func (t *track) step() int {
	return max(t.snapshot, 1)
}

// kHudMaxTickJump in the HUD.
const lifeGapTicks = 32

func (t *track) sameLife(a, b int) bool {
	t.buildLives()
	i, j := t.at(a), t.at(b)
	return i >= 0 && j >= 0 && t.lives[i] == t.lives[j] && a-t.samples[i].tick <= lifeGapTicks &&
		b-t.samples[j].tick <= lifeGapTicks
}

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

func (t *track) at(tick int) int {
	return sort.Search(len(t.samples), func(i int) bool { return t.samples[i].tick > tick }) - 1
}

func (t *track) contiguous(i int) bool {
	if i <= 0 || i >= len(t.samples) {
		return false
	}
	d := t.samples[i].tick - t.samples[i-1].tick
	return d >= 1 && d <= t.step()
}

type verdict int

const (
	verdictAccurate verdict = iota
	verdictMoving
	verdictInAir
	verdictAtLimit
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

func (v verdict) overTheLine() bool {
	return v == verdictMoving || v == verdictInAir
}

// HudShotVerdictFor.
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
	unknownTicks = -1
	keptMoving   = -2
)

type timing struct {
	tickRate float64
	// kHudFallbackBurstGapTicks
	fallbackBurstGap int
	// kHudLateStopTicks
	lateStop         int
	duelGap          int
	hitWindow        int
	freshEventWindow int
}

func newTiming(tickRate float64) timing {
	ticks := func(seconds float64) int { return int(math.Round(seconds * tickRate)) }
	return timing{tickRate: tickRate, fallbackBurstGap: ticks(0.25), lateStop: ticks(0.5), duelGap: ticks(2),
		hitWindow: 2, freshEventWindow: ticks(freshEventWindowTicks / 64.0)}
}

func (t timing) ms(ticks int) float64 {
	return float64(ticks) * 1000 / t.tickRate
}

type candidate struct {
	player   int
	angle    float64
	distance float64
	spotted  bool
}

type hurt struct {
	tick     int
	attacker int
	victim   int
	damage   int
	hitGroup int
	teammate bool
}

type death struct {
	tick     int
	round    int
	killer   int
	victim   int
	weapon   string
	headshot bool
}

type shot struct {
	tick             int
	round            int
	roundTicks       int
	afterRoundEnd    bool
	player           int
	slot             int
	team             int
	weapon           *weaponSpeed
	weaponMode       int
	modeIndex        int
	scoped           bool
	scopeFlip        bool
	maxSpeed         float64
	threshold        float64
	timingThreshold  float64
	ducking          bool
	walking          bool
	accuracyPenalty  float64
	penaltyBefore    float32
	hasPenaltyBefore bool
	recoilBefore     float32
	hasRecoilBefore  bool
	eye              [3]float64
	view             [3]float64

	fb           gameRecord
	groundBefore bool
	punch        punchState
	diedThisTick bool

	candidates []candidate

	hasSample           bool
	speed               float64
	onGround            bool
	verdict             verdict
	source              verdictSource
	borderline          bool
	moveTerm            float64
	hasMoveTerm         bool
	penaltyUsed         float64
	hasPenaltyUsed      bool
	ticksAccurateBefore int
	ticksUntilAccurate  int

	burst              int
	burstShot          int
	ticksSincePrevious int
	previous           *shot

	freshTested bool
	recovered   bool
	cause       freshCause
	causeTicks  int

	hasPunch        bool
	hitPunchDeg     float64
	coneDeg         float64
	punched         bool
	punchShotTicks  float64
	punchCleanTicks float64
	punchGoneTicks  float64

	hits          []hurt
	hitDamage     int
	hitGroup      int
	kill          bool
	headshot      bool
	target        int
	targetSpotted bool
	targetAngle   float64
	targetDist    float64

	duel int
}

func analyzeShot(t *track, sh *shot, tm timing) {
	sh.ticksAccurateBefore, sh.ticksUntilAccurate = unknownTicks, unknownTicks
	i := t.at(sh.tick)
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
		return
	}

	if sh.verdict == verdictAccurate {
		j := i
		for t.contiguous(j) && t.samples[j-1].accurateWith(sh.timingThreshold) {
			j--
		}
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
		if t.samples[j].accurateWith(sh.timingThreshold) {
			sh.ticksUntilAccurate = elapsed
			return
		}
	}
}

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
		freshPenalty(sh, t, tm)
	}
}

type hitStats struct {
	offsets   map[int]int
	unmatched int
}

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

func targetTolerance(distance float64) float64 {
	return math.Max(5, math.Atan2(40, distance)*180/math.Pi)
}

func angleTo(eye, view, point [3]float64) (angle, distance float64) {
	d := [3]float64{point[0] - eye[0], point[1] - eye[1], point[2] - eye[2]}
	distance = math.Sqrt(d[0]*d[0] + d[1]*d[1] + d[2]*d[2])
	if distance == 0 {
		return 0, 0
	}
	cos := (d[0]*view[0] + d[1]*view[1] + d[2]*view[2]) / distance
	return math.Acos(math.Max(-1, math.Min(1, cos))) * 180 / math.Pi, distance
}

// Source's pitch is positive looking down.
func viewVector(pitch, yaw float64) [3]float64 {
	if pitch > 180 {
		pitch -= 360
	}
	p, y := pitch*math.Pi/180, yaw*math.Pi/180
	return [3]float64{math.Cos(p) * math.Cos(y), math.Cos(p) * math.Sin(y), -math.Sin(p)}
}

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
	id       int
	round    int
	a, b     int
	sameTick bool
	shots    []*shot
	start    int
	end      int
	last     int
	ended    string
	winner   int
	kill     *death
}

func (d *duel) firstShot(player int) *shot {
	for _, sh := range d.shots {
		if sh.player == player {
			return sh
		}
	}
	return nil
}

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
		// Go's map order is random.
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

func onTargetTolerance(distance float64) float64 {
	return math.Max(2, math.Atan2(16, distance)*180/math.Pi)
}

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
