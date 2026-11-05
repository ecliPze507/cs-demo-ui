// Command history reads a CS2 demo and writes every player's state on every demo tick to a history file (.hudhist,
// see format.go) for the HUD. After a seek, or a switch of player, the plugin fills the graph's last seconds from it
// instead of starting it empty (docs/history.md).
//
//	go run . -demo match.dem -out match.hudhist [-csv match.history.csv]
//
// It reads the same fields the plugin reads from the game, so the graph drawn from the file matches the one drawn
// while watching: the pawn's networked velocity (the demo's m_vecVelocity, which the game decodes into the
// m_vecServerVelocity the plugin reads), m_hGroundEntity, m_lifeState and m_bIsScoped, the active weapon's item
// definition index and m_weaponMode, the pawn's FL_DUCKING (m_fFlags), the keys of the user command the server ran on
// the tick, and whether the pawn's
// m_flVelocityModifier dropped since the tick before (a hit, hud_hits.h in the plugin). The plugin turns
// those into speed, limit and colours with its own code, so the HUD's rules live in one place. Shots are the server's weapon_fire game
// events, or the weapons' m_fLastShotTime changes when a demo has no such events, without clicks on an empty
// magazine, as in tools/reference.
//
// The file is written to <out>.partial and renamed to <out> once complete, so the plugin never reads half a file.
package main

import (
	"context"
	"encoding/csv"
	"errors"
	"flag"
	"fmt"
	"math"
	"os"
	"sort"
	"strconv"
	"time"

	demoinfocs "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs"
	common "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/common"
	constants "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/constants"
	events "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/events"
	msg "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/msg"
	sendtables "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/sendtables"
)

func main() {
	demoPath := flag.String("demo", "", "CS2 demo (.dem) to read")
	outPath := flag.String("out", "", "history file to write")
	csvPath := flag.String("csv", "", "also write the records as CSV, for checking")
	props := flag.Bool("props", false, "print the property names of the first pawn and weapon found, then stop")
	flag.Parse()
	if *demoPath == "" || (*outPath == "" && !*props) {
		flag.Usage()
		os.Exit(2)
	}

	if err := run(*demoPath, *outPath, *csvPath, *props); err != nil {
		fmt.Fprintln(os.Stderr, "history:", err)
		os.Exit(1)
	}
}

// Bots have no Steam ID, so they're told apart by their controller, as in the plugin (PlayerKey in hud_state.cpp).
func playerKey(steamID uint64, controllerIndex int) uint64 {
	if steamID != 0 {
		return steamID
	}
	return 0xB0700000000 | uint64(controllerIndex)
}

type track struct {
	entry   playerEntry
	records []record // by tick - firstTick
	// Shots by tick - firstTick, from each source; the file takes one.
	gameEventShots []uint8
	lastShotShots  []uint8
	hasButtons     bool
	// The velocity modifier on the last tick read, for the hit flag: a drop since the tick before.
	hasModifier  bool
	modifier     float32
	modifierTick int
	modifierPawn uint16
}

type collector struct {
	parser    *demoinfocs.Parser
	firstTick int
	lastTick  int
	tracks    map[uint64]*track
	order     []uint64
	frames    int
	// Gun shots seen during the current frame, written once the frame's magazines are known (dry clicks).
	pending []pendingShot
	// Each player's active weapon's magazine at the end of the previous frame.
	lastClip map[uint64]int
	counts   map[string]int
	// A round's freeze time has ended outside warmup (recordInMatch).
	isMatchStarted bool
}

type pendingShot struct {
	tick   int
	player *common.Player
	source string
}

func (c *collector) trackOf(player *common.Player) *track {
	key := playerKey(player.SteamID64, player.EntityID)
	t := c.tracks[key]
	if t == nil {
		t = &track{entry: playerEntry{steamID: player.SteamID64, controllerIndex: uint32(player.EntityID), name: player.Name}}
		c.tracks[key] = t
		c.order = append(c.order, key)
	}
	return t
}

// index makes room for tick in the track and returns its slot.
func (t *track) index(tick, firstTick int) int {
	i := tick - firstTick
	for len(t.records) <= i {
		t.records = append(t.records, record{})
		t.gameEventShots = append(t.gameEventShots, 0)
		t.lastShotShots = append(t.lastShotShots, 0)
	}
	return i
}

func floatProperty(entity *sendtables.Entity, name string) (float32, bool) {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return 0, false
	}
	switch v := value.Any.(type) {
	case float32:
		return v, true
	case float64:
		return float32(v), true
	}
	return 0, false
}

