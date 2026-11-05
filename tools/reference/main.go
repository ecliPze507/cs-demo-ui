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
			*writeErr = shots.Write([]string{
				strconv.Itoa(shot.tick),
				strconv.FormatUint(shot.player.SteamID64, 10),
				shot.source,
				shot.weapon,
				dry,
			})
			counts[shot.source]++
			if dry == "1" {
				counts[shot.source+" dry"]++
			}
		}
		pending = pending[:0]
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
		shots, createErr := createCSV(shotsPath, []string{"tick", "steamid", "source", "weapon", "dry"})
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
		fmt.Printf(", %d gun shots from m_fLastShotTime, %d weapon_fire game events (%d and %d on an empty magazine)",
			shotCounts["last_shot_time"], shotCounts["game_event"], shotCounts["last_shot_time dry"],
			shotCounts["game_event dry"])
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

func float(v float64) string {
	return strconv.FormatFloat(v, 'f', 3, 64)
}

func boolText(b bool) string {
	if b {
		return "1"
	}
	return "0"
}
