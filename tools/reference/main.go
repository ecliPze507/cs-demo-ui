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
// bullets) and no dry clicks. Its rows carry what the comparison judges the shot by (fbHeader): the record's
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
	"strconv"

	demoinfocs "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs"
	common "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/common"
	constants "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/constants"
	events "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/events"
	msg "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/msg"
	option "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/option"
	sendtables "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/sendtables"
)

var header = []string{
	"tick", "frame", "steamid", "name", "team", "alive",
	"x", "y", "z", "vx", "vy", "vz", "speed", "velocity_prop",
	"weapon_def", "weapon_class", "weapon_mode", "is_scoped", "accuracy_penalty",
	"buttons", "ducking", "walking", "freezetime", "airborne", "velocity_modifier",
}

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

// csvFile is a buffered CSV writer on a file.
type csvFile struct {
	file     *os.File
	buffered *bufio.Writer
	*csv.Writer
}

func createCSV(path string, header []string) (*csvFile, error) {
	file, err := os.Create(path)
	if err != nil {
		return nil, err
	}
	buffered := bufio.NewWriterSize(file, 1<<20)
	out := &csvFile{file: file, buffered: buffered, Writer: csv.NewWriter(buffered)}
	if err := out.Write(header); err != nil {
		file.Close()
		return nil, err
	}
	return out, nil
}

