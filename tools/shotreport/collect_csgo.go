package main

import (
	"errors"
	"fmt"
	"math"
	"os"

	demoinfocs "github.com/markus-wa/demoinfocs-golang/v4/pkg/demoinfocs"
	common "github.com/markus-wa/demoinfocs-golang/v4/pkg/demoinfocs/common"
	events "github.com/markus-wa/demoinfocs-golang/v4/pkg/demoinfocs/events"
	sendtables "github.com/markus-wa/demoinfocs-golang/v4/pkg/demoinfocs/sendtables"
)

// CS:GO demos (HL2DEMO): the same demoData as collect, read with demoinfocs v4. Shots come from weapon_fire; CS:GO
// has no per-shot record.

const (
	gameCS2  = "cs2"
	gameCSGO = "csgo"

	csgoFieldItemDefinitionIndex = "m_AttributeManager.m_Item.m_iItemDefinitionIndex"
)

// isCSGODemo reports whether the file starts with Source 1's demo stamp.
func isCSGODemo(path string) (bool, error) {
	in, err := os.Open(path)
	if err != nil {
		return false, err
	}
	defer in.Close()
	stamp := make([]byte, 7)
	if _, err := in.Read(stamp); err != nil {
		return false, err
	}
	return string(stamp) == "HL2DEMO", nil
}

type csgoPendingShot struct {
	tick    int
	shooter *common.Player
	weapon  *common.Equipment
}

type csgoCollector struct {
	parser         demoinfocs.Parser
	data           *demoData
	bySteamID      map[uint64]int
	pending        []csgoPendingShot
	lastTick       int
	round          int
	roundStartTick int
	afterRoundEnd  bool
	lastHeld       map[int]heldGun
	diedSince      map[int]bool
	lastClip       map[uint64]int
	shots          []*shot
}

func (c *csgoCollector) trackOf(player *common.Player) int {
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

func csgoInt(entity sendtables.Entity, name string) (int, bool) {
	if entity == nil {
		return 0, false
	}
	value, ok := entity.PropertyValue(name)
	return value.IntVal, ok
}

func csgoFloat32(entity sendtables.Entity, name string) (float32, bool) {
	if entity == nil {
		return 0, false
	}
	value, ok := entity.PropertyValue(name)
	return value.FloatVal, ok
}

// csgoOwnedBy tells if the weapon's owner field names the player. GOTV demos leave it empty on a gun picked up from
// the ground, and that gun's clip, last shot time and penalty stop updating.
func csgoOwnedBy(weapon *common.Equipment, player *common.Player) bool {
	if weapon == nil || weapon.Entity == nil || player.Entity == nil {
		return false
	}
	owner, ok := csgoInt(weapon.Entity, "m_hOwnerEntity")
	return ok && owner&0x7FF == player.Entity.ID()
}

func csgoWeaponState(player *common.Player, weapon *common.Equipment) (w *weaponSpeed, maxSpeed float64, scoped bool,
	k int) {
	if weapon == nil || weapon.Entity == nil {
		return nil, 0, false, 0
	}
	index, ok := csgoInt(weapon.Entity, csgoFieldItemDefinitionIndex)
	if !ok {
		return nil, 0, false, 0
	}
	if w = findWeaponIn(csgoWeaponSpeeds, index); w == nil {
		return nil, 0, false, 0
	}
	mode, hasMode := csgoInt(weapon.Entity, "m_weaponMode")
	maxSpeed, scoped = w.maxSpeed(hasMode, mode, player.IsScoped())
	return w, maxSpeed, scoped, w.modeIndex(hasMode, mode, player.IsScoped())
}

func csgoIsGun(e *common.Equipment) bool {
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

func csgoClipOf(player *common.Player) (int, bool) {
	weapon := player.ActiveWeapon()
	if weapon == nil || weapon.Entity == nil {
		return 0, false
	}
	return weapon.AmmoInMagazine(), true
}

func collectCSGO(path string) (data *demoData, err error) {
	in, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer in.Close()

	parser := demoinfocs.NewParser(in)
	defer parser.Close()

	data = &demoData{
		path:       path,
		game:       gameCSGO,
		weaponData: csgoWeaponDataSource,
		roundEnds:  map[int]int{},
		warnings:   map[string]int{},
		diag:       collectDiagnostics{walkPercent: map[int]int{}},
		shotSource: shotSourceWeaponFire,
	}
	c := &csgoCollector{parser: parser, data: data, bySteamID: map[uint64]int{}, lastTick: -1,
		lastHeld: map[int]heldGun{}, diedSince: map[int]bool{}, lastClip: map[uint64]int{}}

	header, err := parser.ParseHeader()
	if err != nil {
		return nil, fmt.Errorf("parsing %s: %w", path, err)
	}
	data.mapName, data.server = header.MapName, header.ServerName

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
			!csgoIsGun(e.Weapon) {
			return
		}
		c.pending = append(c.pending, csgoPendingShot{tick: state.IngameTick(), shooter: e.Shooter, weapon: e.Weapon})
	})

	parser.RegisterEventHandler(func(e events.PlayerHurt) {
		if c.round == 0 || parser.GameState().IsWarmupPeriod() || !csgoIsGun(e.Weapon) {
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
			c.recordTick(tick, state.Participants().Playing())
		}
		c.pending = c.pending[:0]
		for _, player := range state.Participants().Playing() {
			if clip, ok := csgoClipOf(player); ok {
				c.lastClip[player.SteamID64] = clip
			} else {
				delete(c.lastClip, player.SteamID64)
			}
		}
	})

	parseErr := parser.ParseToEnd()
	if parseErr != nil && !errors.Is(parseErr, demoinfocs.ErrUnexpectedEndOfDemo) {
		return nil, fmt.Errorf("parsing %s: %w", path, parseErr)
	}
	data.truncated = parseErr != nil
	if data.tickRate = parser.TickRate(); data.tickRate <= 0 {
		return nil, fmt.Errorf("%s: no tick rate", path)
	}
	data.lastTick = c.lastTick
	data.shots = c.shots
	data.diag.weaponFireShots = len(c.shots)
	for _, sh := range data.shots {
		if sh.weapon.hasScopedSpeed() {
			data.diag.sniperShots++
			if sh.scopeFlip {
				data.diag.sniperScopeFlips++
			}
		}
	}
	return data, nil
}

