package main

import (
	"bufio"
	"encoding/binary"
	"fmt"
	"io"
	"math"
)

// The history file (.hudhist) the plugin reads to draw the graph after a seek: every player's state on every demo
// tick, laid out so one player's stretch of ticks is one read. hud_history_file.h in the plugin reads the same layout;
// keep the two in sync. All numbers little-endian.
//
//	header   headerSize bytes (see writeHeader)
//	players  playerCount entries of playerEntrySize bytes: Steam ID, controller entity index, name
//	records  playerCount x tickCount records of recordSize bytes, player by player, tick by tick from firstTick
const (
	fileMagic       = "HUDHIST\x00"
	fileVersion     = 4 // 2: the hit flags (recordHasModifier, recordHit); 3: recordInMatch; 4: isCrouched. The plugin still reads 1 to 3
	headerSize      = 96
	playerEntrySize = 64
	recordSize      = 24
	nameSize        = 48
	mapNameSize     = 32
)

// Header flags.
const (
	// Shots come from the server's weapon_fire game events; without it, from the weapons' m_fLastShotTime changes.
	flagShotsFromGameEvents = 1 << 0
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
	playerCount  uint32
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
}

func decodeRecord(in []byte) record {
	state := in[21]
	return record{
		vx:         math.Float32frombits(binary.LittleEndian.Uint32(in[0:])),
		vy:         math.Float32frombits(binary.LittleEndian.Uint32(in[4:])),
		buttons:    binary.LittleEndian.Uint64(in[8:]),
		itemDef:    binary.LittleEndian.Uint16(in[16:]),
		pawnIndex:  binary.LittleEndian.Uint16(in[18:]),
		flags:      in[20],
		onGround:   triState(state & 3),
		isScoped:   triState(state >> 2 & 3),
		weaponMode: triState(state >> 4 & 3),
		isCrouched: triState(state >> 6 & 3),
		shots:      in[22],
	}
}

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

func writeFile(w io.Writer, header fileHeader, players []playerEntry, records [][]record) error {
	if len(players) != len(records) {
		return fmt.Errorf("%d players but %d record rows", len(players), len(records))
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
	return buffered.Flush()
}