func (f *csvFile) Close() error {
	f.Flush()
	return errors.Join(f.Error(), f.buffered.Flush(), f.file.Close())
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

// shotsHeader is the -shots CSV's; fbHeader's columns are filled on "fire_bullets" rows only.
var shotsHeader = []string{"tick", "steamid", "source", "weapon", "dry"}

// fbHeader: the FireBullets record's own values (item_def to aim_punch_yaw; NaN-free, empty when the record has no
// Extra), then the shooter's at the end of the tick before ("before") and of the shot's tick ("after"): the firing
// weapon's m_fAccuracyPenalty, on the ground (m_hGroundEntity set), FL_DUCKING (m_fFlags); the pawn's m_bIsScoped and
// the weapon's m_weaponMode on both ticks (a sniper rifle drops its scope on the tick it fires); the weapon's
// m_flRecoilIndex of the tick before (the record's recoil_index is that, or one tick's decay later when the shot
// tick's own recovery ran first, which still went by the tick before's index); the hit punch, m_pAimPunchServices.m_unpredictableBaseAngle and m_unpredictableBaseTick (counted at
// twice the tick rate) of both ticks; the shot tick's m_predictableBaseTick and m_predictableBaseTickInterpAmount (the
// shot writes that base half a tick after its attack time); "died": the pawn is dead at the end of the shot's tick;
// "pawn" and "deaths": the shooter's pawn entity index and scoreboard deaths (m_pActionTrackingServices.m_iDeaths)
// on the tick before, which tell one life from the next.
var fbHeader = []string{"item_def", "fb_mode", "inaccuracy", "spread", "recoil_index", "has_extra", "inaccuracy_move",
	"inaccuracy_air", "aim_punch_pitch", "aim_punch_yaw",
	"penalty_before", "penalty_after", "on_ground_before", "on_ground_after", "ducking_before", "ducking_after",
	"scoped_before", "weapon_mode_before", "recoil_index_before", "scoped_after", "weapon_mode_after",
	"punch_before_pitch", "punch_before_yaw", "punch_before_roll", "punch_base_tick_before",
	"punch_after_pitch", "punch_after_yaw", "punch_after_roll", "punch_base_tick_after",
	"predictable_base_tick_after", "predictable_interp_after", "died", "pawn", "deaths"}

// fireBulletsState is one tick's state of a FireBullets record's shooter, as fbHeader's "before" and "after" columns.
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
func registerShots(parser *demoinfocs.Parser, shots *csvFile, writeErr *error) map[string]int {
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
		record       []string // fbHeader from item_def to aim_punch_yaw
		before       fireBulletsState
		life         []string // pawn, deaths
	}
	var pendingFB []pendingFireBullets
	noFireBullets := make([]string, len(fbHeader))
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
			*writeErr = shots.Write(append([]string{
				strconv.Itoa(shot.tick),
				strconv.FormatUint(shot.player.SteamID64, 10),
				shot.source,
				shot.weapon,
				dry,
			}, noFireBullets...))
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
			var after fireBulletsState
			predictableTick, predictableInterp, died := "", "", ""
			if entities[shot.pawn.ID()] == shot.pawn {
				weapon := shot.weapon
				if weapon != nil && entities[weapon.ID()] != weapon {
					weapon = nil
				}
				after = readFireBulletsState(shot.pawn, weapon)
				predictableTick = propertyText(shot.pawn, "m_pAimPunchServices.m_predictableBaseTick")
				predictableInterp = propertyFloat32(shot.pawn, "m_pAimPunchServices.m_predictableBaseTickInterpAmount")
				lifeState, okLife := intValue(shot.pawn, "m_lifeState")
				health, okHealth := intValue(shot.pawn, "m_iHealth")
				died = boolText((okLife && lifeState != 0) || (okHealth && health <= 0))
			}
			b := shot.before
			row := []string{strconv.Itoa(shot.tick), strconv.FormatUint(shot.player.SteamID64, 10), "fire_bullets",
				shot.weaponName, "0"}
			row = append(row, shot.record...)
			row = append(row, b.penalty, after.penalty, b.onGround, after.onGround, b.ducking, after.ducking, b.scoped,
				b.weaponMode, b.recoilIndex, after.scoped, after.weaponMode)
			row = append(row, b.punch[:]...)
			row = append(row, b.punchBaseTick)
			row = append(row, after.punch[:]...)
			row = append(row, after.punchBaseTick, predictableTick, predictableInterp, died)
			row = append(row, shot.life...)
			*writeErr = shots.Write(row)
			counts["fire_bullets"]++
			if died == "1" {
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
		record := []string{strconv.FormatInt(def, 10), strconv.Itoa(int(m.GetMode())), float32Text(m.GetInaccuracy()),
			float32Text(m.GetSpread()), float32Text(m.GetRecoilIndex())}
		if extra := m.GetExtra(); extra != nil {
			punch := extra.GetAimPunch()
			record = append(record, "1", float32Text(extra.GetInaccuracyMove()), float32Text(extra.GetInaccuracyAir()),
				float32Text(punch.GetX()), float32Text(punch.GetY()))
		} else {
			record = append(record, "0", "", "", "", "")
		}
		weapon := firingWeapon(player, def)
		if weapon == nil {
			counts["fire_bullets without the weapon"]++
		}
		deaths := ""
		if n, ok := intValue(player.Entity, "m_pActionTrackingServices.m_iDeaths"); ok {
			deaths = strconv.FormatInt(n, 10)
		}
		pendingFB = append(pendingFB, pendingFireBullets{tick: parser.GameState().IngameTick(), player: player,
			pawn: pawn, weapon: weapon, weaponName: equipment.String(), record: record,
			before: readFireBulletsState(pawn, weapon), life: []string{strconv.Itoa(pawn.ID()), deaths}})
	})
	return counts
}

