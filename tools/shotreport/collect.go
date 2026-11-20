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

type demoData struct {
	path       string
	game       string
	weaponData string
	mapName    string
	server     string
	tickRate   float64
	snapshot   int // ticks between a player's samples: 1, or 2 on CS:GO demos recorded at 64 snapshots a second
	lastTick   int
	truncated  bool
	tracks     []*track
	shots      []*shot
	hurts      []hurt
	deaths     []death
	roundEnds  map[int]int
	rounds     int
	warnings   map[string]int
	diag       collectDiagnostics
	shotSource string
}

// speedOnly leaves the game's shot records unread: CS2 shots are then judged as CS:GO's are.
var speedOnly bool

const (
	shotSourceGame       = "fire_bullets"
	shotSourceWeaponFire = "weapon_fire"
)

type collectDiagnostics struct {
	shotsUnknownWeapon int
	walkPercent        map[int]int
	sniperShots        int
	sniperScopeFlips   int

	fireBullets            int
	fireBulletsOutside     int
	fireBulletsNoShooter   int
	fireBulletsNotGun      int
	fireBulletsNoWeapon    int
	fireBulletsShooterDied int
	fireBulletsModeChanged int
	weaponFireDry          int
	weaponFireShots        int
	bothSources            int
	weaponFireOnly         int
	fireBulletsOnly        int
	fireBulletsOnlyDied    int
	shotsFrozenWeapon      int // CS:GO: fired with a gun the demo leaves without an owner
}

type pendingShot struct {
	tick    int
	shooter *common.Player
	weapon  *common.Equipment
}

type pendingFire struct {
	tick             int
	shooter          *common.Player
	pawn             *sendtables.Entity
	weapon           *sendtables.Entity
	w                *weaponSpeed
	record           gameRecord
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
	parser          *demoinfocs.Parser
	data            *demoData
	bySteamID       map[uint64]int
	pending         []pendingShot
	pendingFires    []pendingFire
	lastTick        int
	round           int
	roundStartTick  int
	afterRoundEnd   bool
	lastHeld        map[int]heldGun
	diedSince       map[int]bool
	lastClip        map[uint64]int
	weaponFireShots []*shot
	gameShots       []*shot
}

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

const entityHandleIndexMask = 1<<14 - 1

const (
	fieldHitPunchAngle     = "m_pAimPunchServices.m_unpredictableBaseAngle"
	fieldHitPunchTick      = "m_pAimPunchServices.m_unpredictableBaseTick"
	fieldRecoilBaseTick    = "m_pAimPunchServices.m_predictableBaseTick"
	fieldRecoilBaseTickAdd = "m_pAimPunchServices.m_predictableBaseTickInterpAmount"
)

func hitPunch(pawn *sendtables.Entity) ([3]float32, int, bool) {
	angle, ok := angleProperty(pawn, fieldHitPunchAngle)
	if !ok {
		return angle, 0, false
	}
	tick, ok := intProperty(pawn, fieldHitPunchTick)
	return angle, tick, ok
}

func limitOf(w *weaponSpeed, player *common.Player, weapon *sendtables.Entity) (maxSpeed float64, scoped bool, k int) {
	mode, hasMode := intProperty(weapon, "m_weaponMode")
	maxSpeed, scoped = w.maxSpeed(hasMode, mode, player.IsScoped())
	return maxSpeed, scoped, w.modeIndex(hasMode, mode, player.IsScoped())
}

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
		path:       path,
		game:       gameCS2,
		weaponData: weaponDataSource,
		roundEnds:  map[int]int{},
		warnings:   map[string]int{},
		diag:       collectDiagnostics{walkPercent: map[int]int{}},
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

	// A record arrives ahead of its tick's entity update: the tick is the shot's, the entities the tick before's.
	parser.RegisterNetMessageHandler(func(m *msg.CMsgTEFireBullets) {
		if speedOnly {
			return
		}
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
	p.maxSpeed, p.scoped, p.modeBefore = limitOf(w, player, p.weapon)
	p.groundBefore, p.crouchedBefore, p.walkingBefore = !player.IsAirborne(), player.IsDucking(), player.IsWalking()
	p.punchBefore, p.punchBeforeTick, p.hasPunch = hitPunch(p.pawn)
	c.pendingFires = append(c.pendingFires, p)
}

func (c *collector) newShot(tick, player int, shooter *common.Player, w *weaponSpeed, weapon *sendtables.Entity,
	maxSpeed float64, scoped bool) *shot {
	eye, _ := shooter.PositionEyes()
	sh := &shot{
		tick:            tick,
		round:           c.round,
		roundTicks:      tick - c.roundStartTick,
		afterRoundEnd:   c.afterRoundEnd,
		player:          player,
		slot:            shooter.EntityID,
		team:            int(shooter.Team),
		weapon:          w,
		scoped:          scoped,
		maxSpeed:        maxSpeed,
		threshold:       accuracyThreshold(maxSpeed),
		timingThreshold: accuracyThreshold(maxSpeed),
		ducking:         shooter.IsDucking(),
		walking:         shooter.IsWalking(),
		eye:             [3]float64{eye.X, eye.Y, eye.Z},
		view:            viewVector(float64(shooter.ViewDirectionY()), float64(shooter.ViewDirectionX())),
	}
	mode, _ := intProperty(weapon, "m_weaponMode")
	sh.weaponMode = clampMode(mode)
	penalty, _ := float32Property(weapon, "m_fAccuracyPenalty")
	sh.accuracyPenalty = float64(penalty)
	return sh
}

func (c *collector) completeFire(p pendingFire) {
	player := c.trackOf(p.shooter)
	w, shooter := p.w, p.shooter
	maxSpeed, scoped := w.recordLimit(p.record.mode)
	sh := c.newShot(p.tick, player, shooter, w, p.weapon, maxSpeed, scoped)
	sh.timingThreshold = accuracyThreshold(p.maxSpeed)
	sh.scopeFlip = shooter.IsScoped() != p.scoped
	sh.modeIndex = w.inaccuracyMode(p.record.mode)
	sh.fb, sh.groundBefore, sh.diedThisTick = p.record, p.groundBefore, !shooter.IsAlive()
	sh.penaltyBefore, sh.hasPenaltyBefore = p.penaltyBefore, p.hasPenaltyBefore
	sh.recoilBefore, sh.hasRecoilBefore = p.recoilBefore, p.hasRecoilBefore
	if sh.diedThisTick {
		// CS2 clears a dead pawn's m_fFlags: the tick before's stance stands in.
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

func (c *collector) completeShot(p pendingShot) {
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
		// demoinfocs's event weapon can lack its entity.
		fired = p.shooter.ActiveWeapon()
		w, maxSpeed, scoped, k = weaponState(p.shooter, fired)
	}
	if w == nil || !w.category.isGun() {
		c.data.diag.shotsUnknownWeapon++
		return
	}
	// A bolt-action sniper unscopes on the tick it fires: the tick before's limit and penalty hold.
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
