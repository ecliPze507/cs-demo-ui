// Command reference writes what an independent parser reads from a CS2 demo, one row per server tick and player, for
// tools/compare_reference.py to check the HUD's in-game log (hud-ticks.csv) against. M4 in the Implementation scope.
//
//	go run . -demo match.dem -out match.reference.csv
//
// The parser is demoinfocs-golang v6. Velocity comes from Player.Velocity(): the networked m_vecVelocity on demos
// since protocol 14089, otherwise derived from position deltas (eager tracking, so it's there from the first tick).
//
// Buttons come from the CSVCMsg_UserCommands decoder: the player's state when the row is written. GOTV demos carry
// each user command in the tick it was executed on (-usercmds writes them with server_tick_executed, which runs a
// constant number of ticks ahead of "tick"), so the column is the input the server applied on that tick.
//
// "airborne" is Player.IsAirborne(): the pawn's m_hGroundEntity is empty.
//
// -shots writes every gun shot, from two sources the HUD doesn't use (it watches the magazine, m_iClip1):
// "last_shot_time", demoinfocs' WeaponFire event, raised when the weapon's m_fLastShotTime changes; and "game_event",
// the server's own weapon_fire game event, when the demo carries it. Knives, grenades and the Zeus are left out.
// Both also come for a click on an empty magazine (an AWP fired 14 ticks apart, 4 Nov 2026): "dry" is 1 when the
// magazine was empty at the end of the tick before and still is at the end of this one, so no bullet left the gun.
//
// A third source, "fire_bullets", is the game's own record of each shot: the server's FireBullets temp entity
// (CMsgTEFireBullets), one per trigger pull, on the tick it arrived with (the shot's tick), the shooter from its pawn
// handle. It has the shots the other two miss (fired on the tick the shooter died, a Glock burst's second and third
// bullets) and no dry clicks. Its rows carry what the comparison judges the shot by (fbColumns): the record's
// inaccuracy, spread, recoil index and Extra (matchmaking demos: the movement and air terms, the aim punch), the
// firing weapon's m_fAccuracyPenalty at the end of the tick before and of the shot's tick, the shooter's ground,
// stance and scope of both ticks, and the pawn's aim punch fields. The record arrives ahead of the tick's entity
// update, so what is read on arrival is the tick before's.
//
// -hurts writes every player_hurt game event: the server's own record of damage, with the tick it arrived on. The HUD
// marks a hit where the pawn's m_flVelocityModifier drops ("velocity_modifier" in the main CSV); the events say what
// caused each drop, from data the HUD doesn't read.
//
// -rounds writes the tick of every round start, as demoinfocs' RoundStart event raises it (the round_start game event,
// or m_eRoundWinReason going back to "in progress"): the HUD counts rounds by m_nRoundStartCount instead.
package main

import (
	"bufio"
	"context"
	"encoding/csv"
	"errors"
	"flag"
	"fmt"
	"math"
	"os"
	"slices"
	"strconv"

	demoinfocs "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs"
	common "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/common"
	constants "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/constants"
	events "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/events"
	msg "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/msg"
	option "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/option"
	sendtables "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/sendtables"
)

func main() {
	demoPath := flag.String("demo", "", "CS2 demo (.dem) to read")
	outPath := flag.String("out", "", "CSV file to write")
	commandsPath := flag.String("usercmds", "", "also write every decoded user command, with the server tick it "+
		"was executed on, to this CSV (full user command parsing, about twice as slow)")
	shotsPath := flag.String("shots", "", "also write every gun shot to this CSV")
	roundsPath := flag.String("rounds", "", "also write every round start to this CSV")
	hurtsPath := flag.String("hurts", "", "also write every player_hurt game event to this CSV")
	flag.Parse()
	if *demoPath == "" || *outPath == "" {
		flag.Usage()
		os.Exit(2)
	}

	if err := run(*demoPath, *outPath, *commandsPath, *shotsPath, *roundsPath, *hurtsPath); err != nil {
		fmt.Fprintln(os.Stderr, "reference:", err)
		os.Exit(1)
	}
}

// column is a CSV column: its name, and its value in a row.
type column[T any] struct {
	name  string
	value func(T) string
}

// csvFile is a CSV of columns, its header their names.
type csvFile[T any] struct {
	file     *os.File
	buffered *bufio.Writer
	writer   *csv.Writer
	columns  []column[T]
	line     []string
}