func (c *csgoCollector) completeShot(p csgoPendingShot) {
	player := c.trackOf(p.shooter)
	if before, seen := c.lastClip[p.shooter.SteamID64]; seen && before == 0 {
		if now, ok := csgoClipOf(p.shooter); ok && now == 0 {
			c.data.diag.weaponFireDry++
			return
		}
	}
	fired := p.weapon
	w, maxSpeed, scoped, k := csgoWeaponState(p.shooter, fired)
	if w == nil {
		fired = p.shooter.ActiveWeapon()
		w, maxSpeed, scoped, k = csgoWeaponState(p.shooter, fired)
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

	shooter := p.shooter
	eye := shooter.PositionEyes()
	sh := &shot{
		tick:            p.tick,
		round:           c.round,
		roundTicks:      p.tick - c.roundStartTick,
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
		scopeFlip:       scoped != scopedAfter,
		modeIndex:       k,
	}
	mode, _ := csgoInt(fired.Entity, "m_weaponMode")
	sh.weaponMode = clampMode(mode)
	penalty, _ := csgoFloat32(fired.Entity, "m_fAccuracyPenalty")
	sh.accuracyPenalty = float64(penalty)
	if ok {
		sh.penaltyBefore, sh.hasPenaltyBefore = before.penalty, before.hasPenalty
	}
	if !csgoOwnedBy(fired, shooter) {
		c.data.diag.shotsFrozenWeapon++
	}
	c.shots = append(c.shots, sh)
}

func (c *csgoCollector) recordTick(tick int, players []*common.Player) {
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
		if p.Entity == nil {
			continue
		}
		living = append(living, alive{p, c.trackOf(p)})
	}

	for _, a := range living {
		p := a.player
		velocity := p.Velocity()
		position := p.Position()
		eye := p.PositionEyes()

		var masks [2]uint64
		for k, name := range []string{"m_bSpottedByMask.000", "m_bSpottedByMask.001"} {
			if value, ok := csgoInt(p.Entity, name); ok {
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
			pawn:      int32(p.Entity.ID()),
			newLife:   c.diedSince[a.index],
		}
		delete(c.diedSince, a.index)
		active := p.ActiveWeapon()
		s.item = -1
		if active != nil && active.Entity != nil {
			if index, ok := csgoInt(active.Entity, csgoFieldItemDefinitionIndex); ok && index > 0 {
				s.item = index
			}
		}
		w, maxSpeed, scoped, k := csgoWeaponState(p, active)
		if w != nil {
			s.item, s.mode = w.itemDefinitionIndex, int8(k)
			s.penalty, s.hasPenalty = csgoFloat32(active.Entity, "m_fAccuracyPenalty")
			s.hasPenalty = s.hasPenalty && csgoOwnedBy(active, p)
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
