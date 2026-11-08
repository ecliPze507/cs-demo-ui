// Command history reads a CS2 demo and writes every player's state on every demo tick to a history file (.hudhist,
// see format.go) for the HUD. After a seek, or a switch of player, the plugin fills the graph's last seconds from it
// instead of starting it empty (docs/history.md).
//
//	go run . -demo match.dem -out match.hudhist [-csv match.history.csv]
//	go run . -demo match.dem -repair-to playable.dem
//
// The second writes a copy of a demo that crashes CS2 as it is, with the cause moved (repair.go), for the launcher to
// play instead. It exits with 3 and writes nothing when the demo plays as it is.
//
// It reads the same fields the plugin reads from the game, so the graph drawn from the file matches the one drawn
// while watching: the pawn's networked velocity (the demo's m_vecVelocity, which the game decodes into the
// m_vecServerVelocity the plugin reads), m_hGroundEntity, m_lifeState and m_bIsScoped, the active weapon's item
// definition index and m_weaponMode, the pawn's FL_DUCKING (m_fFlags), the keys of the user command the server ran on
// the tick, and whether the pawn's m_flVelocityModifier dropped since the tick before (a hit, hud_hits.h in the
// plugin). The plugin turns those into speed, limit and colours with its own code, so the HUD's rules live in one
// place.
//
// Shots are the game's own record of each one, the server's FireBullets temp entity (CMsgTEFireBullets), on the tick
// it arrived with: one per trigger pull, the shooter from its pawn handle, so shots fired on the tick the shooter died
// and a Glock burst's second and third bullets count, and clicks on an empty magazine don't. The shot table after the
// records keeps each record with the shooter's fields the HUD's rules judge it by (format.go). A demo without any
// takes the server's weapon_fire game events, or the weapons' m_fLastShotTime changes when it has no such events,
// without clicks on an empty magazine, as in tools/reference, and has no shot table.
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
	"slices"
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
	repairPath := flag.String("repair-to", "", "instead: write a copy of the demo that CS2 can play, if it crashes "+
		"CS2 as it is (repair.go); exit code 3 when it plays as it is")
	flag.Parse()
	if *demoPath != "" && *repairPath != "" && *outPath == "" {
		started := time.Now()
		err := repairDemo(*demoPath, *repairPath)
		if errors.Is(err, errNoRepair) {
			os.Exit(3)
		}
		if err != nil {
			fmt.Fprintln(os.Stderr, "history: repair:", err)
			os.Exit(1)
		}
		fmt.Printf("%s: wrote %s with the first full packet's %s table moved to the saved string tables, %.1f s\n",
			*demoPath, *repairPath, repairedTable, time.Since(started).Seconds())
		return
	}
	if *demoPath == "" || *outPath == "" || *repairPath != "" {
		flag.Usage()
		os.Exit(2)
	}

	if err := run(*demoPath, *outPath, *csvPath); err != nil {
		fmt.Fprintln(os.Stderr, "history:", err)
		os.Exit(1)
	}
}

// botKeyBase: bots have no Steam ID, so they're told apart by their controller, as in the plugin
// (kHudBotKeyMark, hud_player_key.h).
const botKeyBase = 0xB0700000000

func playerKey(player *common.Player) uint64 {
	if player.SteamID64 != 0 {
		return player.SteamID64
	}
	return botKeyBase | uint64(player.EntityID)
}

func hasIdentity(player *common.Player) bool {
	return player.SteamID64 != 0 || player.IsBot
}

// shotSource is where a demo's shots come from. The file takes the first of these the demo has.
type shotSource int

const (
	fromFireBullets  shotSource = iota // the game's FireBullets records
	fromGameEvents                     // the server's weapon_fire game events
	fromLastShotTime                   // the weapons' m_fLastShotTime changes
	shotSourceCount
)

type track struct {
	entry      playerEntry
	records    []record                 // by tick - firstTick
	shots      [shotSourceCount][]uint8 // by tick - firstTick
	hasButtons bool
	// The velocity modifier on the last tick read, for the hit flag: a drop since the tick before.
	hasModifier  bool
	modifier     float32
	modifierTick int
	modifierPawn uint16
	// The hit punch's base tick on the last tick read, for the kick table (notePunch), and the kicks so far.
	hasPunch  bool
	punchBase int64
	punchPawn uint16
	kicks     []kickEntry
}

