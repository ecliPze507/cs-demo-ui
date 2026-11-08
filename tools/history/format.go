package main

import (
	"bufio"
	"encoding/binary"
	"fmt"
	"io"
	"math"
)

// The history file hud_history_file.h reads. Layout and versions: docs/history.md.
const (
	fileMagic             = "HUDHIST\x00"
	fileVersion           = 9
	headerSize            = 112
	headerShotCountAt     = 88
	headerShotEntrySizeAt = 92
	headerKillCountAt     = 96
	headerKillEntrySizeAt = 100
	headerKickCountAt     = 104
	headerKickEntrySizeAt = 108
	playerEntrySize       = 64
	recordSize            = 28
	shotEntrySize         = 80
	killEntrySize         = 64
	kickEntrySize         = 24
	killWeaponSize        = 28
	nameSize              = 48
	mapNameSize           = 32
)

const (
	// Shots from weapon_fire events; with neither flag, from m_fLastShotTime changes.
	flagShotsFromGameEvents = 1 << 0
	// Shots from FireBullets records: a record's shots count is the shot table's for its player and tick.
	flagShotTable = 1 << 1
)

const (
	shotHasExtra    = 1 << 0 // inaccuracyMove, inaccuracyAir and aimPunch* are set
	shotShooterDied = 1 << 1 // dead at the end of the shot's tick
	// The record's mode is 1 (Rule F).
	shotModeSecondary = 1 << 2
	// Took health from an enemy, paired as the shot report's matchHits does (matchHurts).
	shotHitsEnemy = 1 << 3
)

const (
	recordPresent     = 1 << 0 // a pawn on this tick
	recordAlive       = 1 << 1 // m_lifeState 0
	recordHasVelocity = 1 << 2 // vx, vy read
	recordHasButtons  = 1 << 3 // the demo had sent this player's keys by this tick
	recordHasModifier = 1 << 4 // m_flVelocityModifier read on this tick and the one before, alive on both
	recordHit         = 1 << 5 // the modifier dropped since the tick before (hud_hits.h)
	// A round's freeze time has ended outside warmup, and it isn't warmup now.
	recordInMatch = 1 << 6
	// modifier read on this tick, alive.
	recordModifierRead = 1 << 7
)

// kHudHitMinDrop in the plugin.
const hitMinDrop = 0.001

// FL_DUCKING in m_fFlags, kFlDucking in the plugin.
const flDucking = 1 << 1

type triState uint8

const (
	unknown triState = 0
	no      triState = 1
	yes     triState = 2
)

func triOf(value, known bool) triState {
	switch {
	case !known:
		return unknown
	case value:
		return yes
	default:
		return no
	}
}

type fileHeader struct {
	firstTick    int32
	tickCount    int32
	tickInterval float32
	demoSize     uint64
	flags        uint32
	mapName      string
}

type playerEntry struct {
	steamID         uint64
	controllerIndex uint32
	name            string
}

type record struct {
	vx, vy     float32 // m_vecServerVelocity
	buttons    uint64  // InputBitMask_t of the user command the server ran on this tick
	itemDef    uint16  // the active weapon's m_iItemDefinitionIndex, 0 none
	pawnIndex  uint16  // 0 none
	flags      uint8
	onGround   triState // m_hGroundEntity set
	isScoped   triState // m_bIsScoped
	weaponMode triState // m_weaponMode: no 0, yes 1
	isCrouched triState // FL_DUCKING
	shots      uint8
	modifier   float32 // m_flVelocityModifier, with recordModifierRead
}