func createCSV[T any](path string, columns []column[T]) (*csvFile[T], error) {
	file, err := os.Create(path)
	if err != nil {
		return nil, err
	}
	buffered := bufio.NewWriterSize(file, 1<<20)
	out := &csvFile[T]{file: file, buffered: buffered, writer: csv.NewWriter(buffered), columns: columns,
		line: make([]string, len(columns))}
	for i, c := range columns {
		out.line[i] = c.name
	}
	if err := out.writer.Write(out.line); err != nil {
		file.Close()
		return nil, err
	}
	return out, nil
}

// Write writes a line of the row's values.
func (f *csvFile[T]) Write(row T) error {
	for i, c := range f.columns {
		f.line[i] = c.value(row)
	}
	return f.writer.Write(f.line)
}

func (f *csvFile[T]) Close() error {
	f.writer.Flush()
	return errors.Join(f.writer.Error(), f.buffered.Flush(), f.file.Close())
}

// isGun says whether a shot with this equipment counts: guns only, since the HUD has no accuracy threshold for knives,
// grenades or the Zeus.
func isGun(equipment common.EquipmentType) bool {
	switch equipment.Class() {
	case common.EqClassPistols, common.EqClassSMG, common.EqClassHeavy, common.EqClassRifle:
		return true
	default:
		return false
	}
}

// shotRow is a line of the -shots CSV; fb is nil but on "fire_bullets" rows.
type shotRow struct {
	tick                int
	steamID             uint64
	source, weapon, dry string
	fb                  *fireBulletsRow
}

// fireBulletsRow is what a "fire_bullets" row adds (fbColumns), as text.
type fireBulletsRow struct {
	itemDef, mode, inaccuracy, spread, recoilIndex  string
	hasExtra, move, air, aimPunchPitch, aimPunchYaw string
	before, after                                   fireBulletsState
	predictableTick, predictableInterp, died        string
	pawn, deaths                                    string
}

// fbColumn is a column of what a "fire_bullets" row adds, empty on the other rows.
func fbColumn(name string, value func(f *fireBulletsRow) string) column[shotRow] {
	return column[shotRow]{name, func(s shotRow) string {
		if s.fb == nil {
			return ""
		}
		return value(s.fb)
	}}
}