type collector struct {
	parser    *demoinfocs.Parser
	firstTick int
	lastTick  int
	tracks    map[uint64]*track
	order     []uint64
	// Gun shots seen during the current frame, written once the frame's magazines are known (dry clicks).
	pending []pendingShot
	// Each player's active weapon's magazine at the end of the previous frame.
	lastClip map[uint64]int
	// The weapon_fire and m_fLastShotTime shots kept, and the dry clicks left out.
	fired, dry [shotSourceCount]int
	counts     map[string]int
	// A round's freeze time has ended outside warmup (recordInMatch).
	isMatchStarted bool
	// FireBullets records that arrived during the current frame, finished once its entity update is in; then every
	// finished one, in arrival order.
	pendingFireBullets []pendingFireBullets
	fireBullets        []firedShot
	// Deaths (player_death) in the order the game reported them, and the round's facts they need: the tick its freeze
	// time ended (-1 before that) and whether the bomb is down.
	kills         []collectedKill
	freezeEndTick int
	isBombPlanted bool
	// Gun damage (player_hurt) in the order the game reported it, for the shots that connected (matchHurts).
	hurts []collectedHurt
}

// collectedHurt is a gun's player_hurt: its tick, the attacker's playerKey, and whether it took health from an enemy
// (not a teammate, not the attacker). The game also reports hits that do no damage (a bullet with nothing left after a
// wall: 4 in the 15 demos); the shot report doesn't count those as hits, nor does this.
type collectedHurt struct {
	tick         int
	attacker     uint64
	damagesEnemy bool
}

// hurtWindow: a hurt goes to its attacker's shot on its tick or up to this many ticks before it, as the shot report
// gives them (tools/shotreport matchHits). In its 15 demos every one of 7,319 gun hurts was on its shot's tick.
const hurtWindow = 2

// matchHurts marks the shots that damaged an enemy (shotHitsEnemy): each gun's player_hurt goes to its attacker's
// latest shot on its tick or up to hurtWindow ticks before, else to one the tick after, as the shot report does.
// Returns how many hurts found no shot.
func matchHurts(shots []firedShot, hurts []collectedHurt) (unmatched int) {
	tickOf := func(i int) int { return int(shots[i].entry.tick) }
	byPlayer := map[uint64][]int{}
	for i, s := range shots {
		byPlayer[s.key] = append(byPlayer[s.key], i)
	}
	for _, own := range byPlayer {
		sort.SliceStable(own, func(a, b int) bool { return tickOf(own[a]) < tickOf(own[b]) })
	}
	for _, h := range hurts {
		own := byPlayer[h.attacker]
		i := sort.Search(len(own), func(i int) bool { return tickOf(own[i]) > h.tick }) - 1
		best := -1
		if i >= 0 && h.tick-tickOf(own[i]) <= hurtWindow {
			best = own[i]
		} else if i+1 < len(own) && tickOf(own[i+1])-h.tick <= 1 {
			best = own[i+1]
		}
		if best < 0 {
			unmatched++
			continue
		}
		if h.damagesEnemy {
			shots[best].entry.flags |= shotHitsEnemy
		}
	}
	return unmatched
}

// collectedKill is a kill entry with its players as playerKeys (0 none), numbered once the player table is made.
type collectedKill struct {
	killer, victim, assister uint64
	entry                    killEntry
}

type pendingShot struct {
	tick   int
	player *common.Player
	source shotSource
}

// pendingFireBullets is a FireBullets record read on arrival, with the shooter's state of the tick before (the record
// comes in the shot tick's packet, ahead of its entity update), waiting for the state after the shot.
type pendingFireBullets struct {
	key    uint64 // the shooter's playerKey
	pawn   *sendtables.Entity
	weapon *sendtables.Entity // the firing weapon, nil if not found
	entry  shotEntry
	// m_unpredictableBaseTick / 2 of the tick before, NaN unknown.
	punchBaseBefore float64
}

