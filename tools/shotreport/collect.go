package main

import (
	"context"
	"errors"
	"fmt"
	"math"
	"os"

	demoinfocs "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs"
	common "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/common"
	events "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/events"
	msg "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/msg"
	option "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/option"
	sendtables "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/sendtables"
)

// demoData is everything the analysis needs from one demo.
type demoData struct {
	path      string
	mapName   string
	server    string
	tickRate  float64
	lastTick  int
	truncated bool
	tracks    []*track
	shots     []*shot
	hurts     []hurt
	deaths    []death
	// The tick each round ended on, by round number.
	roundEnds map[int]int
	rounds    int
	warnings  map[string]int
	diag      collectDiagnostics
	// Where the shots came from: shotSourceGame (the game's FireBullets records) or, for a demo without any,
	// shotSourceWeaponFire (weapon_fire / m_fLastShotTime, the source before).
	shotSource string
}

const (
	shotSourceGame       = "fire_bullets"
	shotSourceWeaponFire = "weapon_fire"
)

type collectDiagnostics struct {
	// The weapon_fire source's shots with a weapon the table doesn't know, or no weapon entity at all; left out (the
	// records' are fireBulletsNotGun).
	shotsUnknownWeapon int
	// Speed as a percentage of the max speed while shift-walking on the ground (and not ducking), in 1% bins, to
	// check walkSpeedFraction.
	walkPercent map[int]int
	// The kept source's shots with a scoped speed, and those whose scope state on the tick before differs from the
	// shot's tick (shot.scopeFlip).
	sniperShots      int
	sniperScopeFlips int

	// FireBullets records: all, those outside the match (warmup, before the first round), those whose pawn has no
	// player with a Steam ID, and those of an item that isn't a gun in the table.
	fireBullets          int
	fireBulletsOutside   int
	fireBulletsNoShooter int
	fireBulletsNotGun    int
	// Records whose gun's entity wasn't found (no penalty of the tick before), and those fired on the tick the
	// shooter died.
	fireBulletsNoWeapon    int
	fireBulletsShooterDied int
	// Records whose mode differs from the limit's mode index on the tick before (Dual Berettas aside): scoped in on
	// the shot's own tick.
	fireBulletsModeChanged int
	// The weapon_fire source in the match: its clicks on an empty magazine, left out (finding 15), then its shots
	// against the records: in both (same player, same tick), weapon_fire only, records only (shooter died on the tick,
	// Glock burst bullets 2 and 3).
	weaponFireDry       int
	weaponFireShots     int
	bothSources         int
	weaponFireOnly      int
	fireBulletsOnly     int
	fireBulletsOnlyDied int
}

// pendingShot is a shot seen during a tick's entity updates; it's completed when the tick's frame is done, once every
// entity has its new state.
type pendingShot struct {
	tick    int
	shooter *common.Player
	weapon  *common.Equipment
}

// pendingFire is a FireBullets record, read as it arrives: before the shot tick's entity update, so the entities
// still hold the tick before. It's completed with the shot tick's state when the frame is done.
type pendingFire struct {
	tick    int
	shooter *common.Player
	pawn    *sendtables.Entity
	weapon  *sendtables.Entity // the firing gun's entity, nil when not found
	w       *weaponSpeed
	record  gameRecord
	// The tick before the shot.
	penaltyBefore    float32
	hasPenaltyBefore bool
	maxSpeed         float64
	scoped           bool
	modeBefore       int
	groundBefore     bool
	crouchedBefore   bool
	walkingBefore    bool
	recoilBefore     float32
	hasRecoilBefore  bool
	punchBefore      [3]float32
	punchBeforeTick  int
	hasPunch         bool
}