func intProperty(entity *sendtables.Entity, name string) (int64, bool) {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return 0, false
	}
	switch v := value.Any.(type) {
	case int32:
		return int64(v), true
	case int64:
		return v, true
	case uint32:
		return int64(v), true
	case uint64:
		return int64(v), true
	case uint8:
		return int64(v), true
	case uint16:
		return int64(v), true
	case int8:
		return int64(v), true
	case int16:
		return int64(v), true
	case bool:
		if v {
			return 1, true
		}
		return 0, true
	}
	return 0, false
}

func boolProperty(entity *sendtables.Entity, name string) (bool, bool) {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return false, false
	}
	if v, isBool := value.Any.(bool); isBool {
		return v, true
	}
	n, isInt := intProperty(entity, name)
	return n != 0, isInt
}

// recordOf reads one player's state, as the plugin's ReadPawn and ReadWeaponAt do.
func recordOf(player *common.Player, hasButtons bool) record {
	var r record
	pawn := player.PlayerPawnEntity()
	if pawn == nil {
		return r
	}
	r.flags |= recordPresent
	if pawn.ID() > 0 && pawn.ID() <= math.MaxUint16 {
		r.pawnIndex = uint16(pawn.ID())
	}

	lifeState, ok := intProperty(pawn, "m_lifeState")
	if (ok && lifeState == 0) || (!ok && player.IsAlive()) {
		r.flags |= recordAlive
	}

	vx, okX := floatProperty(pawn, "m_vecVelocity.m_vecX")
	vy, okY := floatProperty(pawn, "m_vecVelocity.m_vecY")
	if okX && okY {
		r.vx, r.vy = vx, vy
		r.flags |= recordHasVelocity
	}

	if ground, ok := pawn.PropertyValue("m_hGroundEntity"); ok && ground.Any != nil {
		r.onGround = triOf(ground.Handle() != constants.InvalidEntityHandleSource2, true)
	}
	if scoped, ok := boolProperty(pawn, "m_bIsScoped"); ok {
		r.isScoped = triOf(scoped, true)
	}
	// FL_DUCKING, which the game times a gun's recovery by (ReadIsCrouched in the plugin).
	if flags, ok := intProperty(pawn, "m_fFlags"); ok {
		r.isCrouched = triOf(flags&flDucking != 0, true)
	}

	if weapon := player.ActiveWeapon(); weapon != nil && weapon.Entity != nil {
		def, ok := intProperty(weapon.Entity, "m_iItemDefinitionIndex")
		if !ok {
			def, ok = intProperty(weapon.Entity, "m_AttributeManager.m_Item.m_iItemDefinitionIndex")
		}
		if ok && def > 0 && def <= math.MaxUint16 {
			r.itemDef = uint16(def)
		}
		// The plugin takes m_weaponMode only when it's 0 or 1 (ReadWeaponAt).
		if mode, ok := intProperty(weapon.Entity, "m_weaponMode"); ok && (mode == 0 || mode == 1) {
			r.weaponMode = triOf(mode == 1, true)
		}
	}

	if hasButtons {
		r.buttons = player.ButtonsPressedState
		r.flags |= recordHasButtons
	}
	return r
}

// isGun says whether a shot with this equipment counts: guns only, as in the plugin and tools/reference.
func isGun(equipment common.EquipmentType) bool {
	switch equipment.Class() {
	case common.EqClassPistols, common.EqClassSMG, common.EqClassHeavy, common.EqClassRifle:
		return true
	default:
		return false
	}
}

func clipOf(player *common.Player) (int, bool) {
	weapon := player.ActiveWeapon()
	if weapon == nil || weapon.Entity == nil {
		return 0, false
	}
	return weapon.AmmoInMagazine(), true
}

func (c *collector) onFrameDone() {
	c.frames++
	state := c.parser.GameState()

	// The frame's shots, on the tick they were seen, unless the magazine was empty before and after (a dry click).
	for _, shot := range c.pending {
		key := playerKey(shot.player.SteamID64, shot.player.EntityID)
		before, seen := c.lastClip[key]
		now, ok := clipOf(shot.player)
		if seen && ok && before == 0 && now == 0 {
			c.counts[shot.source+" dry"]++
			continue
		}
		if c.firstTick < 0 || shot.tick < c.firstTick {
			continue
		}
		t := c.trackOf(shot.player)
		i := t.index(shot.tick, c.firstTick)
		counts := t.lastShotShots
		if shot.source == "game_event" {
			counts = t.gameEventShots
		}
		if counts[i] < math.MaxUint8 {
			counts[i]++
		}
		c.counts[shot.source]++
	}
	c.pending = c.pending[:0]

	tick := state.IngameTick()
	if tick > 0 && tick != c.lastTick {
		if c.firstTick < 0 {
			c.firstTick = tick
		}
		if tick > c.lastTick {
			c.lastTick = tick
		}
		for _, player := range state.Participants().Playing() {
			if player == nil || (player.SteamID64 == 0 && !player.IsBot) {
				continue
			}
			t := c.trackOf(player)
			i := t.index(tick, c.firstTick)
			r := recordOf(player, t.hasButtons)
			t.noteModifier(player, tick, &r)
			if c.isMatchStarted && !state.IsWarmupPeriod() {
				r.flags |= recordInMatch
			}
			t.records[i] = r
			if player.Name != "" {
				t.entry.name = player.Name
			}
		}
	}

	for _, player := range state.Participants().Playing() {
		key := playerKey(player.SteamID64, player.EntityID)
		if clip, ok := clipOf(player); ok {
			c.lastClip[key] = clip
		} else {
			delete(c.lastClip, key)
		}
	}
}

