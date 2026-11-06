// Command shotreport reads CS2 demos and writes, for each, every gun shot with the shooter's speed against the
// weapon's accuracy line, and the duels those shots form. tools/shot_report.py combines the tables of many demos into
// the summaries and charts.
//
//	go run . -out reports\faceit faceit1.dem faceit2.dem
//
// For each demo it writes <name>.shots.csv, <name>.duels.csv, <name>.players.csv and <name>.meta.json, where <name>
// is the demo's file name without .dem. The shots are the game's own records (FireBullets) and the verdicts follow
// the HUD's rules (firebullets.go): in_air when airborne, else moving when the game's movement term is there and
// accurate when not; a burst's first shot still carrying a fresh landing, re-draw or scope penalty is recovering.
// Without a record (a landing tick without the matchmaking demos' Extra, or a demo without records) the speed rule
// judges: accurate more than 0.05 u/s under 34% of the weapon's max speed, at_limit within 0.05 u/s of it, moving above.
// docs/shot-report.md describes every column.
package main

import (
	"encoding/csv"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
	"sync"
)

// formatVersion changes whenever a column or a rule changes, so tools/shot_report.py knows to rebuild old tables.
const formatVersion = 6

func main() {
	outDir := flag.String("out", "", "folder for the tables")
	jobs := flag.Int("jobs", 2, "demos read at once (each takes a few hundred MB)")
	flag.Parse()
	if *outDir == "" || flag.NArg() == 0 {
		fmt.Fprintln(os.Stderr, "usage: shotreport -out DIR [-jobs N] demo.dem...")
		flag.PrintDefaults()
		os.Exit(2)
	}
	if err := os.MkdirAll(*outDir, 0o755); err != nil {
		fmt.Fprintln(os.Stderr, "shotreport:", err)
		os.Exit(1)
	}

	names := map[string]string{}
	for _, path := range flag.Args() {
		name := demoName(path)
		if other, ok := names[name]; ok {
			fmt.Fprintf(os.Stderr, "shotreport: %s and %s would write the same tables (%s); rename one\n", other, path, name)
			os.Exit(2)
		}
		names[name] = path
	}

	paths := flag.Args()
	errs := make([]error, len(paths))
	lines := make([]string, len(paths))
	work := make(chan int)
	var wg sync.WaitGroup
	for range max(1, *jobs) {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for i := range work {
				lines[i], errs[i] = process(paths[i], *outDir)
			}
		}()
	}
	for i := range paths {
		work <- i
	}
	close(work)
	wg.Wait()

	failed := false
	for i := range paths {
		if errs[i] != nil {
			fmt.Fprintln(os.Stderr, "shotreport:", errs[i])
			failed = true
			continue
		}
		fmt.Println(lines[i])
	}
	if failed {
		os.Exit(1)
	}
}

func demoName(path string) string {
	return strings.TrimSuffix(filepath.Base(path), filepath.Ext(path))
}

// result is one demo, analysed.
type result struct {
	data  *demoData
	tm    timing
	duels []*duel
	hits  hitStats
}

func analyze(data *demoData) *result {
	tm := newTiming(data.tickRate)
	shots := data.shots
	sort.SliceStable(shots, func(i, j int) bool { return shots[i].tick < shots[j].tick })
	sort.SliceStable(data.deaths, func(i, j int) bool { return data.deaths[i].tick < data.deaths[j].tick })
	for _, sh := range shots {
		analyzeShot(data.tracks[sh.player], sh, tm)
		findCandidates(sh, data.tracks)
	}
	assignBursts(shots, data.tracks, tm)
	for _, sh := range shots {
		freshPenalty(sh, data.tracks[sh.player])
		punchMark(sh)
	}
	hits := matchHits(shots, data.hurts, data.deaths, tm)
	pickTargets(shots)
	duels := buildDuels(shots, data.deaths, data.roundEnds, tm)
	return &result{data: data, tm: tm, duels: duels, hits: hits}
}

func process(path, outDir string) (string, error) {
	data, err := collect(path)
	if err != nil {
		return "", err
	}
	r := analyze(data)
	base := filepath.Join(outDir, demoName(path))
	if err := errors.Join(
		writeShots(base+".shots.csv", r),
		writeDuels(base+".duels.csv", r),
		writePlayers(base+".players.csv", r),
		writeMeta(base+".meta.json", r),
	); err != nil {
		return "", err
	}
	return fmt.Sprintf("%s: %s, %d rounds, %d shots, %d duels", path, data.mapName, data.rounds, len(data.shots),
		len(r.duels)), nil
}

