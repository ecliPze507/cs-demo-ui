package main

import (
	"bufio"
	"encoding/binary"
	"fmt"
	"io"
	"math"
)

// The history file (.hudhist) the plugin reads to draw the graph after a seek: every player's state on every demo
// tick, laid out so one player's stretch of ticks is one read. hud_history_file.h in the plugin reads it; the plugin's
// tests read tests/fixtures/history.hudhist, which TestFixture writes. All numbers little-endian.
//
//	header   headerSize bytes (see writeFile)
//	players  playerCount entries of playerEntrySize bytes: Steam ID, controller entity index, name
//	records  playerCount x tickCount records of recordSize bytes, player by player, tick by tick from firstTick
//	shots    shotCount entries of shotEntrySize bytes (with flagShotTable): the game's own record of each gun shot,
//	         sorted by tick and player (see shotEntry)
//	kills    killCount entries of killEntrySize bytes: every death the game reported (player_death), by tick (see
//	         killEntry)
//	kicks    kickCount entries of kickEntrySize bytes: each hit punch's start, sorted by tick and player (see kickEntry)
const (
	fileMagic             = "HUDHIST\x00"
	fileVersion           = 9   // what each version added, and which ones the plugin reads: docs/history.md
	headerSize            = 112 // 104 before version 9
	headerShotCountAt     = 88
	headerShotEntrySizeAt = 92
	headerKillCountAt     = 96
	headerKillEntrySizeAt = 100
	headerKickCountAt     = 104
	headerKickEntrySizeAt = 108
	playerEntrySize       = 64
	recordSize            = 28 // 24 before version 8
	shotEntrySize         = 80
	killEntrySize         = 64
	kickEntrySize         = 24
	killWeaponSize        = 28
	nameSize              = 48
	mapNameSize           = 32
)

// Header flags.
const (
	// Shots come from the server's weapon_fire game events; without it or flagShotTable, from the weapons'
	// m_fLastShotTime changes.
	flagShotsFromGameEvents = 1 << 0
	// Shots come from the server's FireBullets records (CMsgTEFireBullets), one per trigger pull, and the shot table
	// after the records holds each one: a record's shots count is the table's for its player and tick.
	flagShotTable = 1 << 1
)

// Shot entry flags.
const (
	shotHasExtra    = 1 << 0 // the record had its Extra (matchmaking demos): inaccuracyMove, inaccuracyAir, aim punch
	shotShooterDied = 1 << 1 // the shooter's pawn was dead at the end of the shot's tick: he fired on the tick he died
	// The record's mode is 1: the weapon's secondary mode as fired (scoped, burst, silencer off); the Dual Berettas'
	// is the hand. Rule F's mode (SPEC revision 3).
	shotModeSecondary = 1 << 2
	// The shot took health from an enemy (matchHurts, the shot report's hit): it connected, whatever its verdict.
	// Version 7.
	shotHitsEnemy = 1 << 3
)

// Record flags.
const (
	recordPresent     = 1 << 0 // the player had a pawn on this tick
	recordAlive       = 1 << 1 // the pawn's m_lifeState is 0
	recordHasVelocity = 1 << 2 // m_vecServerVelocity was read
	recordHasButtons  = 1 << 3 // the demo had sent this player's keys by this tick
	recordHasModifier = 1 << 4 // m_flVelocityModifier was read on this tick and the one before, alive on both
	recordHit         = 1 << 5 // it dropped since the tick before: the player was hit (hud_hits.h)
	// The match is on: a round's freeze time has ended outside warmup, and it isn't warmup now. What the shot report
	// counts (tools/shotreport), and what the plugin's bad-shot steps and the launcher's summary count.
	recordInMatch = 1 << 6
	// m_flVelocityModifier was read on this tick, alive: record.modifier holds it (version 8). TAGGED's value on a
	// tick the HUD hasn't read yet (the player's own tick with TrueView, validation.md finding 55).
	recordModifierRead = 1 << 7
)

// hitMinDrop is kHudHitMinDrop in the plugin: a smaller fall of the modifier isn't a hit.
const hitMinDrop = 0.001

// flDucking is FL_DUCKING in the pawn's m_fFlags (kFlDucking in the plugin).
const flDucking = 1 << 1

// A tri-state value packed into 2 bits: 0 unknown, 1 false, 2 true.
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