func run(demoPath, outPath, commandsPath, shotsPath, roundsPath, hurtsPath string) (err error) {
	in, err := os.Open(demoPath)
	if err != nil {
		return err
	}
	defer in.Close()

	out, err := createCSV(outPath, header)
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
		commands, createErr := createCSV(commandsPath,
			[]string{"tick", "steamid", "server_tick_executed", "cmd_number", "client_tick", "buttons"})
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, commands.Close()) }()

		parser.RegisterEventHandler(func(e events.UserCmd) {
			if e.Player == nil || e.Player.SteamID64 == 0 || e.Command == nil || writeErr != nil {
				return
			}
			writeErr = commands.Write([]string{
				strconv.Itoa(parser.GameState().IngameTick()),
				strconv.FormatUint(e.Player.SteamID64, 10),
				strconv.Itoa(int(e.ServerTickExecuted)),
				strconv.Itoa(int(e.CommandNumber)),
				strconv.Itoa(int(e.ClientTick)),
				strconv.FormatUint(e.Command.GetBase().GetButtonsPb().GetButtonstate1(), 10),
			})
			commandRows++
		})
	}

	var shotCounts map[string]int
	if shotsPath != "" {
		shots, createErr := createCSV(shotsPath, append(append([]string{}, shotsHeader...), fbHeader...))
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, shots.Close()) }()
		shotCounts = registerShots(parser, shots, &writeErr)
	}

	roundRows := 0
	if roundsPath != "" {
		rounds, createErr := createCSV(roundsPath, []string{"tick", "total_rounds_played", "warmup"})
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, rounds.Close()) }()

		parser.RegisterEventHandler(func(events.RoundStart) {
			if writeErr != nil {
				return
			}
			state := parser.GameState()
			writeErr = rounds.Write([]string{
				strconv.Itoa(state.IngameTick()),
				strconv.Itoa(state.TotalRoundsPlayed()),
				strconv.FormatBool(state.IsWarmupPeriod()),
			})
			roundRows++
		})
	}

	hurtRows := 0
	if hurtsPath != "" {
		hurts, createErr := createCSV(hurtsPath, []string{"tick", "steamid", "attacker", "weapon", "health_damage",
			"armor_damage", "health", "hitgroup"})
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, hurts.Close()) }()

		parser.RegisterEventHandler(func(e events.PlayerHurt) {
			if e.Player == nil || e.Player.SteamID64 == 0 || writeErr != nil {
				return
			}
			attacker := ""
			if e.Attacker != nil {
				attacker = strconv.FormatUint(e.Attacker.SteamID64, 10)
			}
			writeErr = hurts.Write([]string{
				strconv.Itoa(parser.GameState().IngameTick()),
				strconv.FormatUint(e.Player.SteamID64, 10),
				attacker,
				e.WeaponString,
				strconv.Itoa(e.HealthDamage),
				strconv.Itoa(e.ArmorDamage),
				strconv.Itoa(e.Health),
				strconv.Itoa(int(e.HitGroup)),
			})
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
			row, ok := playerRow(player, tick, parser.CurrentFrame(), state.IsFreezetimePeriod())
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

func playerRow(player *common.Player, tick, frame int, freezetime bool) ([]string, bool) {
	pawn := player.PlayerPawnEntity()
	if pawn == nil || player.SteamID64 == 0 {
		return nil, false
	}

	position := player.Position()
	velocity := player.Velocity()
	_, hasVelocityProp := pawn.PropertyValue("m_vecVelocity.m_vecX")

	weaponDef, weaponClass, weaponMode, accuracyPenalty := "", "", "", ""
	if weapon := player.ActiveWeapon(); weapon != nil && weapon.Entity != nil {
		entity := weapon.Entity
		weaponClass = entity.ServerClass().Name()
		weaponDef = propertyText(entity, "m_iItemDefinitionIndex")
		weaponMode = propertyText(entity, "m_weaponMode")
		accuracyPenalty = propertyText(entity, "m_fAccuracyPenalty")
	}

	return []string{
		strconv.Itoa(tick),
		strconv.Itoa(frame),
		strconv.FormatUint(player.SteamID64, 10),
		player.Name,
		strconv.Itoa(int(player.Team)),
		boolText(player.IsAlive()),
		float(position.X), float(position.Y), float(position.Z),
		float(velocity.X), float(velocity.Y), float(velocity.Z),
		float(math.Hypot(velocity.X, velocity.Y)),
		boolText(hasVelocityProp),
		weaponDef, weaponClass, weaponMode,
		boolText(player.IsScoped()),
		accuracyPenalty,
		strconv.FormatUint(player.ButtonsPressedState, 10),
		boolText(player.IsDucking()),
		boolText(player.IsWalking()),
		boolText(freezetime),
		boolText(player.IsAirborne()),
		// Six decimals: the modifier recovers 0.00625 a tick, and the HUD marks a hit where it drops (hud_hits.h).
		propertyTextPrecise(pawn, "m_flVelocityModifier"),
	}, true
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

// intValue reads an integer or boolean property, whatever its decoded type.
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