type collector struct {
	parser         *demoinfocs.Parser
	data           *demoData
	bySteamID      map[uint64]int
	pending        []pendingShot
	pendingFires   []pendingFire
	lastTick       int
	round          int
	roundStartTick int
	afterRoundEnd  bool
	// Each track's gun at the end of the last tick it was alive.
	lastHeld map[int]heldGun
	// Tracks whose player was dead on a tick since their last sample: the next one starts a life (sample.newLife).
	diedSince map[int]bool
	// Each player's magazine at the end of the last tick read, by Steam ID: a weapon_fire with it empty before and
	// after is a click on an empty magazine.
	lastClip map[uint64]int
	// The shots of both sources; collect keeps one.
	weaponFireShots []*shot
	gameShots       []*shot
}

// heldGun is a track's active weapon at the end of a tick: its item definition index (sample.item), its limit (limitOf)
// and its m_fAccuracyPenalty.
type heldGun struct {
	tick       int
	item       int
	maxSpeed   float64
	scoped     bool
	mode       int
	penalty    float32
	hasPenalty bool
}

func (c *collector) trackOf(player *common.Player) int {
	if player == nil || player.SteamID64 == 0 {
		return -1
	}
	if i, ok := c.bySteamID[player.SteamID64]; ok {
		c.data.tracks[i].name = player.Name
		if player.EntityID > 0 {
			c.data.tracks[i].slot = player.EntityID
		}
		return i
	}
	i := len(c.data.tracks)
	c.bySteamID[player.SteamID64] = i
	c.data.tracks = append(c.data.tracks, &track{steamID: player.SteamID64, name: player.Name, slot: player.EntityID})
	return i
}

func intProperty(entity *sendtables.Entity, name string) (int, bool) {
	if entity == nil {
		return 0, false
	}
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return 0, false
	}
	switch v := value.Any.(type) {
	case int32:
		return int(v), true
	case int64:
		return int(v), true
	case uint32:
		return int(v), true
	case uint64:
		return int(v), true
	case uint8:
		return int(v), true
	case uint16:
		return int(v), true
	case bool:
		if v {
			return 1, true
		}
		return 0, true
	}
	return 0, false
}

// float32Property is a float field as networked, and whether the entity has it.
func float32Property(entity *sendtables.Entity, name string) (float32, bool) {
	if entity == nil {
		return 0, false
	}
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return 0, false
	}
	v, ok := value.Any.(float32)
	return v, ok
}

// angleProperty is a QAngle field (pitch, yaw, roll), and whether the entity has it.
func angleProperty(entity *sendtables.Entity, name string) ([3]float32, bool) {
	if entity == nil {
		return [3]float32{}, false
	}
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return [3]float32{}, false
	}
	switch v := value.Any.(type) {
	case [3]float32:
		return v, true
	case []float32:
		if len(v) == 3 {
			return [3]float32{v[0], v[1], v[2]}, true
		}
	}
	return [3]float32{}, false
}

// entityHandleIndexMask turns an entity handle into the entity's index.
const entityHandleIndexMask = 1<<14 - 1

// Pawn fields of the aim punch (m_pAimPunchServices): the hit punch's base angle and tick, the own recoil's base tick.
const (
	fieldHitPunchAngle     = "m_pAimPunchServices.m_unpredictableBaseAngle"
	fieldHitPunchTick      = "m_pAimPunchServices.m_unpredictableBaseTick"
	fieldRecoilBaseTick    = "m_pAimPunchServices.m_predictableBaseTick"
	fieldRecoilBaseTickAdd = "m_pAimPunchServices.m_predictableBaseTickInterpAmount"
)

// hitPunch is the pawn's hit punch base angle and tick, and whether the demo networks them.
func hitPunch(pawn *sendtables.Entity) ([3]float32, int, bool) {
	angle, ok := angleProperty(pawn, fieldHitPunchAngle)
	if !ok {
		return angle, 0, false
	}
	tick, ok := intProperty(pawn, fieldHitPunchTick)
	return angle, tick, ok
}