func writeCSV(path string, header []string, rows [][]string) error {
	file, err := os.Create(path)
	if err != nil {
		return err
	}
	w := csv.NewWriter(file)
	if err := w.Write(header); err != nil {
		file.Close()
		return err
	}
	if err := w.WriteAll(rows); err != nil {
		file.Close()
		return err
	}
	return file.Close()
}

func num(v float64, decimals int) string {
	return strconv.FormatFloat(v, 'f', decimals, 64)
}

func flag01(b bool) string {
	if b {
		return "1"
	}
	return "0"
}

// msText is a tick count in milliseconds, empty when unknown.
func msText(tm timing, ticks int) string {
	if ticks < 0 {
		return ""
	}
	return num(tm.ms(ticks), 1)
}

const metersPerUnit = 0.0254 // the usual convention: one unit is an inch

var hitGroups = map[int]string{
	0: "generic", 1: "head", 2: "chest", 3: "stomach", 4: "left_arm", 5: "right_arm", 6: "left_leg",
	7: "right_leg", 8: "neck", 10: "gear",
}

var shotHeader = []string{
	"demo", "map", "round", "tick", "round_time_s", "after_round_end",
	"steamid", "name", "slot", "team", "weapon", "category", "scoped",
	"max_speed", "threshold", "speed", "speed_ratio", "band", "on_ground", "ducking", "walking",
	"verdict", "borderline", "ms_stopped_before", "ms_too_early", "kept_moving",
	"burst", "burst_shot", "ms_since_previous_shot", "accuracy_penalty",
	"target_steamid", "target_name", "target_spotted", "target_angle_deg", "target_distance_units", "target_distance_m",
	"hit", "hit_steamid", "damage", "hitgroup", "kill", "headshot", "duel",
	"verdict_source", "game_inaccuracy", "game_spread", "game_extra", "game_move_term", "penalty_before", "penalty_used",
	"recovered", "cause", "ms_since_cause", "hit_punch_deg", "cone_deg", "punched", "died",
	"punch_shot_ms", "punch_too_early_ms", "punch_gone_ms",
}

// float32Text is a float32 exactly (its shortest decimal).
func float32Text(v float32) string {
	return strconv.FormatFloat(float64(v), 'g', -1, 32)
}

// gameColumns are the shot's verdict_source ... died columns: the game's record and the rules that read it.
func gameColumns(r *result, sh *shot) []string {
	inaccuracy, spread, extra, term, before, used := "", "", "", "", "", ""
	if sh.fb.has {
		inaccuracy, spread, extra = float32Text(sh.fb.inaccuracy), float32Text(sh.fb.spread), flag01(sh.fb.hasExtra)
	}
	if sh.hasMoveTerm {
		term = strconv.FormatFloat(sh.moveTerm, 'g', 9, 64)
	}
	if sh.hasPenaltyBefore {
		before = float32Text(sh.penaltyBefore)
	}
	if sh.hasPenaltyUsed {
		used = strconv.FormatFloat(sh.penaltyUsed, 'g', 9, 64)
	}
	recovered, cause, since := "", "", ""
	if sh.freshTested {
		recovered = flag01(sh.recovered)
	}
	if sh.verdict == verdictRecovering {
		cause, since = sh.cause.String(), msText(r.tm, sh.causeTicks)
	}
	offset, cone, punched := "", "", ""
	if sh.hasPunch {
		offset, cone, punched = num(sh.hitPunchDeg, 4), num(sh.coneDeg, 4), flag01(sh.punched)
	}
	source := ""
	if sh.hasSample {
		source = sh.source.String()
	}
	// A punched shot's times after the hit, in ms of the punch model's 64-tick clock (whatever the demo's tick rate).
	shotMs, earlyMs, goneMs := "", "", ""
	if sh.punched {
		shotMs = num(sh.punchShotTicks*punchTickMs, 2)
		earlyMs = num((sh.punchCleanTicks-sh.punchShotTicks)*punchTickMs, 2)
		goneMs = num(sh.punchGoneTicks*punchTickMs, 2)
	}
	return []string{source, inaccuracy, spread, extra, term, before, used, recovered, cause, since, offset, cone,
		punched, flag01(sh.diedThisTick), shotMs, earlyMs, goneMs}
}