type firedShot struct {
	key   uint64
	entry shotEntry
}

// handleIndexMask takes the entity index out of an entity handle.
const handleIndexMask = 1<<14 - 1

func (c *collector) trackOf(player *common.Player) *track {
	key := playerKey(player)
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
		for source := range t.shots {
			t.shots[source] = append(t.shots[source], 0)
		}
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

// angleProperty reads a QAngle property (pitch, yaw, roll).
func angleProperty(entity *sendtables.Entity, name string) ([3]float32, bool) {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return [3]float32{}, false
	}
	v, ok := value.Any.([3]float32)
	return v, ok
}

func itemDefOf(entity *sendtables.Entity) (int64, bool) {
	def, ok := intProperty(entity, "m_iItemDefinitionIndex")
	if !ok {
		def, ok = intProperty(entity, "m_AttributeManager.m_Item.m_iItemDefinitionIndex")
	}
	return def, ok
}

// recordOf reads one player's state, as the plugin's HudReadPawn and HudReadWeaponAt do (hud_game_read.cpp).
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
	// FL_DUCKING, which the game times a gun's recovery by (HudReadIsCrouched in the plugin).
	if flags, ok := intProperty(pawn, "m_fFlags"); ok {
		r.isCrouched = triOf(flags&flDucking != 0, true)
	}

	if weapon := player.ActiveWeapon(); weapon != nil && weapon.Entity != nil {
		def, ok := itemDefOf(weapon.Entity)
		if ok && def > 0 && def <= math.MaxUint16 {
			r.itemDef = uint16(def)
		}
		// The plugin takes m_weaponMode only when it's 0 or 1 (HudReadWeaponMode).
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

// isFireBulletsGun says whether a FireBullets record with this item definition is a gun shot. Only guns send one
// (no knife, Zeus or grenade in 48,850 corpus records); a definition the parser doesn't know counts, so a gun newer
// than the parser isn't lost.
func isFireBulletsGun(def uint32) bool {
	equipment := common.EquipmentIndexMapping[uint64(def)]
	return isGun(equipment) || equipment.Class() == common.EqClassUnknown
}

// onFireBullets takes the game's record of a gun shot. It arrives in the packet of the shot's tick ahead of that tick's
// entity update, so the shooter's entities still hold the tick before: the firing penalty and the hit punch the shot
// started from.
func (c *collector) onFireBullets(m *msg.CMsgTEFireBullets) {
	state := c.parser.GameState()
	def := m.GetItemDefIndex()
	if !isFireBulletsGun(def) || def > math.MaxUint16 {
		c.counts["fire_bullets not a gun"]++
		return
	}
	// The shooter from the record's pawn handle, which a pawn still holds on the tick its player dies.
	player := state.Participants().FindByPawnHandle(uint64(m.GetPlayer()))
	pawn := player.PlayerPawnEntity()
	if player == nil || pawn == nil || pawn.ID() != int(m.GetPlayer()&handleIndexMask) || !hasIdentity(player) {
		c.counts["fire_bullets without a shooter"]++
		return
	}

	e := shotEntry{
		tick: int32(state.IngameTick()), itemDef: uint16(def),
		inaccuracy: m.GetInaccuracy(), spread: m.GetSpread(), recoilIndexBefore: unknownFloat,
		inaccuracyMove: unknownFloat, inaccuracyAir: unknownFloat, penaltyBefore: unknownFloat, penaltyAfter: unknownFloat,
		punchBefore: [3]float32{unknownFloat, unknownFloat, unknownFloat}, punchSinceBefore: unknownFloat,
		punchAfter: [3]float32{unknownFloat, unknownFloat, unknownFloat}, punchSinceAfter: unknownFloat,
		aimPunchPitch: unknownFloat, aimPunchYaw: unknownFloat,
	}
	if m.GetMode() == 1 {
		e.flags |= shotModeSecondary
	}
	if extra := m.GetExtra(); extra != nil {
		e.flags |= shotHasExtra
		e.inaccuracyMove, e.inaccuracyAir = extra.GetInaccuracyMove(), extra.GetInaccuracyAir()
		if punch := extra.GetAimPunch(); punch != nil {
			e.aimPunchPitch, e.aimPunchYaw = punch.GetX(), punch.GetY()
		}
	}

	weapon := firingWeapon(player, def)
	if weapon != nil {
		if penalty, ok := floatProperty(weapon, "m_fAccuracyPenalty"); ok {
			e.penaltyBefore = penalty
		}
		if index, ok := floatProperty(weapon, "m_flRecoilIndex"); ok {
			e.recoilIndexBefore = index
		}
	} else {
		c.counts["fire_bullets without the weapon"]++
	}

	pending := pendingFireBullets{key: playerKey(player), pawn: pawn, weapon: weapon, punchBaseBefore: math.NaN()}
	if angle, ok := angleProperty(pawn, "m_pAimPunchServices.m_unpredictableBaseAngle"); ok {
		if base, ok := intProperty(pawn, "m_pAimPunchServices.m_unpredictableBaseTick"); ok {
			e.punchBefore, pending.punchBaseBefore = angle, float64(base)/2
		}
	}
	pending.entry = e
	c.trackOf(player)
	c.pendingFireBullets = append(c.pendingFireBullets, pending)
}

// firingWeapon is the weapon of a FireBullets record: the active one, which it is on every switch tick in the corpus,
// else the shooter's gun of the record's definition. Nil if neither.
func firingWeapon(player *common.Player, def uint32) *sendtables.Entity {
	isDef := func(weapon *common.Equipment) bool {
		if weapon == nil || weapon.Entity == nil {
			return false
		}
		d, ok := itemDefOf(weapon.Entity)
		return ok && d == int64(def)
	}
	if active := player.ActiveWeapon(); isDef(active) {
		return active.Entity
	}
	for _, held := range player.Weapons() {
		if isDef(held) {
			return held.Entity
		}
	}
	return nil
}

// finishFireBullets completes a record with the shooter's state at the end of the shot's tick.
func (c *collector) finishFireBullets(f pendingFireBullets) {
	entities := c.parser.GameState().Entities()
	e := f.entry
	if f.weapon != nil && entities[f.weapon.ID()] == f.weapon {
		if penalty, ok := floatProperty(f.weapon, "m_fAccuracyPenalty"); ok {
			e.penaltyAfter = penalty
		}
	}
	if entities[f.pawn.ID()] == f.pawn {
		// The shot's attack time: the shot writes the predictable punch's base half a tick after itself.
		attack := math.NaN()
		base, okBase := intProperty(f.pawn, "m_pAimPunchServices.m_predictableBaseTick")
		interp, okInterp := floatProperty(f.pawn, "m_pAimPunchServices.m_predictableBaseTickInterpAmount")
		if okBase && okInterp && base > 0 {
			attack = float64(base)/2 + float64(interp) - 0.5
		}
		e.punchSinceBefore = float32(attack - f.punchBaseBefore)
		if angle, ok := angleProperty(f.pawn, "m_pAimPunchServices.m_unpredictableBaseAngle"); ok {
			if punchBase, ok := intProperty(f.pawn, "m_pAimPunchServices.m_unpredictableBaseTick"); ok {
				e.punchAfter, e.punchSinceAfter = angle, float32(attack-float64(punchBase)/2)
			}
		}
		lifeState, okLife := intProperty(f.pawn, "m_lifeState")
		health, okHealth := intProperty(f.pawn, "m_iHealth")
		if (okLife && lifeState != 0) || (okHealth && health <= 0) {
			e.flags |= shotShooterDied
		}
	}
	if c.firstTick < 0 || int(e.tick) < c.firstTick {
		c.counts["fire_bullets before the first tick"]++
		return
	}
	t := c.tracks[f.key]
	i := t.index(int(e.tick), c.firstTick)
	counts := t.shots[fromFireBullets]
	if counts[i] == math.MaxUint8 {
		c.counts["fire_bullets over 255 a tick"]++
		return
	}
	counts[i]++
	c.fireBullets = append(c.fireBullets, firedShot{f.key, e})
	if e.flags&shotShooterDied != 0 {
		c.counts["fire_bullets died"]++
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
	state := c.parser.GameState()

	// The frame's shots, on the tick they were seen, unless the magazine was empty before and after (a dry click).
	for _, shot := range c.pending {
		before, seen := c.lastClip[playerKey(shot.player)]
		now, ok := clipOf(shot.player)
		if seen && ok && before == 0 && now == 0 {
			c.dry[shot.source]++
			continue
		}
		if c.firstTick < 0 || shot.tick < c.firstTick {
			continue
		}
		t := c.trackOf(shot.player)
		i := t.index(shot.tick, c.firstTick)
		if counts := t.shots[shot.source]; counts[i] < math.MaxUint8 {
			counts[i]++
		}
		c.fired[shot.source]++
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
			if player == nil || !hasIdentity(player) {
				continue
			}
			t := c.trackOf(player)
			i := t.index(tick, c.firstTick)
			r := recordOf(player, t.hasButtons)
			t.noteModifier(player, tick, &r)
			t.notePunch(player, tick, r.pawnIndex)
			if c.isMatchStarted && !state.IsWarmupPeriod() {
				r.flags |= recordInMatch
			}
			t.records[i] = r
			if player.Name != "" {
				t.entry.name = player.Name
			}
		}
	}

	for _, f := range c.pendingFireBullets {
		c.finishFireBullets(f)
	}
	c.pendingFireBullets = c.pendingFireBullets[:0]

	for _, player := range state.Participants().Playing() {
		key := playerKey(player)
		if clip, ok := clipOf(player); ok {
			c.lastClip[key] = clip
		} else {
			delete(c.lastClip, key)
		}
	}
}

// onKill keeps a death (player_death) for the kill table, with the round's clock and the players' distance at it.
func (c *collector) onKill(e events.Kill) {
	if e.Victim == nil {
		c.counts["kill without a victim"]++
		return
	}
	state := c.parser.GameState()
	tick := state.IngameTick()
	if c.firstTick < 0 || tick < c.firstTick {
		c.counts["kill before the first tick"]++
		return
	}
	k := killEntry{tick: int32(tick), roundSeconds: unknownFloat, roundTimeSeconds: unknownFloat,
		distance: unknownFloat, round: uint16(state.TotalRoundsPlayed() + 1)}
	if e.Weapon != nil {
		k.weapon = e.Weapon.String()
		if e.Weapon.Entity != nil {
			if def, ok := itemDefOf(e.Weapon.Entity); ok && def > 0 && def <= math.MaxUint16 {
				k.itemDef = uint16(def)
			}
		}
	}
	for flag, is := range map[uint16]bool{killHeadshot: e.IsHeadshot, killWallbang: e.IsWallBang(),
		killThroughSmoke: e.ThroughSmoke, killNoScope: e.NoScope, killAttackerBlind: e.AttackerBlind,
		killFlashAssist: e.AssistedFlash, killAfterPlant: c.isBombPlanted,
		killInMatch: c.isMatchStarted && !state.IsWarmupPeriod()} {
		if is {
			k.flags |= flag
		}
	}
	if rate := c.parser.TickRate(); rate > 0 && c.freezeEndTick >= 0 && tick >= c.freezeEndTick {
		k.roundSeconds = float32(float64(tick-c.freezeEndTick) * (1 / rate))
	}
	if roundTime, err := state.Rules().RoundTime(); err == nil && roundTime > 0 {
		k.roundTimeSeconds = float32(roundTime.Seconds())
	}

	collected := collectedKill{entry: k, victim: playerKey(e.Victim)}
	c.trackOf(e.Victim)
	if e.Killer != nil {
		collected.killer = playerKey(e.Killer)
		c.trackOf(e.Killer)
		if e.Killer != e.Victim {
			if e.Killer.Team == e.Victim.Team {
				collected.entry.flags |= killTeamKill
			}
			collected.entry.distance = float32(e.Killer.Position().Sub(e.Victim.Position()).Norm())
		}
	}
	if e.Assister != nil {
		collected.assister = playerKey(e.Assister)
		c.trackOf(e.Assister)
	}
	c.kills = append(c.kills, collected)
}

// noteModifier keeps the pawn's m_flVelocityModifier in the record, and sets its hit flags from it and the one of the
// tick before, as the plugin's HudHitDetector does live: a hit is a drop of more than hitMinDrop, alive on both ticks,
// same pawn.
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
	r.flags |= recordModifierRead
	r.modifier = modifier
	if t.hasModifier && t.modifierTick == tick-1 && t.modifierPawn == r.pawnIndex {
		r.flags |= recordHasModifier
		if modifier < t.modifier-hitMinDrop {
			r.flags |= recordHit
		}
	}
	t.hasModifier, t.modifier, t.modifierTick, t.modifierPawn = true, modifier, tick, r.pawnIndex
}