// fbColumns: the FireBullets record's own values (item_def to aim_punch_yaw; NaN-free, empty when the record has no
// Extra), then the shooter's at the end of the tick before ("before") and of the shot's tick ("after"): the firing
// weapon's m_fAccuracyPenalty, on the ground (m_hGroundEntity set), FL_DUCKING (m_fFlags); the pawn's m_bIsScoped and
// the weapon's m_weaponMode on both ticks (a sniper rifle drops its scope on the tick it fires); the weapon's
// m_flRecoilIndex of the tick before (the record's recoil_index is that, or one tick's decay later when the shot
// tick's own recovery ran first, which still went by the tick before's index); the hit punch,
// m_pAimPunchServices.m_unpredictableBaseAngle and m_unpredictableBaseTick (counted at twice the tick rate) of both
// ticks; the shot tick's m_predictableBaseTick and m_predictableBaseTickInterpAmount (the shot writes that base half a
// tick after its attack time); "died": the pawn is dead at the end of the shot's tick;
// "pawn" and "deaths": the shooter's pawn entity index and scoreboard deaths (m_pActionTrackingServices.m_iDeaths)
// on the tick before, which tell one life from the next.
var fbColumns = []column[shotRow]{
	fbColumn("item_def", func(f *fireBulletsRow) string { return f.itemDef }),
	fbColumn("fb_mode", func(f *fireBulletsRow) string { return f.mode }),
	fbColumn("inaccuracy", func(f *fireBulletsRow) string { return f.inaccuracy }),
	fbColumn("spread", func(f *fireBulletsRow) string { return f.spread }),
	fbColumn("recoil_index", func(f *fireBulletsRow) string { return f.recoilIndex }),
	fbColumn("has_extra", func(f *fireBulletsRow) string { return f.hasExtra }),
	fbColumn("inaccuracy_move", func(f *fireBulletsRow) string { return f.move }),
	fbColumn("inaccuracy_air", func(f *fireBulletsRow) string { return f.air }),
	fbColumn("aim_punch_pitch", func(f *fireBulletsRow) string { return f.aimPunchPitch }),
	fbColumn("aim_punch_yaw", func(f *fireBulletsRow) string { return f.aimPunchYaw }),
	fbColumn("penalty_before", func(f *fireBulletsRow) string { return f.before.penalty }),
	fbColumn("penalty_after", func(f *fireBulletsRow) string { return f.after.penalty }),
	fbColumn("on_ground_before", func(f *fireBulletsRow) string { return f.before.onGround }),
	fbColumn("on_ground_after", func(f *fireBulletsRow) string { return f.after.onGround }),
	fbColumn("ducking_before", func(f *fireBulletsRow) string { return f.before.ducking }),
	fbColumn("ducking_after", func(f *fireBulletsRow) string { return f.after.ducking }),
	fbColumn("scoped_before", func(f *fireBulletsRow) string { return f.before.scoped }),
	fbColumn("weapon_mode_before", func(f *fireBulletsRow) string { return f.before.weaponMode }),
	fbColumn("recoil_index_before", func(f *fireBulletsRow) string { return f.before.recoilIndex }),
	fbColumn("scoped_after", func(f *fireBulletsRow) string { return f.after.scoped }),
	fbColumn("weapon_mode_after", func(f *fireBulletsRow) string { return f.after.weaponMode }),
	fbColumn("punch_before_pitch", func(f *fireBulletsRow) string { return f.before.punch[0] }),
	fbColumn("punch_before_yaw", func(f *fireBulletsRow) string { return f.before.punch[1] }),
	fbColumn("punch_before_roll", func(f *fireBulletsRow) string { return f.before.punch[2] }),
	fbColumn("punch_base_tick_before", func(f *fireBulletsRow) string { return f.before.punchBaseTick }),
	fbColumn("punch_after_pitch", func(f *fireBulletsRow) string { return f.after.punch[0] }),
	fbColumn("punch_after_yaw", func(f *fireBulletsRow) string { return f.after.punch[1] }),
	fbColumn("punch_after_roll", func(f *fireBulletsRow) string { return f.after.punch[2] }),
	fbColumn("punch_base_tick_after", func(f *fireBulletsRow) string { return f.after.punchBaseTick }),
	fbColumn("predictable_base_tick_after", func(f *fireBulletsRow) string { return f.predictableTick }),
	fbColumn("predictable_interp_after", func(f *fireBulletsRow) string { return f.predictableInterp }),
	fbColumn("died", func(f *fireBulletsRow) string { return f.died }),
	fbColumn("pawn", func(f *fireBulletsRow) string { return f.pawn }),
	fbColumn("deaths", func(f *fireBulletsRow) string { return f.deaths }),
}

// shotColumns are the -shots CSV's: every shot's, then fbColumns.
var shotColumns = slices.Concat([]column[shotRow]{
	{"tick", func(s shotRow) string { return strconv.Itoa(s.tick) }},
	{"steamid", func(s shotRow) string { return strconv.FormatUint(s.steamID, 10) }},
	{"source", func(s shotRow) string { return s.source }},
	{"weapon", func(s shotRow) string { return s.weapon }},
	{"dry", func(s shotRow) string { return s.dry }},
}, fbColumns)

// fireBulletsState is one tick's state of a FireBullets record's shooter, as fbColumns' "before" and "after" columns.
type fireBulletsState struct {
	penalty, onGround, ducking, scoped, weaponMode, recoilIndex string
	punch                                                       [3]string
	punchBaseTick                                               string
}

func readFireBulletsState(pawn, weapon *sendtables.Entity) fireBulletsState {
	var s fireBulletsState
	if weapon != nil {
		s.penalty = propertyFloat32(weapon, "m_fAccuracyPenalty")
		s.weaponMode = propertyText(weapon, "m_weaponMode")
		s.recoilIndex = propertyFloat32(weapon, "m_flRecoilIndex")
	}
	if ground, ok := intValue(pawn, "m_hGroundEntity"); ok {
		s.onGround = boolText(uint64(ground) != constants.InvalidEntityHandleSource2)
	}
	if flags, ok := intValue(pawn, "m_fFlags"); ok {
		s.ducking = boolText(common.PlayerFlags(flags).Ducking())
	}
	if scoped, ok := intValue(pawn, "m_bIsScoped"); ok {
		s.scoped = boolText(scoped != 0)
	}
	if angle, ok := pawn.PropertyValue("m_pAimPunchServices.m_unpredictableBaseAngle"); ok {
		if v, isAngle := angle.Any.([3]float32); isAngle {
			for i := range v {
				s.punch[i] = float32Text(v[i])
			}
			s.punchBaseTick = propertyText(pawn, "m_pAimPunchServices.m_unpredictableBaseTick")
		}
	}
	return s
}