// record is one player's state on one tick.
type record struct {
	vx, vy     float32 // m_vecServerVelocity
	buttons    uint64  // the keys of the user command the server ran on this tick (InputBitMask_t)
	itemDef    uint16  // the active weapon's m_iItemDefinitionIndex, 0 none
	pawnIndex  uint16  // the pawn's entity index, 0 none
	flags      uint8
	onGround   triState // m_hGroundEntity set
	isScoped   triState // the pawn's m_bIsScoped
	weaponMode triState // the active weapon's m_weaponMode: no = 0 (primary), yes = 1 (secondary)
	isCrouched triState // the pawn's FL_DUCKING in m_fFlags: the plugin's burst rule times recovery by it (hud_recovery.h)
	shots      uint8    // gun shots fired on this tick
	modifier   float32  // m_flVelocityModifier, with recordModifierRead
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

// shotEntry is one gun shot as the game recorded it (CMsgTEFireBullets, docs/history.md), with the shooter's fields
// the HUD's rules judge it by. NaN: unknown (no Extra, or a field the demo doesn't have).
type shotEntry struct {
	playerIndex uint32 // into the player table
	tick        int32  // demo tick, as the records: the tick the record arrived with, the shot's tick
	itemDef     uint16 // the record's item_def_index
	flags       uint16 // shotHasExtra, shotShooterDied, shotModeSecondary, shotHitsEnemy
	inaccuracy  float32
	spread      float32
	// The firing weapon's networked m_flRecoilIndex at the end of the tick before, which times the shot tick's own
	// recovery when it ran before the shot. Not the record's recoil_index: that has decayed one tick more on exactly
	// those shots (by it, 4 of 281 such matchmaking shots crossed an integer and got Extra's verdict wrong).
	recoilIndexBefore float32
	// The record's Extra: the movement and air terms of the inaccuracy.
	inaccuracyMove float32
	inaccuracyAir  float32
	// The firing weapon's m_fAccuracyPenalty at the end of the tick before the shot, and at the end of the shot's tick
	// (after the shot: it includes the shot's own firing penalty).
	penaltyBefore float32
	penaltyAfter  float32
	// The hit punch, the pawn's m_pAimPunchServices.m_unpredictableBaseAngle (pitch, yaw, roll), at the end of the
	// tick before and of the shot's tick, each with the shot's attack time minus that punch's base time
	// (m_unpredictableBaseTick / 2), in ticks. The attack time is m_predictableBaseTick / 2 +
	// m_predictableBaseTickInterpAmount - 0.5 of the shot's tick: the shot writes that base half a tick after itself.
	punchBefore      [3]float32
	punchSinceBefore float32
	punchAfter       [3]float32
	punchSinceAfter  float32
	// The record's Extra: the aim punch at the shot (pitch, yaw). The plugin doesn't read them.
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

// Kill entry flags.
const (
	killHeadshot      = 1 << 0
	killWallbang      = 1 << 1 // through a wall or another object
	killThroughSmoke  = 1 << 2
	killNoScope       = 1 << 3
	killAttackerBlind = 1 << 4
	killTeamKill      = 1 << 5 // killer and victim on the same team
	killInMatch       = 1 << 6 // as recordInMatch: not warmup, nor before the first round
	killFlashAssist   = 1 << 7
	killAfterPlant    = 1 << 8 // the bomb was planted in this round before the kill: CS2's clock shows the bomb then
)

// noPlayer is a kill entry's "no player": the world killed (a fall, the bomb), or nobody assisted.
const noPlayer = math.MaxUint32

// killEntry is one death as the game reported it (player_death), with what the kill sheet and the panel's kill steps
// show. The plugin works out where the fight started from the shot table (hud_kills.h).
type killEntry struct {
	tick     int32  // demo tick, as the records
	killer   uint32 // into the player table, noPlayer for the world
	victim   uint32
	assister uint32 // noPlayer for none
	itemDef  uint16 // the killing weapon's m_iItemDefinitionIndex, 0 unknown (a grenade's entity is often gone)
	flags    uint16
	round    uint16 // 1 for the first round, as CS2 counts them; 0 unknown
	// Seconds since this round's freeze time ended, and the round's length (m_iRoundTime): CS2's clock shows their
	// difference. NaN unknown (warmup, freeze time).
	roundSeconds     float32
	roundTimeSeconds float32
	distance         float32 // units between killer and victim, NaN unknown
	weapon           string  // the game's name for the weapon ("AK-47", "HE Grenade", "World")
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

// kickEntry is one hit punch's start (version 9): a tick on which the pawn's m_pAimPunchServices.m_unpredictableBaseTick
// changed to another value than 0, on the pawn of the tick before. The plugin times the punch's decay from it
// (HudHitPunchTicksUntil). A body hit sets it on the damage tick; arm, leg and helmeted head hits set nothing.
type kickEntry struct {
	playerIndex uint32     // into the player table
	tick        int32      // demo tick, as the records
	angle       [3]float32 // m_unpredictableBaseAngle at the end of the tick (pitch, yaw, roll)
}

func (k kickEntry) encode(out []byte) {
	clear(out)
	binary.LittleEndian.PutUint32(out[0:], k.playerIndex)
	binary.LittleEndian.PutUint32(out[4:], uint32(k.tick))
	for i := 0; i < 3; i++ {
		binary.LittleEndian.PutUint32(out[8+4*i:], math.Float32bits(k.angle[i]))
	}
}

// unknownFloat is the shot table's "unknown".
var unknownFloat = float32(math.NaN())

// putString copies s into out, cut at a UTF-8 boundary so it always ends with a NUL.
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

// writeFile writes the file. shots is the shot table, sorted by tick and player; with flagShotTable, every record's
// shots count must be the table's for its player and tick. kills is the kill table, sorted by tick; kicks the hit
// punch table, sorted by tick and player.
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

// checkKickTable checks what the plugin relies on: kicks sorted by tick and player, inside the file.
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

// checkKillTable checks what the plugin relies on: kills sorted by tick, inside the file, naming players of the table.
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

// checkShotTable checks what the plugin relies on: entries sorted by tick and player and inside the file, and, with
// flagShotTable, each record's shots count equal to the table's.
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