func teamName(team int) string {
	switch team {
	case 2:
		return "T"
	case 3:
		return "CT"
	default:
		return strconv.Itoa(team)
	}
}

func writeShots(path string, r *result) error {
	d := r.data
	name := demoName(d.path)
	rows := make([][]string, 0, len(d.shots))
	for _, sh := range d.shots {
		t := d.tracks[sh.player]
		verdictText, band, ratio, speed, onGround := "", "", "", "", ""
		if sh.hasSample {
			verdictText = sh.verdict.String()
			band = speedBand(sh.verdict, sh.speed, sh.maxSpeed)
			speed = num(sh.speed, 2)
			onGround = flag01(sh.onGround)
			if sh.maxSpeed > 0 {
				ratio = num(sh.speed/sh.maxSpeed, 4)
			}
		}
		stoppedBefore, tooEarly, kept := "", "", ""
		if sh.hasSample {
			if sh.verdict == verdictAccurate || sh.verdict == verdictRecovering {
				stoppedBefore = msText(r.tm, sh.ticksAccurateBefore)
			} else if sh.verdict.overTheLine() {
				tooEarly = msText(r.tm, sh.ticksUntilAccurate)
				kept = flag01(sh.ticksUntilAccurate == keptMoving)
			}
		}
		since := msText(r.tm, sh.ticksSincePrevious)

		targetID, targetName, visible, angle, distUnits, distM := "", "", "", "", "", ""
		if sh.target >= 0 {
			tt := d.tracks[sh.target]
			targetID, targetName, visible = strconv.FormatUint(tt.steamID, 10), tt.name, flag01(sh.targetSpotted)
			if sh.targetDist > 0 {
				angle = num(sh.targetAngle, 2)
				distUnits, distM = num(sh.targetDist, 0), num(sh.targetDist*metersPerUnit, 1)
			}
		}
		hitID, hitGroup := "", ""
		hit := sh.hitDamage > 0
		if hit {
			hitGroup = hitGroups[sh.hitGroup]
			if sh.target >= 0 {
				hitID = targetID
			}
		}
		duelText := ""
		if sh.duel > 0 {
			duelText = strconv.Itoa(sh.duel)
		}

		row := []string{
			name, d.mapName, strconv.Itoa(sh.round), strconv.Itoa(sh.tick), num(sh.roundTime/r.tm.tickRate, 2),
			flag01(sh.afterRoundEnd),
			strconv.FormatUint(t.steamID, 10), t.name, strconv.Itoa(sh.slot), teamName(sh.team), sh.weapon.className,
			sh.weapon.category.String(), flag01(sh.scoped),
			num(sh.maxSpeed, 1), num(sh.threshold, 2), speed, ratio, band, onGround, flag01(sh.ducking),
			flag01(sh.walking),
			verdictText, flag01(sh.borderline), stoppedBefore, tooEarly, kept,
			strconv.Itoa(sh.burst), strconv.Itoa(sh.burstShot), since, num(sh.accuracyPenalty, 5),
			targetID, targetName, visible, angle, distUnits, distM,
			flag01(hit), hitID, strconv.Itoa(sh.hitDamage), hitGroup, flag01(sh.kill), flag01(sh.headshot), duelText,
		}
		rows = append(rows, append(row, gameColumns(r, sh)...))
	}
	return writeCSV(path, shotHeader, rows)
}

var duelSide = []string{
	"steamid", "name", "slot", "first_shot_tick", "first_weapon", "first_category", "first_verdict", "first_borderline",
	"first_band", "first_speed_ratio", "first_ms_too_early", "first_kept_moving", "first_hit", "on_target_ms",
	"response_ms", "shots", "hits", "damage", "first_verdict_source", "first_punched",
}

func duelHeader() []string {
	header := []string{"demo", "map", "round", "duel", "start_tick", "end_tick", "duration_ms", "same_tick"}
	for _, side := range []string{"a_", "b_"} {
		for _, column := range duelSide {
			header = append(header, side+column)
		}
	}
	return append(header, "winner", "ended", "kill_weapon", "kill_headshot", "distance_m")
}