// noteModifier sets the record's hit flags from the pawn's m_flVelocityModifier and the one of the tick before, as the
// plugin's HudHitDetector does live: a hit is a drop of more than hitMinDrop, alive on both ticks, same pawn.
func (t *track) noteModifier(player *common.Player, tick int, r *record) {
	pawn := player.PlayerPawnEntity()
	modifier, ok := float32(0), false
	if pawn != nil && r.flags&recordAlive != 0 {
		modifier, ok = floatProperty(pawn, "m_flVelocityModifier")
	}
	if !ok {
		t.hasModifier = false
		return
	}
	if t.hasModifier && t.modifierTick == tick-1 && t.modifierPawn == r.pawnIndex {
		r.flags |= recordHasModifier
		if modifier < t.modifier-hitMinDrop {
			r.flags |= recordHit
		}
	}
	t.hasModifier, t.modifier, t.modifierTick, t.modifierPawn = true, modifier, tick, r.pawnIndex
}

func printProperties(parser *demoinfocs.Parser) bool {
	for _, player := range parser.GameState().Participants().Playing() {
		pawn := player.PlayerPawnEntity()
		weapon := player.ActiveWeapon()
		if pawn == nil || weapon == nil || weapon.Entity == nil {
			continue
		}
		for _, entity := range []*sendtables.Entity{pawn, weapon.Entity} {
			fmt.Printf("%s (%d):\n", entity.ServerClass().Name(), entity.ID())
			names := []string{}
			for _, prop := range entity.Properties() {
				names = append(names, prop.Name())
			}
			sort.Strings(names)
			for _, name := range names {
				value, _ := entity.PropertyValue(name)
				fmt.Printf("  %s = %v\n", name, value.Any)
			}
		}
		return true
	}
	return false
}

