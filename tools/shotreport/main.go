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
// judges (weapons.go): accurate under the weapon's accuracy line, at_limit within the slack of it, moving above.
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
	"slices"
	"strconv"
	"strings"
	"sync"
)

// formatVersion changes whenever a column or a rule changes, so tools/shot_report.py knows to rebuild old tables.
const formatVersion = 7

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

// column is a CSV column: its name, and its value in a row.
type column[T any] struct {
	name  string
	value func(T) string
}

// writeTable writes a CSV with the columns' names as the header and a line of their values per row.
func writeTable[T any](path string, columns []column[T], rows []T) error {
	file, err := os.Create(path)
	if err != nil {
		return err
	}
	w := csv.NewWriter(file)
	line := make([]string, len(columns))
	for i, c := range columns {
		line[i] = c.name
	}
	w.Write(line)
	for _, row := range rows {
		for i, c := range columns {
			line[i] = c.value(row)
		}
		w.Write(line)
	}
	w.Flush()
	return errors.Join(w.Error(), file.Close())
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

// when is value when ok, else empty.
func when(ok bool, value string) string {
	if ok {
		return value
	}
	return ""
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

// float32Text is a float32 exactly (its shortest decimal).
func float32Text(v float32) string {
	return strconv.FormatFloat(float64(v), 'g', -1, 32)
}

// verdictText and the four below are a shot's verdict columns, as both tables write them: empty without a sample, and
// the too-early and kept-moving ones only for a moving or airborne shot.
func verdictText(sh *shot) string {
	return when(sh.hasSample, sh.verdict.String())
}

func bandText(sh *shot) string {
	return when(sh.hasSample, speedBand(sh.verdict, sh.speed, sh.maxSpeed))
}

func speedRatioText(sh *shot) string {
	return when(sh.hasSample && sh.maxSpeed > 0, num(sh.speed/sh.maxSpeed, 4))
}

func tooEarlyText(tm timing, sh *shot) string {
	return when(sh.hasSample && sh.verdict.overTheLine(), msText(tm, sh.ticksUntilAccurate))
}

func keptMovingText(sh *shot) string {
	return when(sh.hasSample && sh.verdict.overTheLine(), flag01(sh.ticksUntilAccurate == keptMoving))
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

// shotRow is a line of shots.csv.
type shotRow struct {
	*shot
	r *result
}

func (s shotRow) shooter() *track {
	return s.r.data.tracks[s.player]
}

// targetColumn is a column of the shot's target, empty without one.
func targetColumn(name string, value func(s shotRow, target *track) string) column[shotRow] {
	return column[shotRow]{name, func(s shotRow) string {
		if s.target < 0 {
			return ""
		}
		return value(s, s.r.data.tracks[s.target])
	}}
}

var shotColumns = []column[shotRow]{
	{"demo", func(s shotRow) string { return demoName(s.r.data.path) }},
	{"map", func(s shotRow) string { return s.r.data.mapName }},
	{"round", func(s shotRow) string { return strconv.Itoa(s.round) }},
	{"tick", func(s shotRow) string { return strconv.Itoa(s.tick) }},
	{"round_time_s", func(s shotRow) string { return num(s.roundTime/s.r.tm.tickRate, 2) }},
	{"after_round_end", func(s shotRow) string { return flag01(s.afterRoundEnd) }},
	{"steamid", func(s shotRow) string { return strconv.FormatUint(s.shooter().steamID, 10) }},
	{"name", func(s shotRow) string { return s.shooter().name }},
	{"slot", func(s shotRow) string { return strconv.Itoa(s.slot) }},
	{"team", func(s shotRow) string { return teamName(s.team) }},
	{"weapon", func(s shotRow) string { return s.weapon.className }},
	{"category", func(s shotRow) string { return s.weapon.category.String() }},
	{"scoped", func(s shotRow) string { return flag01(s.scoped) }},
	{"max_speed", func(s shotRow) string { return num(s.maxSpeed, 1) }},
	{"threshold", func(s shotRow) string { return num(s.threshold, 2) }},
	{"speed", func(s shotRow) string { return when(s.hasSample, num(s.speed, 2)) }},
	{"speed_ratio", func(s shotRow) string { return speedRatioText(s.shot) }},
	{"band", func(s shotRow) string { return bandText(s.shot) }},
	{"on_ground", func(s shotRow) string { return when(s.hasSample, flag01(s.onGround)) }},
	{"ducking", func(s shotRow) string { return flag01(s.ducking) }},
	{"walking", func(s shotRow) string { return flag01(s.walking) }},
	{"verdict", func(s shotRow) string { return verdictText(s.shot) }},
	{"borderline", func(s shotRow) string { return flag01(s.borderline) }},
	{"ms_stopped_before", func(s shotRow) string {
		under := s.verdict == verdictAccurate || s.verdict == verdictRecovering
		return when(s.hasSample && under, msText(s.r.tm, s.ticksAccurateBefore))
	}},
	{"ms_too_early", func(s shotRow) string { return tooEarlyText(s.r.tm, s.shot) }},
	{"kept_moving", func(s shotRow) string { return keptMovingText(s.shot) }},
	{"burst", func(s shotRow) string { return strconv.Itoa(s.burst) }},
	{"burst_shot", func(s shotRow) string { return strconv.Itoa(s.burstShot) }},
	{"ms_since_previous_shot", func(s shotRow) string { return msText(s.r.tm, s.ticksSincePrevious) }},
	{"accuracy_penalty", func(s shotRow) string { return num(s.accuracyPenalty, 5) }},
	targetColumn("target_steamid", func(_ shotRow, t *track) string { return strconv.FormatUint(t.steamID, 10) }),
	targetColumn("target_name", func(_ shotRow, t *track) string { return t.name }),
	targetColumn("target_spotted", func(s shotRow, _ *track) string { return flag01(s.targetSpotted) }),
	targetColumn("target_angle_deg", func(s shotRow, _ *track) string {
		return when(s.targetDist > 0, num(s.targetAngle, 2))
	}),
	targetColumn("target_distance_units", func(s shotRow, _ *track) string {
		return when(s.targetDist > 0, num(s.targetDist, 0))
	}),
	targetColumn("target_distance_m", func(s shotRow, _ *track) string {
		return when(s.targetDist > 0, num(s.targetDist*metersPerUnit, 1))
	}),
	{"hit", func(s shotRow) string { return flag01(s.hitDamage > 0) }},
	targetColumn("hit_steamid", func(s shotRow, t *track) string {
		return when(s.hitDamage > 0, strconv.FormatUint(t.steamID, 10))
	}),
	{"damage", func(s shotRow) string { return strconv.Itoa(s.hitDamage) }},
	{"hitgroup", func(s shotRow) string { return when(s.hitDamage > 0, hitGroups[s.hitGroup]) }},
	{"kill", func(s shotRow) string { return flag01(s.kill) }},
	{"headshot", func(s shotRow) string { return flag01(s.headshot) }},
	{"duel", func(s shotRow) string { return when(s.duel > 0, strconv.Itoa(s.duel)) }},
	// The game's record and the rules that read it.
	{"verdict_source", func(s shotRow) string { return when(s.hasSample, s.source.String()) }},
	{"game_inaccuracy", func(s shotRow) string { return when(s.fb.has, float32Text(s.fb.inaccuracy)) }},
	{"game_spread", func(s shotRow) string { return when(s.fb.has, float32Text(s.fb.spread)) }},
	{"game_extra", func(s shotRow) string { return when(s.fb.has, flag01(s.fb.hasExtra)) }},
	{"game_move_term", func(s shotRow) string {
		return when(s.hasMoveTerm, strconv.FormatFloat(s.moveTerm, 'g', 9, 64))
	}},
	{"penalty_before", func(s shotRow) string { return when(s.hasPenaltyBefore, float32Text(s.penaltyBefore)) }},
	{"penalty_used", func(s shotRow) string {
		return when(s.hasPenaltyUsed, strconv.FormatFloat(s.penaltyUsed, 'g', 9, 64))
	}},
	{"recovered", func(s shotRow) string { return when(s.freshTested, flag01(s.recovered)) }},
	{"cause", func(s shotRow) string { return when(s.verdict == verdictRecovering, s.cause.String()) }},
	{"ms_since_cause", func(s shotRow) string {
		return when(s.verdict == verdictRecovering, msText(s.r.tm, s.causeTicks))
	}},
	{"hit_punch_deg", func(s shotRow) string { return when(s.hasPunch, num(s.hitPunchDeg, 4)) }},
	{"cone_deg", func(s shotRow) string { return when(s.hasPunch, num(s.coneDeg, 4)) }},
	{"punched", func(s shotRow) string { return when(s.hasPunch, flag01(s.punched)) }},
	{"died", func(s shotRow) string { return flag01(s.diedThisTick) }},
	// A punched shot's times after the hit, in ms of the punch model's 64-tick clock (whatever the demo's tick rate).
	{"punch_shot_ms", func(s shotRow) string { return when(s.punched, num(s.punchShotTicks*punchTickMs, 2)) }},
	{"punch_too_early_ms", func(s shotRow) string {
		return when(s.punched, num((s.punchCleanTicks-s.punchShotTicks)*punchTickMs, 2))
	}},
	{"punch_gone_ms", func(s shotRow) string { return when(s.punched, num(s.punchGoneTicks*punchTickMs, 2)) }},
}

func writeShots(path string, r *result) error {
	rows := make([]shotRow, len(r.data.shots))
	for i, sh := range r.data.shots {
		rows[i] = shotRow{sh, r}
	}
	return writeTable(path, shotColumns, rows)
}

// duelSide is one player of a duel: their first shot at the other and their totals.
type duelSide struct {
	r                   *result
	d                   *duel
	player, other       int
	first               *shot // nil when they didn't fire
	shots, hits, damage int
}

func newDuelSide(r *result, d *duel, player, other int) duelSide {
	s := duelSide{r: r, d: d, player: player, other: other, first: d.firstShot(player)}
	for _, sh := range d.shots {
		if sh.player != player {
			continue
		}
		s.shots++
		if h, ok := sh.hurtOn(other); ok {
			s.hits++
			s.damage += h.damage
		}
	}
	return s
}

// firstShotColumn is a column of the side's first shot, empty without one.
func firstShotColumn(name string, value func(s duelSide, first *shot) string) column[duelSide] {
	return column[duelSide]{name, func(s duelSide) string {
		if s.first == nil {
			return ""
		}
		return value(s, s.first)
	}}
}

// duelSideColumns are duels.csv's columns of each side, after its a_ or b_.
var duelSideColumns = []column[duelSide]{
	{"steamid", func(s duelSide) string { return strconv.FormatUint(s.r.data.tracks[s.player].steamID, 10) }},
	{"name", func(s duelSide) string { return s.r.data.tracks[s.player].name }},
	{"slot", func(s duelSide) string {
		if s.first != nil && s.first.slot > 0 {
			return strconv.Itoa(s.first.slot)
		}
		return strconv.Itoa(s.r.data.tracks[s.player].slot)
	}},
	firstShotColumn("first_shot_tick", func(_ duelSide, first *shot) string { return strconv.Itoa(first.tick) }),
	firstShotColumn("first_weapon", func(_ duelSide, first *shot) string { return first.weapon.className }),
	firstShotColumn("first_category", func(_ duelSide, first *shot) string { return first.weapon.category.String() }),
	firstShotColumn("first_verdict", func(_ duelSide, first *shot) string { return verdictText(first) }),
	firstShotColumn("first_borderline", func(_ duelSide, first *shot) string {
		return when(first.hasSample, flag01(first.borderline))
	}),
	firstShotColumn("first_band", func(_ duelSide, first *shot) string { return bandText(first) }),
	firstShotColumn("first_speed_ratio", func(_ duelSide, first *shot) string { return speedRatioText(first) }),
	firstShotColumn("first_ms_too_early", func(s duelSide, first *shot) string { return tooEarlyText(s.r.tm, first) }),
	firstShotColumn("first_kept_moving", func(_ duelSide, first *shot) string { return keptMovingText(first) }),
	firstShotColumn("first_hit", func(s duelSide, first *shot) string { return flag01(first.hurtOther(s.other)) }),
	firstShotColumn("on_target_ms", func(s duelSide, first *shot) string {
		tracks := s.r.data.tracks
		return msText(s.r.tm, onTargetTicks(tracks[s.player], tracks[s.other], first.tick, onTargetLimit(s.r.tm)))
	}),
	firstShotColumn("response_ms", func(s duelSide, first *shot) string {
		if s.player != s.d.b {
			return ""
		}
		return msText(s.r.tm, first.tick-s.d.firstShot(s.d.a).tick)
	}),
	{"shots", func(s duelSide) string { return strconv.Itoa(s.shots) }},
	{"hits", func(s duelSide) string { return strconv.Itoa(s.hits) }},
	{"damage", func(s duelSide) string { return strconv.Itoa(s.damage) }},
	firstShotColumn("first_verdict_source", func(_ duelSide, first *shot) string {
		return when(first.hasSample, first.source.String())
	}),
	firstShotColumn("first_punched", func(_ duelSide, first *shot) string {
		return when(first.hasPunch, flag01(first.punched))
	}),
}

// onTargetLimit caps the on-target time at 3 s: past that the player was holding an angle.
func onTargetLimit(tm timing) int {
	return int(3 * tm.tickRate)
}

// duelRow is a line of duels.csv.
type duelRow struct {
	r    *result
	d    *duel
	a, b duelSide
}

// sideColumns are duelSideColumns of one side, their names after prefix.
func sideColumns(prefix string, side func(row duelRow) duelSide) []column[duelRow] {
	columns := make([]column[duelRow], len(duelSideColumns))
	for i, c := range duelSideColumns {
		columns[i] = column[duelRow]{prefix + c.name, func(row duelRow) string { return c.value(side(row)) }}
	}
	return columns
}

var duelColumns = slices.Concat(
	[]column[duelRow]{
		{"demo", func(row duelRow) string { return demoName(row.r.data.path) }},
		{"map", func(row duelRow) string { return row.r.data.mapName }},
		{"round", func(row duelRow) string { return strconv.Itoa(row.d.round) }},
		{"duel", func(row duelRow) string { return strconv.Itoa(row.d.id) }},
		{"start_tick", func(row duelRow) string { return strconv.Itoa(row.d.start) }},
		{"end_tick", func(row duelRow) string { return strconv.Itoa(row.d.end) }},
		{"duration_ms", func(row duelRow) string { return num(row.r.tm.ms(row.d.end-row.d.start), 1) }},
		{"same_tick", func(row duelRow) string { return flag01(row.d.sameTick) }},
	},
	sideColumns("a_", func(row duelRow) duelSide { return row.a }),
	sideColumns("b_", func(row duelRow) duelSide { return row.b }),
	[]column[duelRow]{
		{"winner", func(row duelRow) string {
			switch row.d.winner {
			case row.d.a:
				return "a"
			case row.d.b:
				return "b"
			}
			return ""
		}},
		{"ended", func(row duelRow) string { return row.d.ended }},
		{"kill_weapon", func(row duelRow) string {
			if row.d.kill == nil {
				return ""
			}
			return row.d.kill.weapon
		}},
		{"kill_headshot", func(row duelRow) string {
			if row.d.kill == nil {
				return ""
			}
			return flag01(row.d.kill.headshot)
		}},
		{"distance_m", func(row duelRow) string {
			first := row.a.first
			if first == nil || first.target != row.d.b || first.targetDist <= 0 {
				return ""
			}
			return num(first.targetDist*metersPerUnit, 1)
		}},
	},
)

func writeDuels(path string, r *result) error {
	rows := make([]duelRow, len(r.duels))
	for i, d := range r.duels {
		rows[i] = duelRow{r: r, d: d, a: newDuelSide(r, d, d.a, d.b), b: newDuelSide(r, d, d.b, d.a)}
	}
	return writeTable(path, duelColumns, rows)
}

// playerRow is a line of players.csv.
type playerRow struct {
	*track
	d                          *demoData
	kills, deaths, shots, hits int
}

var playerColumns = []column[playerRow]{
	{"demo", func(p playerRow) string { return demoName(p.d.path) }},
	{"steamid", func(p playerRow) string { return strconv.FormatUint(p.steamID, 10) }},
	{"name", func(p playerRow) string { return p.name }},
	{"last_team", func(p playerRow) string {
		if len(p.samples) == 0 {
			return ""
		}
		return teamName(p.samples[len(p.samples)-1].team)
	}},
	{"slot", func(p playerRow) string { return strconv.Itoa(p.slot) }},
	{"ticks_alive", func(p playerRow) string { return strconv.Itoa(len(p.samples)) }},
	{"kills", func(p playerRow) string { return strconv.Itoa(p.kills) }},
	{"deaths", func(p playerRow) string { return strconv.Itoa(p.deaths) }},
	{"shots", func(p playerRow) string { return strconv.Itoa(p.shots) }},
	{"shots_hit", func(p playerRow) string { return strconv.Itoa(p.hits) }},
}

func writePlayers(path string, r *result) error {
	d := r.data
	rows := make([]playerRow, len(d.tracks))
	for i, t := range d.tracks {
		rows[i] = playerRow{track: t, d: d}
	}
	for _, dd := range d.deaths {
		rows[dd.victim].deaths++
		if dd.killer >= 0 && dd.killer != dd.victim {
			rows[dd.killer].kills++
		}
	}
	for _, sh := range d.shots {
		rows[sh.player].shots++
		if sh.hitDamage > 0 {
			rows[sh.player].hits++
		}
	}
	return writeTable(path, playerColumns, rows)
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