// limitOf is the gun's current max speed, whether it's the scoped one, and the mode index (weaponSpeed.modeIndex),
// from the weapon entity's m_weaponMode (nil: unknown) and the pawn's scope flag.
func limitOf(w *weaponSpeed, player *common.Player, weapon *sendtables.Entity) (maxSpeed float64, scoped bool, k int) {
	mode, hasMode := intProperty(weapon, "m_weaponMode")
	maxSpeed, scoped = w.maxSpeed(hasMode, mode, player.IsScoped())
	return maxSpeed, scoped, w.modeIndex(hasMode, mode, player.IsScoped())
}

// weaponState is the weapon's table entry and its limit (limitOf); w is nil when the table doesn't know it.
func weaponState(player *common.Player, weapon *common.Equipment) (w *weaponSpeed, maxSpeed float64, scoped bool,
	k int) {
	if weapon == nil || weapon.Entity == nil {
		return nil, 0, false, 0
	}
	index, ok := intProperty(weapon.Entity, "m_iItemDefinitionIndex")
	if !ok {
		return nil, 0, false, 0
	}
	if w = findWeapon(index); w == nil {
		return nil, 0, false, 0
	}
	maxSpeed, scoped, k = limitOf(w, player, weapon.Entity)
	return w, maxSpeed, scoped, k
}

// firingWeapon is the player's weapon of this item definition: the active one, else one in the inventory (a shot on
// the tick of a switch).
func firingWeapon(player *common.Player, itemDefinitionIndex int) *common.Equipment {
	isIt := func(e *common.Equipment) bool {
		if e == nil || e.Entity == nil {
			return false
		}
		index, ok := intProperty(e.Entity, "m_iItemDefinitionIndex")
		return ok && index == itemDefinitionIndex
	}
	if active := player.ActiveWeapon(); isIt(active) {
		return active
	}
	for _, e := range player.Weapons() {
		if isIt(e) {
			return e
		}
	}
	return nil
}