// itemDefinition is an entity's item definition index, -1 unknown.
func itemDefinition(entity *sendtables.Entity) int64 {
	for _, name := range []string{"m_iItemDefinitionIndex", "m_AttributeManager.m_Item.m_iItemDefinitionIndex"} {
		if def, ok := intValue(entity, name); ok {
			return def
		}
	}
	return -1
}

// firingWeapon is the shooter's weapon of the record's item definition: the active one (on every weapon-switch tick
// in the corpus), else another he holds; nil if none.
func firingWeapon(player *common.Player, def int64) *sendtables.Entity {
	if active := player.ActiveWeapon(); active != nil && active.Entity != nil && itemDefinition(active.Entity) == def {
		return active.Entity
	}
	for _, held := range player.Weapons() {
		if held != nil && held.Entity != nil && itemDefinition(held.Entity) == def {
			return held.Entity
		}
	}
	return nil
}

// registerShots writes each gun shot to shots and returns the counts per source. A shot is written at the end of its
// frame, once the magazine's new value is known.
func registerShots(parser *demoinfocs.Parser, shots *csvFile[shotRow], writeErr *error) map[string]int {
	counts := map[string]int{}
	type pendingShot struct {
		tick   int
		player *common.Player
		source string
		weapon string
	}
	var pending []pendingShot
	// FireBullets records of the current frame: read on arrival (the tick before), written at the frame's end.
	type pendingFireBullets struct {
		tick         int
		player       *common.Player
		pawn, weapon *sendtables.Entity
		weaponName   string
		row          fireBulletsRow // the record, the tick before and the life on arrival
	}
	var pendingFB []pendingFireBullets
	// Each player's active weapon's magazine at the end of the previous frame, by Steam ID.
	lastClip := map[uint64]int{}
	clipOf := func(player *common.Player) (int, bool) {
		weapon := player.ActiveWeapon()
		if weapon == nil || weapon.Entity == nil {
			return 0, false
		}
		return weapon.AmmoInMagazine(), true
	}
	write := func(player *common.Player, source, weapon string) {
		if player == nil || player.SteamID64 == 0 || *writeErr != nil {
			return
		}
		pending = append(pending, pendingShot{parser.GameState().IngameTick(), player, source, weapon})
	}
	parser.RegisterEventHandler(func(events.FrameDone) {
		for _, shot := range pending {
			if *writeErr != nil {
				return
			}
			before, seen := lastClip[shot.player.SteamID64]
			now, ok := clipOf(shot.player)
			dry := "0"
			if seen && ok && before == 0 && now == 0 {
				dry = "1"
			}
			*writeErr = shots.Write(shotRow{tick: shot.tick, steamID: shot.player.SteamID64, source: shot.source,
				weapon: shot.weapon, dry: dry})
			counts[shot.source]++
			if dry == "1" {
				counts[shot.source+" dry"]++
			}
		}
		pending = pending[:0]

		entities := parser.GameState().Entities()
		for _, shot := range pendingFB {
			if *writeErr != nil {
				return
			}
			fb := shot.row
			if entities[shot.pawn.ID()] == shot.pawn {
				weapon := shot.weapon
				if weapon != nil && entities[weapon.ID()] != weapon {
					weapon = nil
				}
				fb.after = readFireBulletsState(shot.pawn, weapon)
				fb.predictableTick = propertyText(shot.pawn, "m_pAimPunchServices.m_predictableBaseTick")
				fb.predictableInterp = propertyFloat32(shot.pawn, "m_pAimPunchServices.m_predictableBaseTickInterpAmount")
				lifeState, okLife := intValue(shot.pawn, "m_lifeState")
				health, okHealth := intValue(shot.pawn, "m_iHealth")
				fb.died = boolText((okLife && lifeState != 0) || (okHealth && health <= 0))
			}
			*writeErr = shots.Write(shotRow{tick: shot.tick, steamID: shot.player.SteamID64, source: "fire_bullets",
				weapon: shot.weaponName, dry: "0", fb: &fb})
			counts["fire_bullets"]++
			if fb.died == "1" {
				counts["fire_bullets died"]++
			}
		}
		pendingFB = pendingFB[:0]
		for _, player := range parser.GameState().Participants().Playing() {
			if clip, ok := clipOf(player); ok {
				lastClip[player.SteamID64] = clip
			} else {
				delete(lastClip, player.SteamID64)
			}
		}
	})

	parser.RegisterEventHandler(func(e events.WeaponFire) {
		if e.Weapon != nil && isGun(e.Weapon.Type) {
			write(e.Shooter, "last_shot_time", e.Weapon.Type.String())
		}
	})

	parser.RegisterEventHandler(func(e events.GenericGameEvent) {
		if e.Name != "weapon_fire" {
			return
		}
		weapon := e.Data["weapon"].GetValString()
		if !isGun(common.MapEquipment(weapon)) {
			return
		}
		// As demoinfocs reads userid (playerByUserID32): the low byte, unless it's a full 32-bit id.
		var player *common.Player
		if key := e.Data["userid"]; key != nil {
			userID := key.GetValShort()
			if userID <= math.MaxUint16 {
				userID &= 0xff
			}
			player = parser.GameState().Participants().AllByUserID()[int(userID)]
		}
		if player == nil && e.Data["userid_pawn"] != nil {
			player = parser.GameState().Participants().FindByPawnHandle(uint64(e.Data["userid_pawn"].GetValLong()))
		}
		write(player, "game_event", weapon)
	})

	parser.RegisterNetMessageHandler(func(m *msg.CMsgTEFireBullets) {
		if *writeErr != nil {
			return
		}
		def := int64(m.GetItemDefIndex())
		equipment := common.EquipmentIndexMapping[uint64(def)]
		// Only guns send one; a definition the parser doesn't know counts, so a newer gun isn't lost.
		if !isGun(equipment) && equipment.Class() != common.EqClassUnknown {
			counts["fire_bullets not a gun"]++
			return
		}
		player := parser.GameState().Participants().FindByPawnHandle(uint64(m.GetPlayer()))
		pawn := player.PlayerPawnEntity()
		if player == nil || player.SteamID64 == 0 || pawn == nil {
			counts["fire_bullets without a shooter"]++
			return
		}
		fb := fireBulletsRow{itemDef: strconv.FormatInt(def, 10), mode: strconv.Itoa(int(m.GetMode())),
			inaccuracy: float32Text(m.GetInaccuracy()), spread: float32Text(m.GetSpread()),
			recoilIndex: float32Text(m.GetRecoilIndex()), hasExtra: "0", pawn: strconv.Itoa(pawn.ID())}
		if extra := m.GetExtra(); extra != nil {
			punch := extra.GetAimPunch()
			fb.hasExtra, fb.move, fb.air = "1", float32Text(extra.GetInaccuracyMove()), float32Text(extra.GetInaccuracyAir())
			fb.aimPunchPitch, fb.aimPunchYaw = float32Text(punch.GetX()), float32Text(punch.GetY())
		}
		weapon := firingWeapon(player, def)
		if weapon == nil {
			counts["fire_bullets without the weapon"]++
		}
		if n, ok := intValue(player.Entity, "m_pActionTrackingServices.m_iDeaths"); ok {
			fb.deaths = strconv.FormatInt(n, 10)
		}
		fb.before = readFireBulletsState(pawn, weapon)
		pendingFB = append(pendingFB, pendingFireBullets{tick: parser.GameState().IngameTick(), player: player,
			pawn: pawn, weapon: weapon, weaponName: equipment.String(), row: fb})
	})
	return counts
}