// sideColumns are one player's duelSide columns: their first shot at the other and their totals.
func sideColumns(r *result, d *duel, player, other int) []string {
	t := r.data.tracks[player]
	first := d.firstShot(player)
	shots, hits, damage := 0, 0, 0
	for _, sh := range d.shots {
		if sh.player != player {
			continue
		}
		shots++
		for _, h := range sh.hits {
			if h.victim == other && !h.teammate {
				hits++
				damage += h.damage
				break
			}
		}
	}
	firstTick, weapon, category, verdictText, borderline, band, ratio, tooEarly, kept, firstHit, onTarget, response :=
		"", "", "", "", "", "", "", "", "", "", "", ""
	source, punched := "", ""
	if first != nil {
		firstTick = strconv.Itoa(first.tick)
		weapon, category = first.weapon.className, first.weapon.category.String()
		firstHit = flag01(first.hurtOther(other))
		onTarget = msText(r.tm, onTargetTicks(r.data.tracks[player], r.data.tracks[other], first.tick, onTargetLimit(r.tm)))
		if player == d.b {
			response = msText(r.tm, first.tick-d.firstShot(d.a).tick)
		}
		if first.hasSample {
			verdictText, borderline = first.verdict.String(), flag01(first.borderline)
			source = first.source.String()
			band = speedBand(first.verdict, first.speed, first.maxSpeed)
			if first.maxSpeed > 0 {
				ratio = num(first.speed/first.maxSpeed, 4)
			}
			if first.verdict.overTheLine() {
				tooEarly = msText(r.tm, first.ticksUntilAccurate)
				kept = flag01(first.ticksUntilAccurate == keptMoving)
			}
		}
		if first.hasPunch {
			punched = flag01(first.punched)
		}
	}
	slot := t.slot
	if first != nil && first.slot > 0 {
		slot = first.slot
	}
	return []string{
		strconv.FormatUint(t.steamID, 10), t.name, strconv.Itoa(slot),
		firstTick, weapon, category, verdictText, borderline, band, ratio, tooEarly, kept, firstHit, onTarget, response,
		strconv.Itoa(shots), strconv.Itoa(hits), strconv.Itoa(damage), source, punched,
	}
}

// onTargetLimit caps the on-target time at 3 s: past that the player was holding an angle.
func onTargetLimit(tm timing) int {
	return int(3 * tm.tickRate)
}

func writeDuels(path string, r *result) error {
	d := r.data
	name := demoName(d.path)
	rows := make([][]string, 0, len(r.duels))
	for _, du := range r.duels {
		row := []string{
			name, d.mapName, strconv.Itoa(du.round), strconv.Itoa(du.id), strconv.Itoa(du.start), strconv.Itoa(du.end),
			num(r.tm.ms(du.end-du.start), 1), flag01(du.sameTick),
		}
		row = append(row, sideColumns(r, du, du.a, du.b)...)
		row = append(row, sideColumns(r, du, du.b, du.a)...)
		winner := ""
		switch du.winner {
		case du.a:
			winner = "a"
		case du.b:
			winner = "b"
		}
		killWeapon, killHeadshot := "", ""
		if du.kill != nil {
			killWeapon, killHeadshot = du.kill.weapon, flag01(du.kill.headshot)
		}
		distance := ""
		if first := du.firstShot(du.a); first != nil && first.target == du.b && first.targetDist > 0 {
			distance = num(first.targetDist*metersPerUnit, 1)
		}
		rows = append(rows, append(row, winner, du.ended, killWeapon, killHeadshot, distance))
	}
	return writeCSV(path, duelHeader(), rows)
}

func writePlayers(path string, r *result) error {
	d := r.data
	name := demoName(d.path)
	kills, deaths, shots, hits := map[int]int{}, map[int]int{}, map[int]int{}, map[int]int{}
	for _, dd := range d.deaths {
		deaths[dd.victim]++
		if dd.killer >= 0 && dd.killer != dd.victim {
			kills[dd.killer]++
		}
	}
	for _, sh := range d.shots {
		shots[sh.player]++
		if sh.hitDamage > 0 {
			hits[sh.player]++
		}
	}
	var rows [][]string
	for i, t := range d.tracks {
		team := ""
		if len(t.samples) > 0 {
			team = teamName(t.samples[len(t.samples)-1].team)
		}
		rows = append(rows, []string{
			name, strconv.FormatUint(t.steamID, 10), t.name, team, strconv.Itoa(t.slot), strconv.Itoa(len(t.samples)),
			strconv.Itoa(kills[i]), strconv.Itoa(deaths[i]), strconv.Itoa(shots[i]), strconv.Itoa(hits[i]),
		})
	}
	return writeCSV(path, []string{"demo", "steamid", "name", "last_team", "slot", "ticks_alive", "kills", "deaths",
		"shots", "shots_hit"}, rows)
}