func isGunEquipment(e *common.Equipment) bool {
	if e == nil {
		return false
	}
	switch e.Type.Class() {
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

func collect(path string) (data *demoData, err error) {
	in, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer in.Close()

	parser := demoinfocs.NewParser(in, option.EagerVelocityTracking(true))
	defer parser.Close()

	data = &demoData{
		path:      path,
		roundEnds: map[int]int{},
		warnings:  map[string]int{},
		diag:      collectDiagnostics{walkPercent: map[int]int{}},
	}
	c := &collector{parser: parser, data: data, bySteamID: map[uint64]int{}, lastTick: -1,
		lastHeld: map[int]heldGun{}, diedSince: map[int]bool{}, lastClip: map[uint64]int{}}

	parser.RegisterNetMessageHandler(func(m *msg.CDemoFileHeader) {
		data.mapName, data.server = m.GetMapName(), m.GetServerName()
	})
	parser.RegisterEventHandler(func(e events.ParserWarn) {
		data.warnings[fmt.Sprintf("type %d", e.Type)]++
	})

	parser.RegisterEventHandler(func(events.RoundFreezetimeEnd) {
		state := parser.GameState()
		if state.IsWarmupPeriod() {
			return
		}
		c.round = state.TotalRoundsPlayed() + 1
		c.roundStartTick = state.IngameTick()
		c.afterRoundEnd = false
		if c.round > data.rounds {
			data.rounds = c.round
		}
	})
	parser.RegisterEventHandler(func(events.RoundEnd) {
		if c.round > 0 && !parser.GameState().IsWarmupPeriod() {
			data.roundEnds[c.round] = parser.GameState().IngameTick()
			c.afterRoundEnd = true
		}
	})

	parser.RegisterEventHandler(func(e events.WeaponFire) {
		state := parser.GameState()
		if c.round == 0 || state.IsWarmupPeriod() || e.Shooter == nil || e.Shooter.SteamID64 == 0 ||
			!isGunEquipment(e.Weapon) {
			return
		}
		c.pending = append(c.pending, pendingShot{tick: state.IngameTick(), shooter: e.Shooter, weapon: e.Weapon})
	})

	// The game's own record of each shot. It arrives in the packet of the shot's tick, before that tick's entity
	// update: the tick is already the shot's, the entities still the tick before's.
	parser.RegisterNetMessageHandler(func(m *msg.CMsgTEFireBullets) {
		data.diag.fireBullets++
		state := parser.GameState()
		if c.round == 0 || state.IsWarmupPeriod() {
			data.diag.fireBulletsOutside++
			return
		}
		c.receiveFire(m, state.IngameTick())
	})

	parser.RegisterEventHandler(func(e events.PlayerHurt) {
		if c.round == 0 || parser.GameState().IsWarmupPeriod() || !isGunEquipment(e.Weapon) {
			return
		}
		attacker, victim := c.trackOf(e.Attacker), c.trackOf(e.Player)
		if attacker < 0 || victim < 0 {
			return
		}
		data.hurts = append(data.hurts, hurt{
			tick: parser.GameState().IngameTick(), attacker: attacker, victim: victim, damage: e.HealthDamage,
			hitGroup: int(e.HitGroup), teammate: e.Attacker.Team == e.Player.Team,
		})
	})

	parser.RegisterEventHandler(func(e events.Kill) {
		if c.round == 0 || parser.GameState().IsWarmupPeriod() {
			return
		}
		victim := c.trackOf(e.Victim)
		if victim < 0 {
			return
		}
		weapon := ""
		if e.Weapon != nil {
			weapon = e.Weapon.Type.String()
		}
		data.deaths = append(data.deaths, death{
			tick: parser.GameState().IngameTick(), round: c.round, killer: c.trackOf(e.Killer), victim: victim,
			weapon: weapon, headshot: e.IsHeadshot,
		})
	})

	parser.RegisterEventHandler(func(events.FrameDone) {
		state := parser.GameState()
		tick := state.IngameTick()
		if tick <= 0 || tick == c.lastTick {
			return
		}
		c.lastTick = tick
		if c.round > 0 && !state.IsWarmupPeriod() {
			for _, p := range c.pending {
				c.completeShot(p)
			}
			for _, p := range c.pendingFires {
				c.completeFire(p)
			}
			c.recordTick(tick, state.Participants().Playing())
		}
		c.pending = c.pending[:0]
		c.pendingFires = c.pendingFires[:0]
		for _, player := range state.Participants().Playing() {
			if clip, ok := clipOf(player); ok {
				c.lastClip[player.SteamID64] = clip
			} else {
				delete(c.lastClip, player.SteamID64)
			}
		}
	})

	parseErr := parser.ParseToEnd(context.Background())
	if parseErr != nil && !errors.Is(parseErr, demoinfocs.ErrUnexpectedEndOfDemo) {
		return nil, fmt.Errorf("parsing %s: %w", path, parseErr)
	}
	data.truncated = parseErr != nil
	if data.tickRate = parser.TickRate(); data.tickRate <= 0 {
		return nil, fmt.Errorf("%s: no tick rate", path)
	}
	data.lastTick = c.lastTick
	data.shots, data.shotSource = chooseShots(c.gameShots, c.weaponFireShots, &data.diag)
	return data, nil
}

// chooseShots keeps the game's records as the shots, or the weapon_fire source for a demo without any record, counts
// how the two sources line up (same player, same tick), and counts the kept shots with a scoped speed.
func chooseShots(game, weaponFire []*shot, diag *collectDiagnostics) ([]*shot, string) {
	type key struct{ player, tick int }
	inGame := map[key]bool{}
	for _, sh := range game {
		inGame[key{sh.player, sh.tick}] = true
	}
	inWeaponFire := map[key]bool{}
	for _, sh := range weaponFire {
		k := key{sh.player, sh.tick}
		inWeaponFire[k] = true
		if inGame[k] {
			diag.bothSources++
		} else {
			diag.weaponFireOnly++
		}
	}
	diag.weaponFireShots = len(weaponFire)
	for _, sh := range game {
		if !inWeaponFire[key{sh.player, sh.tick}] {
			diag.fireBulletsOnly++
			if sh.diedThisTick {
				diag.fireBulletsOnlyDied++
			}
		}
	}
	shots, source := game, shotSourceGame
	if len(game) == 0 && diag.fireBullets == 0 {
		shots, source = weaponFire, shotSourceWeaponFire
	}
	for _, sh := range shots {
		if sh.weapon.hasScopedSpeed() {
			diag.sniperShots++
			if sh.scopeFlip {
				diag.sniperScopeFlips++
			}
		}
	}
	return shots, source
}

func (c *collector) playerByPawn(index int) *common.Player {
	for _, player := range c.parser.GameState().Participants().All() {
		if pawn := player.PlayerPawnEntity(); pawn != nil && pawn.ID() == index {
			return player
		}
	}
	return nil
}

// receiveFire reads a FireBullets record as it arrives, with the shooter's state of the tick before.
func (c *collector) receiveFire(m *msg.CMsgTEFireBullets, tick int) {
	player := c.playerByPawn(int(m.GetPlayer() & entityHandleIndexMask))
	if player == nil || player.SteamID64 == 0 {
		c.data.diag.fireBulletsNoShooter++
		return
	}
	def := int(m.GetItemDefIndex())
	w := findWeapon(def)
	if w == nil || !w.category.isGun() {
		c.data.diag.fireBulletsNotGun++
		return
	}
	p := pendingFire{tick: tick, shooter: player, pawn: player.PlayerPawnEntity(), w: w, record: gameRecord{
		has: true, inaccuracy: m.GetInaccuracy(), spread: m.GetSpread(), recoilIndex: m.GetRecoilIndex(),
		mode: int(m.GetMode()),
	}}
	if extra := m.GetExtra(); extra != nil {
		p.record.hasExtra, p.record.move, p.record.air = true, extra.GetInaccuracyMove(), extra.GetInaccuracyAir()
	}
	if weapon := firingWeapon(player, def); weapon != nil {
		p.weapon = weapon.Entity
		p.penaltyBefore, p.hasPenaltyBefore = float32Property(weapon.Entity, "m_fAccuracyPenalty")
		p.recoilBefore, p.hasRecoilBefore = float32Property(weapon.Entity, "m_flRecoilIndex")
	} else {
		c.data.diag.fireBulletsNoWeapon++
	}
	// The tick before's limit: for the timing, its scope for the scope flips, and its mode to count the records whose
	// mode changed.
	p.maxSpeed, p.scoped, p.modeBefore = limitOf(w, player, p.weapon)
	p.groundBefore, p.crouchedBefore, p.walkingBefore = !player.IsAirborne(), player.IsDucking(), player.IsWalking()
	p.punchBefore, p.punchBeforeTick, p.hasPunch = hitPunch(p.pawn)
	c.pendingFires = append(c.pendingFires, p)
}

// newShot is a shot with what both sources read alike: the round, the shooter at the end of the shot's tick, the
// limit, and the weapon's mode and penalty after the shot.
func (c *collector) newShot(tick, player int, shooter *common.Player, w *weaponSpeed, weapon *sendtables.Entity,
	maxSpeed float64, scoped bool) *shot {
	eye, _ := shooter.PositionEyes()
	sh := &shot{
		tick:          tick,
		round:         c.round,
		roundTime:     float64(tick - c.roundStartTick),
		afterRoundEnd: c.afterRoundEnd,
		player:        player,
		slot:          shooter.EntityID,
		team:          int(shooter.Team),
		weapon:        w,
		scoped:        scoped,
		maxSpeed:      maxSpeed,
		threshold:     accuracyThreshold(maxSpeed),
		// The same unless the record's mode differs (completeFire).
		stretchThreshold: accuracyThreshold(maxSpeed),
		ducking:          shooter.IsDucking(),
		walking:          shooter.IsWalking(),
		eye:              [3]float64{eye.X, eye.Y, eye.Z},
		view:             viewVector(float64(shooter.ViewDirectionY()), float64(shooter.ViewDirectionX())),
	}
	mode, _ := intProperty(weapon, "m_weaponMode")
	sh.weaponMode = clampMode(mode)
	penalty, _ := float32Property(weapon, "m_fAccuracyPenalty")
	sh.accuracyPenalty = float64(penalty)
	return sh
}

// completeFire turns a record into a shot, with the shooter's state at the end of the shot's tick.
func (c *collector) completeFire(p pendingFire) {
	// receiveFire took only a shooter with a Steam ID, so the track is there.
	player := c.trackOf(p.shooter)
	w, shooter := p.w, p.shooter
	// The limit is the record's mode's, the one the game fired in, as in the HUD.
	maxSpeed, scoped := w.recordLimit(p.record.mode)
	sh := c.newShot(p.tick, player, shooter, w, p.weapon, maxSpeed, scoped)
	sh.stretchThreshold = accuracyThreshold(p.maxSpeed)
	sh.scopeFlip = shooter.IsScoped() != p.scoped
	sh.modeIndex = w.inaccuracyMode(p.record.mode)
	sh.fb, sh.groundBefore, sh.diedThisTick = p.record, p.groundBefore, !shooter.IsAlive()
	sh.penaltyBefore, sh.hasPenaltyBefore = p.penaltyBefore, p.hasPenaltyBefore
	sh.recoilBefore, sh.hasRecoilBefore = p.recoilBefore, p.hasRecoilBefore
	if sh.diedThisTick {
		// The dead pawn's flags are cleared on the tick it died (m_fFlags 0x20010000 or so, no ground): the tick
		// before's stance stands in, as its sample does for the speed and ground (analyzeShot).
		sh.ducking, sh.walking = p.crouchedBefore, p.walkingBefore
		c.data.diag.fireBulletsShooterDied++
	}
	if sh.modeIndex != p.modeBefore {
		c.data.diag.fireBulletsModeChanged++
	}
	if p.hasPunch {
		sh.punch.has = true
		sh.punch.before, sh.punch.beforeTick = p.punchBefore, p.punchBeforeTick
		sh.punch.after, sh.punch.afterTick, _ = hitPunch(p.pawn)
		sh.punch.predictableTick, _ = intProperty(p.pawn, fieldRecoilBaseTick)
		sh.punch.predictableInterp, _ = float32Property(p.pawn, fieldRecoilBaseTickAdd)
	}
	c.gameShots = append(c.gameShots, sh)
}

// completeShot turns a pending shot into a shot, with the shooter's state at the end of the shot's tick.
func (c *collector) completeShot(p pendingShot) {
	// The weapon_fire handler took only a shooter with a Steam ID, so the track is there.
	player := c.trackOf(p.shooter)
	if before, seen := c.lastClip[p.shooter.SteamID64]; seen && before == 0 {
		if now, ok := clipOf(p.shooter); ok && now == 0 {
			c.data.diag.weaponFireDry++
			return
		}
	}
	fired := p.weapon
	w, maxSpeed, scoped, k := weaponState(p.shooter, fired)
	if w == nil {
		// The event's weapon may lack its entity; the active weapon is the one that fired.
		fired = p.shooter.ActiveWeapon()
		w, maxSpeed, scoped, k = weaponState(p.shooter, fired)
	}
	if w == nil || !w.category.isGun() {
		c.data.diag.shotsUnknownWeapon++
		return
	}
	// The limit and penalty the shot was fired with are the tick before's, as for a record (receiveFire): the latest
	// the demo has before the shot, if the player held this gun then. A bolt-action sniper drops out of its scope on
	// the tick it fires.
	before, ok := c.lastHeld[player]
	ok = ok && before.tick < p.tick && before.item == w.itemDefinitionIndex
	scopedAfter := scoped
	if ok {
		maxSpeed, scoped, k = before.maxSpeed, before.scoped, before.mode
	}
	sh := c.newShot(p.tick, player, p.shooter, w, fired.Entity, maxSpeed, scoped)
	sh.scopeFlip = scoped != scopedAfter
	sh.modeIndex = k
	if ok {
		sh.penaltyBefore, sh.hasPenaltyBefore = before.penalty, before.hasPenalty
	}
	c.weaponFireShots = append(c.weaponFireShots, sh)
}

// recordTick adds a sample for every living player, with who has them spotted.
func (c *collector) recordTick(tick int, players []*common.Player) {
	type alive struct {
		player *common.Player
		index  int
	}
	living := make([]alive, 0, len(players))
	for _, p := range players {
		if p.SteamID64 == 0 {
			continue
		}
		if !p.IsAlive() {
			if i, ok := c.bySteamID[p.SteamID64]; ok {
				c.diedSince[i] = true
			}
			continue
		}
		if p.PlayerPawnEntity() == nil {
			continue
		}
		living = append(living, alive{p, c.trackOf(p)})
	}

	for _, a := range living {
		p, pawn := a.player, a.player.PlayerPawnEntity()
		velocity := p.Velocity()
		position := p.Position()
		eye, _ := p.PositionEyes()

		var masks [2]uint64
		for k, name := range []string{"m_bSpottedByMask.0000", "m_bSpottedByMask.0001"} {
			if value, ok := intProperty(pawn, name); ok {
				masks[k] = uint64(uint32(value))
			}
		}
		var spottedBy uint64
		for _, other := range living {
			slot := other.player.EntityID - 1
			if other.index >= 64 || slot < 0 || slot >= 64 {
				continue
			}
			if masks[slot/32]&(1<<uint(slot%32)) != 0 {
				spottedBy |= 1 << uint(other.index)
			}
		}

		s := sample{
			tick:      tick,
			speed:     math.Hypot(velocity.X, velocity.Y),
			onGround:  !p.IsAirborne(),
			crouched:  p.IsDucking(),
			team:      int(p.Team),
			spottedBy: spottedBy,
			eye:       [3]float32{float32(eye.X), float32(eye.Y), float32(eye.Z)},
			feetZ:     float32(position.Z),
			pitch:     p.ViewDirectionY(),
			yaw:       p.ViewDirectionX(),
			pawn:      int32(pawn.ID()),
			newLife:   c.diedSince[a.index],
		}
		delete(c.diedSince, a.index)
		active := p.ActiveWeapon()
		s.item = -1
		if active != nil && active.Entity != nil {
			if index, ok := intProperty(active.Entity, "m_iItemDefinitionIndex"); ok && index > 0 {
				s.item = index
			}
		}
		w, maxSpeed, scoped, k := weaponState(p, active)
		if w != nil {
			s.item, s.mode = w.itemDefinitionIndex, int8(k)
			s.penalty, s.hasPenalty = float32Property(active.Entity, "m_fAccuracyPenalty")
		}
		t := c.data.tracks[a.index]
		t.samples = append(t.samples, s)

		c.lastHeld[a.index] = heldGun{tick: tick, item: s.item, maxSpeed: maxSpeed, scoped: scoped, mode: k,
			penalty: s.penalty, hasPenalty: s.hasPenalty}
		if w != nil && w.category.isGun() && p.IsWalking() && s.onGround && !p.IsDucking() && maxSpeed > 0 {
			c.data.diag.walkPercent[int(math.Round(100*s.speed/maxSpeed))]++
		}
	}
}