func run(demoPath, outPath, commandsPath, shotsPath, roundsPath, hurtsPath string) (err error) {
	in, err := os.Open(demoPath)
	if err != nil {
		return err
	}
	defer in.Close()

	out, err := createCSV(outPath, tickColumns)
	if err != nil {
		return err
	}
	defer func() { err = errors.Join(err, out.Close()) }()

	options := []option.Option{option.EagerVelocityTracking(true)}
	if commandsPath != "" {
		options = append(options, option.UserCmdParsing(option.UserCmdParsingFull))
	}
	parser := demoinfocs.NewParser(in, options...)
	defer parser.Close()

	var writeErr error
	commandRows := 0
	if commandsPath != "" {
		// Not "commands, err :=": a new err in this block would keep the deferred close's error from the result.
		commands, createErr := createCSV(commandsPath, []column[events.UserCmd]{
			{"tick", func(events.UserCmd) string { return strconv.Itoa(parser.GameState().IngameTick()) }},
			{"steamid", func(e events.UserCmd) string { return strconv.FormatUint(e.Player.SteamID64, 10) }},
			{"server_tick_executed", func(e events.UserCmd) string { return strconv.Itoa(int(e.ServerTickExecuted)) }},
			{"cmd_number", func(e events.UserCmd) string { return strconv.Itoa(int(e.CommandNumber)) }},
			{"client_tick", func(e events.UserCmd) string { return strconv.Itoa(int(e.ClientTick)) }},
			{"buttons", func(e events.UserCmd) string {
				return strconv.FormatUint(e.Command.GetBase().GetButtonsPb().GetButtonstate1(), 10)
			}},
		})
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, commands.Close()) }()

		parser.RegisterEventHandler(func(e events.UserCmd) {
			if e.Player == nil || e.Player.SteamID64 == 0 || e.Command == nil || writeErr != nil {
				return
			}
			writeErr = commands.Write(e)
			commandRows++
		})
	}

	var shotCounts map[string]int
	if shotsPath != "" {
		shots, createErr := createCSV(shotsPath, shotColumns)
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, shots.Close()) }()
		shotCounts = registerShots(parser, shots, &writeErr)
	}

	roundRows := 0
	if roundsPath != "" {
		rounds, createErr := createCSV(roundsPath, []column[*demoinfocs.GameState]{
			{"tick", func(state *demoinfocs.GameState) string { return strconv.Itoa(state.IngameTick()) }},
			{"total_rounds_played", func(state *demoinfocs.GameState) string {
				return strconv.Itoa(state.TotalRoundsPlayed())
			}},
			{"warmup", func(state *demoinfocs.GameState) string { return strconv.FormatBool(state.IsWarmupPeriod()) }},
		})
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, rounds.Close()) }()

		parser.RegisterEventHandler(func(events.RoundStart) {
			if writeErr != nil {
				return
			}
			writeErr = rounds.Write(parser.GameState())
			roundRows++
		})
	}

	hurtRows := 0
	if hurtsPath != "" {
		hurts, createErr := createCSV(hurtsPath, []column[events.PlayerHurt]{
			{"tick", func(events.PlayerHurt) string { return strconv.Itoa(parser.GameState().IngameTick()) }},
			{"steamid", func(e events.PlayerHurt) string { return strconv.FormatUint(e.Player.SteamID64, 10) }},
			{"attacker", func(e events.PlayerHurt) string {
				if e.Attacker == nil {
					return ""
				}
				return strconv.FormatUint(e.Attacker.SteamID64, 10)
			}},
			{"weapon", func(e events.PlayerHurt) string { return e.WeaponString }},
			{"health_damage", func(e events.PlayerHurt) string { return strconv.Itoa(e.HealthDamage) }},
			{"armor_damage", func(e events.PlayerHurt) string { return strconv.Itoa(e.ArmorDamage) }},
			{"health", func(e events.PlayerHurt) string { return strconv.Itoa(e.Health) }},
			{"hitgroup", func(e events.PlayerHurt) string { return strconv.Itoa(int(e.HitGroup)) }},
			// Whose damage it was, for the HUD's white line at a shot that damaged an enemy (finding 54).
			{"team", func(e events.PlayerHurt) string { return strconv.Itoa(int(e.Player.Team)) }},
			{"attacker_team", func(e events.PlayerHurt) string {
				if e.Attacker == nil {
					return ""
				}
				return strconv.Itoa(int(e.Attacker.Team))
			}},
			{"gun", func(e events.PlayerHurt) string {
				if e.Weapon != nil && isGun(e.Weapon.Type) {
					return "1"
				}
				return "0"
			}},
		})
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, hurts.Close()) }()

		parser.RegisterEventHandler(func(e events.PlayerHurt) {
			if e.Player == nil || e.Player.SteamID64 == 0 || writeErr != nil {
				return
			}
			writeErr = hurts.Write(e)
			hurtRows++
		})
	}

	var fileHeader *msg.CDemoFileHeader
	parser.RegisterNetMessageHandler(func(m *msg.CDemoFileHeader) {
		fileHeader = m
	})

	warnings := map[events.WarnType]int{}
	parser.RegisterEventHandler(func(e events.ParserWarn) {
		warnings[e.Type]++
	})

	lastTick := -1
	rows := 0
	parser.RegisterEventHandler(func(events.FrameDone) {
		state := parser.GameState()
		tick := state.IngameTick()
		if tick == lastTick || tick <= 0 || writeErr != nil {
			return
		}
		lastTick = tick

		for _, player := range state.Participants().Playing() {
			row, ok := newTickRow(player, tick, parser.CurrentFrame(), state.IsFreezetimePeriod())
			if !ok {
				continue
			}
			if writeErr = out.Write(row); writeErr != nil {
				return
			}
			rows++
		}
	})

	parseErr := parser.ParseToEnd(context.Background())
	if writeErr != nil {
		return writeErr
	}
	if parseErr != nil && !errors.Is(parseErr, demoinfocs.ErrUnexpectedEndOfDemo) {
		return fmt.Errorf("parsing %s: %w", demoPath, parseErr)
	}

	// For the corpus manifest (validation/corpus.json).
	fmt.Printf("%s: map %s, protocol %d, build %d, server %q, tick rate %.0f, %d rows up to tick %d", demoPath,
		fileHeader.GetMapName(), fileHeader.GetPatchVersion(), fileHeader.GetBuildNum(), fileHeader.GetServerName(),
		parser.TickRate(), rows, lastTick)
	if commandsPath != "" {
		fmt.Printf(", %d user commands", commandRows)
	}
	if shotsPath != "" {
		fmt.Printf(", %d gun shots from m_fLastShotTime, %d weapon_fire game events (%d and %d on an empty magazine), "+
			"%d FireBullets records (%d on the tick the shooter died)",
			shotCounts["last_shot_time"], shotCounts["game_event"], shotCounts["last_shot_time dry"],
			shotCounts["game_event dry"], shotCounts["fire_bullets"], shotCounts["fire_bullets died"])
		for _, kind := range []string{"fire_bullets not a gun", "fire_bullets without a shooter",
			"fire_bullets without the weapon"} {
			if shotCounts[kind] > 0 {
				fmt.Printf(", %s: %d", kind, shotCounts[kind])
			}
		}
	}
	if roundsPath != "" {
		fmt.Printf(", %d round starts", roundRows)
	}
	if hurtsPath != "" {
		fmt.Printf(", %d player_hurt events", hurtRows)
	}
	if parseErr != nil {
		fmt.Print(" (demo ends abruptly)")
	}
	fmt.Println()
	for kind, count := range warnings {
		fmt.Printf("  parser warning %s: %d\n", warningName(kind), count)
	}

	return nil
}