func run(demoPath, outPath, csvPath string, props bool) (err error) {
	started := time.Now()
	in, err := os.Open(demoPath)
	if err != nil {
		return err
	}
	defer in.Close()
	info, err := in.Stat()
	if err != nil {
		return err
	}

	parser := demoinfocs.NewParser(in)
	defer parser.Close()

	c := &collector{parser: parser, firstTick: -1, lastTick: -1, tracks: map[uint64]*track{}, lastClip: map[uint64]int{},
		counts: map[string]int{}}

	if props {
		ctx, cancel := context.WithCancel(context.Background())
		defer cancel()
		done := false
		parser.RegisterEventHandler(func(events.FrameDone) {
			if !done && parser.GameState().IngameTick() > 2000 {
				done = printProperties(parser)
				if done {
					cancel()
				}
			}
		})
		if err := parser.ParseToEnd(ctx); err != nil && !done {
			return err
		}
		return nil
	}

	parser.RegisterEventHandler(func(e events.PlayerButtonsStateUpdate) {
		if e.Player != nil {
			c.trackOf(e.Player).hasButtons = true
		}
	})
	parser.RegisterEventHandler(func(e events.WeaponFire) {
		if e.Shooter != nil && e.Weapon != nil && isGun(e.Weapon.Type) {
			c.pending = append(c.pending, pendingShot{parser.GameState().IngameTick(), e.Shooter, "last_shot_time"})
		}
	})
	parser.RegisterEventHandler(func(e events.GenericGameEvent) {
		if e.Name != "weapon_fire" {
			return
		}
		if !isGun(common.MapEquipment(e.Data["weapon"].GetValString())) {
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
		if player != nil {
			c.pending = append(c.pending, pendingShot{parser.GameState().IngameTick(), player, "game_event"})
		}
	})

	var fileHeaderMessage *msg.CDemoFileHeader
	parser.RegisterNetMessageHandler(func(m *msg.CDemoFileHeader) { fileHeaderMessage = m })
	// The match starts with the first round outside warmup, as the shot report counts it (tools/shotreport).
	parser.RegisterEventHandler(func(events.RoundFreezetimeEnd) {
		if !parser.GameState().IsWarmupPeriod() {
			c.isMatchStarted = true
		}
	})
	parser.RegisterEventHandler(func(events.FrameDone) { c.onFrameDone() })

	parseErr := parser.ParseToEnd(context.Background())
	if parseErr != nil && !errors.Is(parseErr, demoinfocs.ErrUnexpectedEndOfDemo) {
		return fmt.Errorf("parsing %s: %w", demoPath, parseErr)
	}
	if c.firstTick < 0 {
		return fmt.Errorf("%s has no ticks with players", demoPath)
	}

	header := fileHeader{
		firstTick: int32(c.firstTick),
		tickCount: int32(c.lastTick - c.firstTick + 1),
		demoSize:  uint64(info.Size()),
	}
	if rate := parser.TickRate(); rate > 0 {
		header.tickInterval = float32(1 / rate)
	}
	if fileHeaderMessage != nil {
		header.mapName = fileHeaderMessage.GetMapName()
	}
	useGameEvents := c.counts["game_event"] > 0
	if useGameEvents {
		header.flags |= flagShotsFromGameEvents
	}

	players := make([]playerEntry, 0, len(c.order))
	rows := make([][]record, 0, len(c.order))
	for _, key := range c.order {
		t := c.tracks[key]
		t.index(c.lastTick, c.firstTick)
		shots := t.lastShotShots
		if useGameEvents {
			shots = t.gameEventShots
		}
		for i := range t.records {
			t.records[i].shots = shots[i]
		}
		players = append(players, t.entry)
		rows = append(rows, t.records)
	}
	header.playerCount = uint32(len(players))

	partial := outPath + ".partial"
	out, err := os.Create(partial)
	if err != nil {
		return err
	}
	writeErr := writeFile(out, header, players, rows)
	if closeErr := out.Close(); writeErr == nil {
		writeErr = closeErr
	}
	if writeErr != nil {
		os.Remove(partial)
		return writeErr
	}
	if csvPath != "" {
		if err := writeCSV(csvPath, header, players, rows); err != nil {
			os.Remove(partial)
			return err
		}
	}
	if err := os.Rename(partial, outPath); err != nil {
		os.Remove(partial)
		return err
	}

	source := "m_fLastShotTime"
	if useGameEvents {
		source = "weapon_fire game events"
	}
	fmt.Printf("%s: map %s, %d players, ticks %d to %d, %d shots from %s (%d dry clicks left out), %.1f s\n",
		demoPath, header.mapName, len(players), c.firstTick, c.lastTick, c.counts["game_event"]*boolInt(useGameEvents)+
			c.counts["last_shot_time"]*boolInt(!useGameEvents), source, c.counts["game_event dry"]*boolInt(useGameEvents)+
			c.counts["last_shot_time dry"]*boolInt(!useGameEvents), time.Since(started).Seconds())
	if parseErr != nil {
		fmt.Println("  the demo ends abruptly")
	}
	return nil
}

func boolInt(b bool) int {
	if b {
		return 1
	}
	return 0
}

func writeCSV(path string, header fileHeader, players []playerEntry, rows [][]record) error {
	file, err := os.Create(path)
	if err != nil {
		return err
	}
	w := csv.NewWriter(file)
	w.Write([]string{"tick", "steamid", "controller", "present", "alive", "has_velocity", "vx", "vy", "speed",
		"has_buttons", "buttons", "item_def", "pawn", "on_ground", "scoped", "weapon_mode", "shots", "has_modifier", "hit", "in_match",
		"crouched"})
	tri := func(t triState) string {
		switch t {
		case yes:
			return "1"
		case no:
			return "0"
		}
		return "-1"
	}
	flag := func(r record, bit uint8) string { return strconv.Itoa(boolInt(r.flags&bit != 0)) }
	for p, row := range rows {
		for i, r := range row {
			if r.flags&recordPresent == 0 {
				continue
			}
			speed := math.Sqrt(float64(r.vx*r.vx + r.vy*r.vy))
			w.Write([]string{
				strconv.Itoa(int(header.firstTick) + i), strconv.FormatUint(players[p].steamID, 10),
				strconv.Itoa(int(players[p].controllerIndex)), "1", flag(r, recordAlive), flag(r, recordHasVelocity),
				strconv.FormatFloat(float64(r.vx), 'f', 4, 32), strconv.FormatFloat(float64(r.vy), 'f', 4, 32),
				strconv.FormatFloat(float64(float32(speed)), 'f', 4, 32), flag(r, recordHasButtons),
				strconv.FormatUint(r.buttons, 10), strconv.Itoa(int(r.itemDef)), strconv.Itoa(int(r.pawnIndex)),
				tri(r.onGround), tri(r.isScoped), tri(r.weaponMode), strconv.Itoa(int(r.shots)),
				flag(r, recordHasModifier), flag(r, recordHit), flag(r, recordInMatch), tri(r.isCrouched),
			})
		}
	}
	w.Flush()
	return errors.Join(w.Error(), file.Close())
}
