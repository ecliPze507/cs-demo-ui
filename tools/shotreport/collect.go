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
}

type collectDiagnostics struct {
	// Shots with a weapon the table doesn't know, or no weapon entity at all; left out.
	shotsUnknownWeapon int
	// Speed as a percentage of the max speed while shift-walking on the ground (and not ducking), in 1% bins, to
	// check walkSpeedFraction.
	walkPercent map[int]int
	// Sniper shots, and those whose scope state on the tick before differs from the shot's tick.
	sniperShots      int
	sniperScopeFlips int
}

// pendingShot is a shot seen during a tick's entity updates; it's completed when the tick's frame is done, once every
// entity has its new state.
type pendingShot struct {
	tick    int
	shooter *common.Player
	weapon  *common.Equipment
}

type collector struct {
	parser         *demoinfocs.Parser
	data           *demoData
	bySteamID      map[uint64]int
	pending        []pendingShot
	lastTick       int
	round          int
	roundStartTick int
	afterRoundEnd  bool
	// Each track's scope state at the end of the last tick it was alive.
	lastScoped map[int]scopeState
}

type scopeState struct {
	tick   int
	scoped bool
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

func floatProperty(entity *sendtables.Entity, name string) float64 {
	if entity == nil {
		return 0
	}
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return 0
	}
	if v, ok := value.Any.(float32); ok {
		return float64(v)
	}
	return 0
}

// weaponState is the weapon's table entry and its current max speed and threshold.
func weaponState(player *common.Player, weapon *common.Equipment) (w *weaponSpeed, maxSpeed float64, scoped bool) {
	if weapon == nil || weapon.Entity == nil {
		return nil, 0, false
	}
	index, ok := intProperty(weapon.Entity, "m_iItemDefinitionIndex")
	if !ok {
		return nil, 0, false
	}
	w = findWeapon(index)
	if w == nil {
		return nil, 0, false
	}
	mode, hasMode := intProperty(weapon.Entity, "m_weaponMode")
	maxSpeed, scoped = w.maxSpeed(hasMode, mode, player.IsScoped())
	return w, maxSpeed, scoped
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
		lastScoped: map[int]scopeState{}}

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
		if c.round == 0 || state.IsWarmupPeriod() || e.Shooter == nil || e.Shooter.SteamID64 == 0 || e.Weapon == nil {
			return
		}
		switch e.Weapon.Type.Class() {
		case common.EqClassPistols, common.EqClassSMG, common.EqClassHeavy, common.EqClassRifle:
		default:
			return
		}
		c.pending = append(c.pending, pendingShot{tick: state.IngameTick(), shooter: e.Shooter, weapon: e.Weapon})
	})

	parser.RegisterEventHandler(func(e events.PlayerHurt) {
		if c.round == 0 || parser.GameState().IsWarmupPeriod() || e.Weapon == nil {
			return
		}
		switch e.Weapon.Type.Class() {
		case common.EqClassPistols, common.EqClassSMG, common.EqClassHeavy, common.EqClassRifle:
		default:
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
			weapon: weapon, headshot: e.IsHeadshot, wallbang: e.IsWallBang(),
		})
	})

	parser.RegisterEventHandler(func(events.FrameDone) {
		state := parser.GameState()
		tick := state.IngameTick()
		if tick <= 0 || tick == c.lastTick {
			return
		}
		c.lastTick = tick
		if c.round == 0 || state.IsWarmupPeriod() {
			c.pending = c.pending[:0]
			return
		}

		for _, p := range c.pending {
			c.completeShot(p)
		}
		c.pending = c.pending[:0]
		c.recordTick(tick, state.Participants().Playing())
	})

	parseErr := parser.ParseToEnd(context.Background())
	if parseErr != nil && !errors.Is(parseErr, demoinfocs.ErrUnexpectedEndOfDemo) {
		return nil, fmt.Errorf("parsing %s: %w", path, parseErr)
	}
	data.truncated = parseErr != nil
	data.tickRate = parser.TickRate()
	data.lastTick = c.lastTick
	return data, nil
}

// completeShot turns a pending shot into a shot, with the shooter's state at the end of the shot's tick.
func (c *collector) completeShot(p pendingShot) {
	player := c.trackOf(p.shooter)
	if player < 0 {
		return
	}
	w, maxSpeed, scoped := weaponState(p.shooter, p.weapon)
	if w == nil {
		// The event's weapon may lack its entity; the active weapon is the one that fired.
		w, maxSpeed, scoped = weaponState(p.shooter, p.shooter.ActiveWeapon())
	}
	if w == nil || !w.category.isGun() {
		c.data.diag.shotsUnknownWeapon++
		return
	}
	// A bolt-action sniper drops out of its scope on the tick it fires (about half the AWP shots in the M4 corpus
	// show it), so the tick before says whether the shot was scoped.
	if w.maxSpeedScoped != w.maxSpeedUnscoped {
		c.data.diag.sniperShots++
		if previous, ok := c.lastScoped[player]; ok && previous.tick == p.tick-1 && previous.scoped != scoped {
			c.data.diag.sniperScopeFlips++
			scoped = previous.scoped
			maxSpeed = w.maxSpeedUnscoped
			if scoped {
				maxSpeed = w.maxSpeedScoped
			}
		}
	}

	var weaponEntity *sendtables.Entity
	if p.weapon != nil {
		weaponEntity = p.weapon.Entity
	}
	eye, _ := p.shooter.PositionEyes()
	weaponMode := 0
	if mode, ok := intProperty(weaponEntity, "m_weaponMode"); ok && mode == 1 {
		weaponMode = 1
	}
	c.data.shots = append(c.data.shots, &shot{
		tick:            p.tick,
		round:           c.round,
		roundTime:       float64(p.tick - c.roundStartTick),
		afterRoundEnd:   c.afterRoundEnd,
		player:          player,
		slot:            p.shooter.EntityID,
		team:            int(p.shooter.Team),
		weapon:          w,
		weaponMode:      weaponMode,
		scoped:          scoped,
		maxSpeed:        maxSpeed,
		threshold:       accuracyThreshold(maxSpeed),
		ducking:         p.shooter.IsDucking(),
		walking:         p.shooter.IsWalking(),
		accuracyPenalty: floatProperty(weaponEntity, "m_fAccuracyPenalty"),
		eye:             [3]float64{eye.X, eye.Y, eye.Z},
		view:            viewVector(float64(p.shooter.ViewDirectionY()), float64(p.shooter.ViewDirectionX())),
	})
}

// recordTick adds a sample for every living player, with who has them spotted.
func (c *collector) recordTick(tick int, players []*common.Player) {
	type alive struct {
		player *common.Player
		index  int
	}
	living := make([]alive, 0, len(players))
	for _, p := range players {
		if p.SteamID64 == 0 || !p.IsAlive() || p.PlayerPawnEntity() == nil {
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
		}
		t := c.data.tracks[a.index]
		t.samples = append(t.samples, s)

		w, maxSpeed, scoped := weaponState(p, p.ActiveWeapon())
		c.lastScoped[a.index] = scopeState{tick: tick, scoped: scoped}
		if w != nil && w.category.isGun() && p.IsWalking() && s.onGround && !p.IsDucking() && maxSpeed > 0 {
			c.data.diag.walkPercent[int(math.Round(100*s.speed/maxSpeed))]++
		}
	}
}