// warningName names the warnings that matter for the comparison; the rest are printed by number (see events.WarnType).
func warningName(kind events.WarnType) string {
	switch kind {
	case events.WarnTypeUserCommandDeltaDecodeFailed:
		return "user command delta can't be decoded (buttons unknown until the next full command)"
	case events.WarnTypeUserCommandBaselineMissing:
		return "user command delta without a baseline (buttons unknown until the next full command)"
	case events.WarnTypeUserCommandBaselineMismatch:
		return "user command baseline mismatch"
	case events.WarnTypePacketEntitiesPanic:
		return "entity update skipped"
	case events.WarnTypeMissingItemDefinitionIndex:
		return "weapon without an item definition index"
	case events.WarnTypeMissingNetMessageDecryptionKey:
		return "encrypted net message skipped, no key (Valve servers encrypt some messages such as chat; not compared)"
	default:
		return fmt.Sprintf("type %d", kind)
	}
}

// tickRow is a player on a tick: a line of the main CSV.
type tickRow struct {
	player              *common.Player
	pawn                *sendtables.Entity
	weapon              *sendtables.Entity // the active weapon's, nil without one
	tick, frame         int
	freezetime          bool
	x, y, z, vx, vy, vz float64
	hasVelocityProperty bool
}

func newTickRow(player *common.Player, tick, frame int, freezetime bool) (tickRow, bool) {
	pawn := player.PlayerPawnEntity()
	if pawn == nil || player.SteamID64 == 0 {
		return tickRow{}, false
	}
	position, velocity := player.Position(), player.Velocity()
	row := tickRow{player: player, pawn: pawn, tick: tick, frame: frame, freezetime: freezetime,
		x: position.X, y: position.Y, z: position.Z, vx: velocity.X, vy: velocity.Y, vz: velocity.Z}
	_, row.hasVelocityProperty = pawn.PropertyValue("m_vecVelocity.m_vecX")
	if weapon := player.ActiveWeapon(); weapon != nil && weapon.Entity != nil {
		row.weapon = weapon.Entity
	}
	return row, true
}