func (r record) encode(out []byte) {
	binary.LittleEndian.PutUint32(out[0:], math.Float32bits(r.vx))
	binary.LittleEndian.PutUint32(out[4:], math.Float32bits(r.vy))
	binary.LittleEndian.PutUint64(out[8:], r.buttons)
	binary.LittleEndian.PutUint16(out[16:], r.itemDef)
	binary.LittleEndian.PutUint16(out[18:], r.pawnIndex)
	out[20] = r.flags
	out[21] = uint8(r.onGround) | uint8(r.isScoped)<<2 | uint8(r.weaponMode)<<4 | uint8(r.isCrouched)<<6
	out[22] = r.shots
	out[23] = 0
	modifier := float32(0)
	if r.flags&recordModifierRead != 0 {
		modifier = r.modifier
	}
	binary.LittleEndian.PutUint32(out[24:], math.Float32bits(modifier))
}

// shotEntry is a CMsgTEFireBullets record. NaN: unknown.
type shotEntry struct {
	playerIndex uint32
	tick        int32  // the tick the record arrived with
	itemDef     uint16 // the record's item_def_index
	flags       uint16
	inaccuracy  float32
	spread      float32
	// The firing weapon's m_flRecoilIndex at the end of the tick before, not the record's recoil_index (finding 39).
	recoilIndexBefore float32
	// Extra's movement and air terms.
	inaccuracyMove float32
	inaccuracyAir  float32
	// The firing weapon's m_fAccuracyPenalty at the end of the tick before and of the shot's tick.
	penaltyBefore float32
	penaltyAfter  float32
	// m_unpredictableBaseAngle at the end of the tick before and of the shot's tick, each with the shot's attack time
	// minus that punch's base time, in ticks.
	punchBefore      [3]float32
	punchSinceBefore float32
	punchAfter       [3]float32
	punchSinceAfter  float32
	// Extra's aim punch.
	aimPunchPitch float32
	aimPunchYaw   float32
}

func (s shotEntry) encode(out []byte) {
	f32 := func(at int, v float32) { binary.LittleEndian.PutUint32(out[at:], math.Float32bits(v)) }
	binary.LittleEndian.PutUint32(out[0:], s.playerIndex)
	binary.LittleEndian.PutUint32(out[4:], uint32(s.tick))
	binary.LittleEndian.PutUint16(out[8:], s.itemDef)
	binary.LittleEndian.PutUint16(out[10:], s.flags)
	f32(12, s.inaccuracy)
	f32(16, s.spread)
	f32(20, s.recoilIndexBefore)
	f32(24, s.inaccuracyMove)
	f32(28, s.inaccuracyAir)
	f32(32, s.penaltyBefore)
	f32(36, s.penaltyAfter)
	for i := 0; i < 3; i++ {
		f32(40+4*i, s.punchBefore[i])
		f32(56+4*i, s.punchAfter[i])
	}
	f32(52, s.punchSinceBefore)
	f32(68, s.punchSinceAfter)
	f32(72, s.aimPunchPitch)
	f32(76, s.aimPunchYaw)
}

const (
	killHeadshot      = 1 << 0
	killWallbang      = 1 << 1
	killThroughSmoke  = 1 << 2
	killNoScope       = 1 << 3
	killAttackerBlind = 1 << 4
	killTeamKill      = 1 << 5
	killInMatch       = 1 << 6 // as recordInMatch
	killFlashAssist   = 1 << 7
	killAfterPlant    = 1 << 8
)

const noPlayer = math.MaxUint32

// killEntry is a player_death event.
type killEntry struct {
	tick     int32
	killer   uint32 // noPlayer: the world
	victim   uint32
	assister uint32 // noPlayer: none
	itemDef  uint16 // 0 unknown
	flags    uint16
	round    uint16 // 1 for the first, as CS2 counts; 0 unknown
	// Since this round's freeze time ended, and m_iRoundTime. NaN unknown.
	roundSeconds     float32
	roundTimeSeconds float32
	distance         float32 // NaN unknown
	weapon           string
}