// notePunch adds a kick when the pawn's hit punch starts anew: m_unpredictableBaseTick differs from the last tick read,
// isn't 0, and the pawn is the same. A new pawn, or the player's first tick, only sets the base. The base is on the
// pawn's tick base, a few hundred ticks from the demo's, so a change marks the hit, not the value.
func (t *track) notePunch(player *common.Player, tick int, pawnIndex uint16) {
	pawn := player.PlayerPawnEntity()
	base, ok := int64(0), false
	if pawn != nil {
		base, ok = intProperty(pawn, "m_pAimPunchServices.m_unpredictableBaseTick")
	}
	if !ok {
		t.hasPunch = false
		return
	}
	if t.hasPunch && t.punchPawn == pawnIndex && base != t.punchBase && base != 0 {
		if angle, ok := angleProperty(pawn, "m_pAimPunchServices.m_unpredictableBaseAngle"); ok {
			t.kicks = append(t.kicks, kickEntry{tick: int32(tick), angle: angle})
		}
	}
	t.hasPunch, t.punchBase, t.punchPawn = true, base, pawnIndex
}

func run(demoPath, outPath, csvPath string) (err error) {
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
		counts: map[string]int{}, freezeEndTick: -1}

	parser.RegisterNetMessageHandler(c.onFireBullets)
	parser.RegisterEventHandler(func(e events.PlayerButtonsStateUpdate) {
		if e.Player != nil {
			c.trackOf(e.Player).hasButtons = true
		}
	})
	parser.RegisterEventHandler(func(e events.WeaponFire) {
		if e.Shooter != nil && e.Weapon != nil && isGun(e.Weapon.Type) {
			c.pending = append(c.pending, pendingShot{parser.GameState().IngameTick(), e.Shooter, fromLastShotTime})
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
			c.pending = append(c.pending, pendingShot{parser.GameState().IngameTick(), player, fromGameEvents})
		}
	})

	var fileHeaderMessage *msg.CDemoFileHeader
	parser.RegisterNetMessageHandler(func(m *msg.CDemoFileHeader) { fileHeaderMessage = m })
	// The match starts with the first round outside warmup, as the shot report counts it (tools/shotreport).
	parser.RegisterEventHandler(func(events.RoundFreezetimeEnd) {
		if !parser.GameState().IsWarmupPeriod() {
			c.isMatchStarted = true
		}
		c.freezeEndTick = parser.GameState().IngameTick()
	})
	parser.RegisterEventHandler(func(events.RoundStart) {
		c.freezeEndTick = -1
		c.isBombPlanted = false
	})
	parser.RegisterEventHandler(func(events.BombPlanted) { c.isBombPlanted = true })
	parser.RegisterEventHandler(c.onKill)
	parser.RegisterEventHandler(func(e events.PlayerHurt) {
		if e.Attacker == nil || e.Player == nil || e.Weapon == nil || !isGun(e.Weapon.Type) {
			return
		}
		attacker := playerKey(e.Attacker)
		c.hurts = append(c.hurts, collectedHurt{tick: parser.GameState().IngameTick(), attacker: attacker,
			damagesEnemy: attacker != playerKey(e.Player) && e.Attacker.Team != e.Player.Team && e.HealthDamage > 0})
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
	source := fromLastShotTime
	switch {
	case len(c.fireBullets) > 0:
		source = fromFireBullets
		header.flags |= flagShotTable
	case c.fired[fromGameEvents] > 0:
		source = fromGameEvents
		header.flags |= flagShotsFromGameEvents
	}

	players := make([]playerEntry, 0, len(c.order))
	rows := make([][]record, 0, len(c.order))
	playerIndex := map[uint64]uint32{}
	for _, key := range c.order {
		t := c.tracks[key]
		t.index(c.lastTick, c.firstTick)
		for i := range t.records {
			t.records[i].shots = t.shots[source][i]
		}
		playerIndex[key] = uint32(len(players))
		players = append(players, t.entry)
		rows = append(rows, t.records)
	}
	unmatchedHurts := matchHurts(c.fireBullets, c.hurts)
	table := make([]shotEntry, 0, len(c.fireBullets))
	for _, f := range c.fireBullets {
		e := f.entry
		e.playerIndex = playerIndex[f.key]
		table = append(table, e)
	}
	// By tick and player; a player's shots on one tick in the order they arrived.
	sort.SliceStable(table, func(i, j int) bool {
		if table[i].tick != table[j].tick {
			return table[i].tick < table[j].tick
		}
		return table[i].playerIndex < table[j].playerIndex
	})

	kills := make([]killEntry, 0, len(c.kills))
	indexOf := func(key uint64) uint32 {
		if index, ok := playerIndex[key]; ok && key != 0 {
			return index
		}
		return noPlayer
	}
	for _, k := range c.kills {
		e := k.entry
		e.killer, e.victim, e.assister = indexOf(k.killer), indexOf(k.victim), indexOf(k.assister)
		if e.victim == noPlayer {
			continue
		}
		kills = append(kills, e)
	}
	sort.SliceStable(kills, func(i, j int) bool { return kills[i].tick < kills[j].tick })

	var kicks []kickEntry
	for _, key := range c.order {
		for _, k := range c.tracks[key].kicks {
			k.playerIndex = playerIndex[key]
			kicks = append(kicks, k)
		}
	}
	sort.SliceStable(kicks, func(i, j int) bool {
		if kicks[i].tick != kicks[j].tick {
			return kicks[i].tick < kicks[j].tick
		}
		return kicks[i].playerIndex < kicks[j].playerIndex
	})
	// One a player and tick, the first: a tick read twice (the parser's tick going back) could give two.
	kicks = slices.CompactFunc(kicks, func(a, b kickEntry) bool {
		return a.tick == b.tick && a.playerIndex == b.playerIndex
	})

	partial := outPath + ".partial"
	out, err := os.Create(partial)
	if err != nil {
		return err
	}
	writeErr := writeFile(out, header, players, rows, table, kills, kicks)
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

	switch source {
	case fromFireBullets:
		fmt.Printf("%s: map %s, %d players, ticks %d to %d, %d shots from FireBullets records (%d fired on the tick "+
			"the shooter died; %d weapon_fire game events, %d dry), %.1f s\n", demoPath, header.mapName, len(players),
			c.firstTick, c.lastTick, len(table), c.counts["fire_bullets died"], c.fired[fromGameEvents],
			c.dry[fromGameEvents], time.Since(started).Seconds())
		hitting := 0
		for _, e := range table {
			if e.flags&shotHitsEnemy != 0 {
				hitting++
			}
		}
		fmt.Printf("  %d shots damaged an enemy (%d gun player_hurt events, %d without a shot)\n", hitting,
			len(c.hurts), unmatchedHurts)
		for _, kind := range []string{"fire_bullets not a gun", "fire_bullets without a shooter",
			"fire_bullets without the weapon", "fire_bullets before the first tick", "fire_bullets over 255 a tick"} {
			if c.counts[kind] > 0 {
				fmt.Printf("  %s: %d\n", kind, c.counts[kind])
			}
		}
	default:
		name := "m_fLastShotTime"
		if source == fromGameEvents {
			name = "weapon_fire game events"
		}
		fmt.Printf("%s: map %s, %d players, ticks %d to %d, no FireBullets records: %d shots from %s (%d dry clicks "+
			"left out), %.1f s\n", demoPath, header.mapName, len(players), c.firstTick, c.lastTick, c.fired[source],
			name, c.dry[source], time.Since(started).Seconds())
	}
	inMatch := 0
	for _, k := range kills {
		if k.flags&killInMatch != 0 {
			inMatch++
		}
	}
	fmt.Printf("  %d kills, %d of them in the match\n", len(kills), inMatch)
	fmt.Printf("  %d hit punches\n", len(kicks))
	for _, kind := range []string{"kill without a victim", "kill before the first tick"} {
		if c.counts[kind] > 0 {
			fmt.Printf("  %s: %d\n", kind, c.counts[kind])
		}
	}
	if parseErr != nil {
		fmt.Println("  the demo ends abruptly")
	}
	return nil
}

// csvRow is a line of the -csv file: a player's record on a tick.
type csvRow struct {
	record
	tick   int
	player playerEntry
}

func (r csvRow) flag(bit uint8) string {
	if r.flags&bit != 0 {
		return "1"
	}
	return "0"
}

func triText(t triState) string {
	switch t {
	case yes:
		return "1"
	case no:
		return "0"
	}
	return "-1"
}

// velocityText is a velocity or speed to 4 decimals.
func velocityText(v float32) string {
	return strconv.FormatFloat(float64(v), 'f', 4, 32)
}

// csvColumns are the -csv file's columns: a name, and its value in a row.
var csvColumns = []struct {
	name  string
	value func(r csvRow) string
}{
	{"tick", func(r csvRow) string { return strconv.Itoa(r.tick) }},
	{"steamid", func(r csvRow) string { return strconv.FormatUint(r.player.steamID, 10) }},
	{"controller", func(r csvRow) string { return strconv.Itoa(int(r.player.controllerIndex)) }},
	{"present", func(csvRow) string { return "1" }},
	{"alive", func(r csvRow) string { return r.flag(recordAlive) }},
	{"has_velocity", func(r csvRow) string { return r.flag(recordHasVelocity) }},
	{"vx", func(r csvRow) string { return velocityText(r.vx) }},
	{"vy", func(r csvRow) string { return velocityText(r.vy) }},
	{"speed", func(r csvRow) string { return velocityText(float32(math.Sqrt(float64(r.vx*r.vx + r.vy*r.vy)))) }},
	{"has_buttons", func(r csvRow) string { return r.flag(recordHasButtons) }},
	{"buttons", func(r csvRow) string { return strconv.FormatUint(r.buttons, 10) }},
	{"item_def", func(r csvRow) string { return strconv.Itoa(int(r.itemDef)) }},
	{"pawn", func(r csvRow) string { return strconv.Itoa(int(r.pawnIndex)) }},
	{"on_ground", func(r csvRow) string { return triText(r.onGround) }},
	{"scoped", func(r csvRow) string { return triText(r.isScoped) }},
	{"weapon_mode", func(r csvRow) string { return triText(r.weaponMode) }},
	{"shots", func(r csvRow) string { return strconv.Itoa(int(r.shots)) }},
	{"has_modifier", func(r csvRow) string { return r.flag(recordHasModifier) }},
	{"hit", func(r csvRow) string { return r.flag(recordHit) }},
	{"modifier", func(r csvRow) string {
		if r.flags&recordModifierRead == 0 {
			return ""
		}
		return strconv.FormatFloat(float64(r.modifier), 'f', 6, 32)
	}},
	{"in_match", func(r csvRow) string { return r.flag(recordInMatch) }},
	{"crouched", func(r csvRow) string { return triText(r.isCrouched) }},
}

// writeCSV writes every present record.
func writeCSV(path string, header fileHeader, players []playerEntry, rows [][]record) error {
	file, err := os.Create(path)
	if err != nil {
		return err
	}
	w := csv.NewWriter(file)
	line := make([]string, len(csvColumns))
	for i, c := range csvColumns {
		line[i] = c.name
	}
	w.Write(line)
	for p, records := range rows {
		for i, r := range records {
			if r.flags&recordPresent == 0 {
				continue
			}
			row := csvRow{record: r, tick: int(header.firstTick) + i, player: players[p]}
			for k, c := range csvColumns {
				line[k] = c.value(row)
			}
			w.Write(line)
		}
	}
	w.Flush()
	return errors.Join(w.Error(), file.Close())
}