// weaponColumn is a column of the active weapon, empty without one.
func weaponColumn(name string, value func(weapon *sendtables.Entity) string) column[tickRow] {
	return column[tickRow]{name, func(r tickRow) string {
		if r.weapon == nil {
			return ""
		}
		return value(r.weapon)
	}}
}

var tickColumns = []column[tickRow]{
	{"tick", func(r tickRow) string { return strconv.Itoa(r.tick) }},
	{"frame", func(r tickRow) string { return strconv.Itoa(r.frame) }},
	{"steamid", func(r tickRow) string { return strconv.FormatUint(r.player.SteamID64, 10) }},
	{"name", func(r tickRow) string { return r.player.Name }},
	{"team", func(r tickRow) string { return strconv.Itoa(int(r.player.Team)) }},
	{"alive", func(r tickRow) string { return boolText(r.player.IsAlive()) }},
	{"x", func(r tickRow) string { return float(r.x) }},
	{"y", func(r tickRow) string { return float(r.y) }},
	{"z", func(r tickRow) string { return float(r.z) }},
	{"vx", func(r tickRow) string { return float(r.vx) }},
	{"vy", func(r tickRow) string { return float(r.vy) }},
	{"vz", func(r tickRow) string { return float(r.vz) }},
	{"speed", func(r tickRow) string { return float(math.Hypot(r.vx, r.vy)) }},
	{"velocity_prop", func(r tickRow) string { return boolText(r.hasVelocityProperty) }},
	weaponColumn("weapon_def", func(weapon *sendtables.Entity) string {
		return propertyText(weapon, "m_iItemDefinitionIndex")
	}),
	weaponColumn("weapon_class", func(weapon *sendtables.Entity) string { return weapon.ServerClass().Name() }),
	weaponColumn("weapon_mode", func(weapon *sendtables.Entity) string { return propertyText(weapon, "m_weaponMode") }),
	{"is_scoped", func(r tickRow) string { return boolText(r.player.IsScoped()) }},
	weaponColumn("accuracy_penalty", func(weapon *sendtables.Entity) string {
		return propertyText(weapon, "m_fAccuracyPenalty")
	}),
	{"buttons", func(r tickRow) string { return strconv.FormatUint(r.player.ButtonsPressedState, 10) }},
	{"ducking", func(r tickRow) string { return boolText(r.player.IsDucking()) }},
	{"walking", func(r tickRow) string { return boolText(r.player.IsWalking()) }},
	{"freezetime", func(r tickRow) string { return boolText(r.freezetime) }},
	{"airborne", func(r tickRow) string { return boolText(r.player.IsAirborne()) }},
	// Six decimals: the modifier recovers 0.00625 a tick, and the HUD marks a hit where it drops (hud_hits.h).
	{"velocity_modifier", func(r tickRow) string { return propertyTextPrecise(r.pawn, "m_flVelocityModifier") }},
}