func (k killEntry) encode(out []byte) {
	clear(out)
	f32 := func(at int, v float32) { binary.LittleEndian.PutUint32(out[at:], math.Float32bits(v)) }
	binary.LittleEndian.PutUint32(out[0:], uint32(k.tick))
	binary.LittleEndian.PutUint32(out[4:], k.killer)
	binary.LittleEndian.PutUint32(out[8:], k.victim)
	binary.LittleEndian.PutUint32(out[12:], k.assister)
	binary.LittleEndian.PutUint16(out[16:], k.itemDef)
	binary.LittleEndian.PutUint16(out[18:], k.flags)
	binary.LittleEndian.PutUint16(out[20:], k.round)
	f32(24, k.roundSeconds)
	f32(28, k.roundTimeSeconds)
	f32(32, k.distance)
	putString(out[36:36+killWeaponSize], k.weapon)
}

// kickEntry is a tick on which m_unpredictableBaseTick changed to a value other than 0, on the same pawn.
type kickEntry struct {
	playerIndex uint32
	tick        int32
	angle       [3]float32 // m_unpredictableBaseAngle at the end of the tick
}

func (k kickEntry) encode(out []byte) {
	clear(out)
	binary.LittleEndian.PutUint32(out[0:], k.playerIndex)
	binary.LittleEndian.PutUint32(out[4:], uint32(k.tick))
	for i := 0; i < 3; i++ {
		binary.LittleEndian.PutUint32(out[8+4*i:], math.Float32bits(k.angle[i]))
	}
}

var unknownFloat = float32(math.NaN())

func putString(out []byte, s string) {
	n := len(s)
	if n > len(out)-1 {
		n = len(out) - 1
		for n > 0 && s[n]&0xC0 == 0x80 {
			n--
		}
	}
	copy(out, s[:n])
}

func writeFile(w io.Writer, header fileHeader, players []playerEntry, records [][]record, shots []shotEntry,
	kills []killEntry, kicks []kickEntry) error {
	if len(players) != len(records) {
		return fmt.Errorf("%d players but %d record rows", len(players), len(records))
	}
	if err := checkShotTable(header, players, records, shots); err != nil {
		return err
	}
	if err := checkKillTable(header, players, kills); err != nil {
		return err
	}
	if err := checkKickTable(header, players, kicks); err != nil {
		return err
	}
	buffered := bufio.NewWriterSize(w, 1<<20)

	head := make([]byte, headerSize)
	copy(head[0:8], fileMagic)
	binary.LittleEndian.PutUint32(head[8:], fileVersion)
	binary.LittleEndian.PutUint32(head[12:], headerSize)
	binary.LittleEndian.PutUint32(head[16:], playerEntrySize)
	binary.LittleEndian.PutUint32(head[20:], recordSize)
	binary.LittleEndian.PutUint32(head[24:], uint32(len(players)))
	binary.LittleEndian.PutUint32(head[28:], uint32(header.firstTick))
	binary.LittleEndian.PutUint32(head[32:], uint32(header.tickCount))
	binary.LittleEndian.PutUint32(head[36:], math.Float32bits(header.tickInterval))
	binary.LittleEndian.PutUint64(head[40:], header.demoSize)
	binary.LittleEndian.PutUint32(head[48:], header.flags)
	putString(head[56:56+mapNameSize], header.mapName)
	binary.LittleEndian.PutUint32(head[headerShotCountAt:], uint32(len(shots)))
	binary.LittleEndian.PutUint32(head[headerShotEntrySizeAt:], shotEntrySize)
	binary.LittleEndian.PutUint32(head[headerKillCountAt:], uint32(len(kills)))
	binary.LittleEndian.PutUint32(head[headerKillEntrySizeAt:], killEntrySize)
	binary.LittleEndian.PutUint32(head[headerKickCountAt:], uint32(len(kicks)))
	binary.LittleEndian.PutUint32(head[headerKickEntrySizeAt:], kickEntrySize)
	if _, err := buffered.Write(head); err != nil {
		return err
	}

	entry := make([]byte, playerEntrySize)
	for _, player := range players {
		clear(entry)
		binary.LittleEndian.PutUint64(entry[0:], player.steamID)
		binary.LittleEndian.PutUint32(entry[8:], player.controllerIndex)
		putString(entry[16:16+nameSize], player.name)
		if _, err := buffered.Write(entry); err != nil {
			return err
		}
	}

	out := make([]byte, recordSize)
	for p, row := range records {
		if len(row) != int(header.tickCount) {
			return fmt.Errorf("player %d has %d ticks, not %d", p, len(row), header.tickCount)
		}
		for _, r := range row {
			r.encode(out)
			if _, err := buffered.Write(out); err != nil {
				return err
			}
		}
	}

	entry = make([]byte, shotEntrySize)
	for _, s := range shots {
		s.encode(entry)
		if _, err := buffered.Write(entry); err != nil {
			return err
		}
	}

	entry = make([]byte, killEntrySize)
	for _, k := range kills {
		k.encode(entry)
		if _, err := buffered.Write(entry); err != nil {
			return err
		}
	}

	entry = make([]byte, kickEntrySize)
	for _, k := range kicks {
		k.encode(entry)
		if _, err := buffered.Write(entry); err != nil {
			return err
		}
	}
	return buffered.Flush()
}