func writeMeta(path string, r *result) error {
	d := r.data
	borderline, noSample, targeted, spottedHits, hitShots := 0, 0, 0, 0, 0
	for _, sh := range d.shots {
		if sh.borderline {
			borderline++
		}
		if !sh.hasSample {
			noSample++
		}
		if sh.target >= 0 {
			targeted++
		}
		if sh.hitDamage > 0 {
			hitShots++
			if sh.targetSpotted {
				spottedHits++
			}
		}
	}
	walkPeak, walkPeakCount := 0, 0
	for percent, count := range d.diag.walkPercent {
		if percent >= 40 && count > walkPeakCount {
			walkPeak, walkPeakCount = percent, count
		}
	}
	offsets := map[string]int{}
	for offset, count := range r.hits.offsets {
		offsets[strconv.Itoa(offset)] = count
	}
	sources, verdicts, causes := map[string]int{}, map[string]int{}, map[string]int{}
	punched, punchKnown := 0, 0
	for _, sh := range d.shots {
		if !sh.hasSample {
			continue
		}
		sources[sh.source.String()]++
		verdicts[sh.verdict.String()]++
		if sh.verdict == verdictRecovering {
			causes[sh.cause.String()]++
		}
		if sh.hasPunch {
			punchKnown++
			if sh.punched {
				punched++
			}
		}
	}
	meta := map[string]any{
		"format_version": formatVersion,
		"weapon_data":    weaponDataSource,
		"demo":           d.path,
		"map":            d.mapName,
		"server":         d.server,
		"tick_rate":      d.tickRate,
		"last_tick":      d.lastTick,
		"truncated":      d.truncated,
		"rounds":         d.rounds,
		"players":        len(d.tracks),
		"shots":          len(d.shots),
		"shot_source":    d.shotSource,
		"duels":          len(r.duels),
		"shot_checks": map[string]any{
			"fire_bullets":               d.diag.fireBullets,
			"fire_bullets_outside_match": d.diag.fireBulletsOutside,
			"fire_bullets_no_shooter":    d.diag.fireBulletsNoShooter,
			"fire_bullets_not_gun":       d.diag.fireBulletsNotGun,
			"fire_bullets_no_weapon":     d.diag.fireBulletsNoWeapon,
			"fire_bullets_shooter_died":  d.diag.fireBulletsShooterDied,
			"fire_bullets_mode_changed":  d.diag.fireBulletsModeChanged,
			"weapon_fire_dry":            d.diag.weaponFireDry,
			"weapon_fire_shots":          d.diag.weaponFireShots,
			"both_sources":               d.diag.bothSources,
			"weapon_fire_only":           d.diag.weaponFireOnly,
			"fire_bullets_only":          d.diag.fireBulletsOnly,
			"fire_bullets_only_died":     d.diag.fireBulletsOnlyDied,
			"verdict_sources":            sources,
			"verdicts":                   verdicts,
			"recovering_causes":          causes,
			"shots_with_punch":           punchKnown,
			"shots_punched":              punched,
		},
		"diagnostics": map[string]any{
			"shots_unknown_weapon":       d.diag.shotsUnknownWeapon,
			"shots_without_sample":       noSample,
			"shots_borderline":           borderline,
			"shots_with_target":          targeted,
			"shots_that_hit":             hitShots,
			"hits_on_spotted_enemy":      spottedHits,
			"hurt_minus_shot_ticks":      offsets,
			"hurts_without_shot":         r.hits.unmatched,
			"sniper_shots":               d.diag.sniperShots,
			"sniper_scope_flips":         d.diag.sniperScopeFlips,
			"walk_speed_peak_percent":    walkPeak,
			"walk_speed_peak_tick_count": walkPeakCount,
			"parser_warnings":            d.warnings,
		},
	}
	text, err := json.MarshalIndent(meta, "", "  ")
	if err != nil {
		return err
	}
	return os.WriteFile(path, append(text, '\n'), 0o644)
}