// propertyText formats an entity property for the CSV, empty when the entity doesn't have it.
func propertyText(entity *sendtables.Entity, name string) string {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return ""
	}

	switch v := value.Any.(type) {
	case float32:
		return float(float64(v))
	case float64:
		return float(v)
	default:
		return fmt.Sprint(v)
	}
}

// propertyTextPrecise is propertyText for a float that needs more than 3 decimals.
func propertyTextPrecise(entity *sendtables.Entity, name string) string {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return ""
	}
	if v, isFloat := value.Any.(float32); isFloat {
		return strconv.FormatFloat(float64(v), 'f', 6, 64)
	}
	return propertyText(entity, name)
}

func intValue(entity *sendtables.Entity, name string) (int64, bool) {
	if entity == nil {
		return 0, false
	}
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return 0, false
	}
	switch v := value.Any.(type) {
	case int8:
		return int64(v), true
	case int16:
		return int64(v), true
	case int32:
		return int64(v), true
	case int64:
		return v, true
	case uint8:
		return int64(v), true
	case uint16:
		return int64(v), true
	case uint32:
		return int64(v), true
	case uint64:
		return int64(v), true
	case bool:
		if v {
			return 1, true
		}
		return 0, true
	}
	return 0, false
}

// float32Text is the shortest text that reads back as the same float32.
func float32Text(v float32) string {
	return strconv.FormatFloat(float64(v), 'g', -1, 32)
}

// propertyFloat32 is a float32 property at full precision, empty when the entity doesn't have it.
func propertyFloat32(entity *sendtables.Entity, name string) string {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return ""
	}
	if v, isFloat := value.Any.(float32); isFloat {
		return float32Text(v)
	}
	return propertyText(entity, name)
}

func float(v float64) string {
	return strconv.FormatFloat(v, 'f', 3, 64)
}

func boolText(b bool) string {
	if b {
		return "1"
	}
	return "0"
}