func checkKickTable(header fileHeader, players []playerEntry, kicks []kickEntry) error {
	for i, k := range kicks {
		if int(k.playerIndex) >= len(players) || k.tick < header.firstTick || k.tick-header.firstTick >= header.tickCount {
			return fmt.Errorf("kick %d (player %d, tick %d) is outside the file", i, k.playerIndex, k.tick)
		}
		if i > 0 && (k.tick < kicks[i-1].tick || k.tick == kicks[i-1].tick && k.playerIndex <= kicks[i-1].playerIndex) {
			return fmt.Errorf("kick %d (player %d, tick %d) is out of order", i, k.playerIndex, k.tick)
		}
	}
	return nil
}

func checkKillTable(header fileHeader, players []playerEntry, kills []killEntry) error {
	inTable := func(p uint32) bool { return p == noPlayer || int(p) < len(players) }
	for i, k := range kills {
		if k.tick < header.firstTick || k.tick-header.firstTick >= header.tickCount {
			return fmt.Errorf("kill %d (tick %d) is outside the file", i, k.tick)
		}
		if int(k.victim) >= len(players) || !inTable(k.killer) || !inTable(k.assister) {
			return fmt.Errorf("kill %d (tick %d) names a player not in the table", i, k.tick)
		}
		if i > 0 && k.tick < kills[i-1].tick {
			return fmt.Errorf("kill %d (tick %d) is out of order", i, k.tick)
		}
	}
	return nil
}

func checkShotTable(header fileHeader, players []playerEntry, records [][]record, shots []shotEntry) error {
	if len(shots) > 0 && header.flags&flagShotTable == 0 {
		return fmt.Errorf("%d shots in the table but no flagShotTable", len(shots))
	}
	type key struct {
		player uint32
		tick   int32
	}
	counts := map[key]int{}
	for i, s := range shots {
		if int(s.playerIndex) >= len(players) || s.tick < header.firstTick || s.tick-header.firstTick >= header.tickCount {
			return fmt.Errorf("shot %d (player %d, tick %d) is outside the file", i, s.playerIndex, s.tick)
		}
		if i > 0 && (s.tick < shots[i-1].tick || s.tick == shots[i-1].tick && s.playerIndex < shots[i-1].playerIndex) {
			return fmt.Errorf("shot %d (player %d, tick %d) is out of order", i, s.playerIndex, s.tick)
		}
		counts[key{s.playerIndex, s.tick}]++
	}
	if header.flags&flagShotTable == 0 {
		return nil
	}
	for p, row := range records {
		for i, r := range row {
			tick := header.firstTick + int32(i)
			if want := counts[key{uint32(p), tick}]; int(r.shots) != want {
				return fmt.Errorf("player %d, tick %d: %d shots in the record, %d in the table", p, tick, r.shots, want)
			}
		}
	}
	return nil
}
