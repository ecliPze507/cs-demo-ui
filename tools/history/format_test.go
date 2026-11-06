package main

import (
	"bytes"
	"encoding/binary"
	"math"
	"strings"
	"testing"
)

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

func decodeShotEntry(in []byte) shotEntry {
	f32 := func(at int) float32 { return math.Float32frombits(binary.LittleEndian.Uint32(in[at:])) }
	s := shotEntry{
		playerIndex:       binary.LittleEndian.Uint32(in[0:]),
		tick:              int32(binary.LittleEndian.Uint32(in[4:])),
		itemDef:           binary.LittleEndian.Uint16(in[8:]),
		flags:             binary.LittleEndian.Uint16(in[10:]),
		inaccuracy:        f32(12),
		spread:            f32(16),
		recoilIndexBefore: f32(20),
		inaccuracyMove:    f32(24),
		inaccuracyAir:     f32(28),
		penaltyBefore:     f32(32),
		penaltyAfter:      f32(36),
		punchSinceBefore:  f32(52),
		punchSinceAfter:   f32(68),
		aimPunchPitch:     f32(72),
		aimPunchYaw:       f32(76),
	}
	for i := 0; i < 3; i++ {
		s.punchBefore[i], s.punchAfter[i] = f32(40+4*i), f32(56+4*i)
	}
	return s
}

func decodeKillEntry(in []byte) killEntry {
	f32 := func(at int) float32 { return math.Float32frombits(binary.LittleEndian.Uint32(in[at:])) }
	return killEntry{
		tick:             int32(binary.LittleEndian.Uint32(in[0:])),
		killer:           binary.LittleEndian.Uint32(in[4:]),
		victim:           binary.LittleEndian.Uint32(in[8:]),
		assister:         binary.LittleEndian.Uint32(in[12:]),
		itemDef:          binary.LittleEndian.Uint16(in[16:]),
		flags:            binary.LittleEndian.Uint16(in[18:]),
		round:            binary.LittleEndian.Uint16(in[20:]),
		roundSeconds:     f32(24),
		roundTimeSeconds: f32(28),
		distance:         f32(32),
		weapon:           string(bytes.TrimRight(in[36:36+killWeaponSize], "\x00")),
	}
}

// The layout hud_history_file.cpp reads: the offsets here are the plugin's.
func TestFileLayout(t *testing.T) {
	header := fileHeader{firstTick: 100, tickCount: 3, tickInterval: 1.0 / 64, demoSize: 461318231,
		flags: flagShotsFromGameEvents, mapName: "de_ancient"}
	players := []playerEntry{{steamID: 76561198246607476, controllerIndex: 9, name: "b1t"},
		{steamID: 0, controllerIndex: 3, name: "BOT Kurt with a name far too long to fit in forty-eight bytes"}}
	a := record{vx: -144.3, vy: 5.98, buttons: 0x8 | 1<<33, itemDef: 7, pawnIndex: 104,
		flags: recordPresent | recordAlive | recordHasVelocity | recordHasButtons, onGround: yes, isScoped: no,
		weaponMode: unknown, isCrouched: yes, shots: 2}
	rows := [][]record{{a, {}, a}, {{}, a, {}}}

	var out bytes.Buffer
	if err := writeFile(&out, header, players, rows, nil, nil); err != nil {
		t.Fatal(err)
	}
	data := out.Bytes()
	if want := headerSize + 2*playerEntrySize + 2*3*recordSize; len(data) != want {
		t.Fatalf("%d bytes, want %d", len(data), want)
	}
	if string(data[0:8]) != "HUDHIST\x00" {
		t.Errorf("magic %q", data[0:8])
	}
	u32 := func(at int) uint32 { return binary.LittleEndian.Uint32(data[at:]) }
	for at, want := range map[int]uint32{8: 6, 12: headerSize, 16: playerEntrySize, 20: recordSize, 24: 2,
		28: 100, 32: 3, 48: flagShotsFromGameEvents, 88: 0, 92: 80, 96: 0, 100: 64} {
		if got := u32(at); got != want {
			t.Errorf("header at %d: %d, want %d", at, got, want)
		}
	}
	if got := math.Float32frombits(u32(36)); got != 1.0/64 {
		t.Errorf("tick interval %v", got)
	}
	if got := binary.LittleEndian.Uint64(data[40:]); got != 461318231 {
		t.Errorf("demo size %d", got)
	}
	if got := string(bytes.TrimRight(data[56:88], "\x00")); got != "de_ancient" {
		t.Errorf("map %q", got)
	}

	second := headerSize + playerEntrySize
	if got := binary.LittleEndian.Uint64(data[headerSize:]); got != 76561198246607476 {
		t.Errorf("steam id %d", got)
	}
	if got := u32(second + 8); got != 3 {
		t.Errorf("controller %d", got)
	}
	name := data[second+16 : second+16+nameSize]
	if name[nameSize-1] != 0 || len(bytes.TrimRight(name, "\x00")) != nameSize-1 {
		t.Errorf("long name not cut to %d bytes with a NUL: %q", nameSize-1, name)
	}

	// Player 1, tick 101: record 1*3 + 1.
	at := headerSize + 2*playerEntrySize + 4*recordSize
	got := decodeRecord(data[at : at+recordSize])
	if got != a {
		t.Errorf("record read back as %+v, want %+v", got, a)
	}
	if data[at+21] != 2|1<<2|0<<4|2<<6 {
		t.Errorf("state byte %08b", data[at+21])
	}
	if empty := decodeRecord(data[at-recordSize : at]); empty != (record{}) {
		t.Errorf("empty record read back as %+v", empty)
	}
}

// sameBits compares entries bit for bit, so NaN (unknown) compares equal to NaN.
func sameBits(a, b shotEntry) bool {
	x, y := make([]byte, shotEntrySize), make([]byte, shotEntrySize)
	a.encode(x)
	b.encode(y)
	return bytes.Equal(x, y)
}

// The shot table, as hud_history_file.cpp reads it: after the records, sorted by tick and player.
func TestShotTableLayout(t *testing.T) {
	header := fileHeader{firstTick: 100, tickCount: 3, tickInterval: 1.0 / 64, flags: flagShotTable, mapName: "de_dust2"}
	players := []playerEntry{{steamID: 1, controllerIndex: 2, name: "a"}, {steamID: 3, controllerIndex: 4, name: "b"},
		{steamID: 5, controllerIndex: 6, name: "c"}}
	one, two := record{flags: recordPresent, shots: 1}, record{flags: recordPresent, shots: 2}
	rows := [][]record{{{}, one, {}}, {two, {}, {}}, {{}, one, {}}}
	nan := unknownFloat
	withExtra := shotEntry{playerIndex: 0, tick: 101, itemDef: 9, flags: shotHasExtra | shotModeSecondary,
		inaccuracy: 0.0169429, spread: 0.0006, recoilIndexBefore: 1.25, inaccuracyMove: 0.0084862, inaccuracyAir: 0,
		penaltyBefore: 0.0084567,
		penaltyAfter:  0.0162367, punchBefore: [3]float32{-3.564, 0.25, 27}, punchSinceBefore: 7.0714,
		punchAfter: [3]float32{-1.5, 0, -0.75}, punchSinceAfter: -0.4286, aimPunchPitch: -2.5, aimPunchYaw: 0.125}
	died := shotEntry{playerIndex: 1, tick: 100, itemDef: 4, flags: shotShooterDied, inaccuracy: 0.0056,
		spread: 0.002, recoilIndexBefore: 0, inaccuracyMove: nan, inaccuracyAir: nan, penaltyBefore: 0.0056,
		penaltyAfter: nan, punchBefore: [3]float32{0, 0, 0}, punchSinceBefore: 4252.0713,
		punchAfter: [3]float32{nan, nan, nan}, punchSinceAfter: nan, aimPunchPitch: nan, aimPunchYaw: nan}
	burst := died
	burst.flags = 0
	shots := []shotEntry{died, burst, withExtra, {playerIndex: 2, tick: 101, itemDef: 9}}

	var out bytes.Buffer
	if err := writeFile(&out, header, players, rows, shots, nil); err != nil {
		t.Fatal(err)
	}
	data := out.Bytes()
	table := headerSize + 3*playerEntrySize + 3*3*recordSize
	if want := table + 4*shotEntrySize; len(data) != want {
		t.Fatalf("%d bytes, want %d", len(data), want)
	}
	u32 := func(at int) uint32 { return binary.LittleEndian.Uint32(data[at:]) }
	f32 := func(at int) float32 { return math.Float32frombits(u32(at)) }
	for at, want := range map[int]uint32{8: 6, 48: flagShotTable, 88: 4, 92: 80, 96: 0} {
		if got := u32(at); got != want {
			t.Errorf("header at %d: %d, want %d", at, got, want)
		}
	}
	for i, want := range shots {
		if got := decodeShotEntry(data[table+i*shotEntrySize:]); !sameBits(got, want) {
			t.Errorf("entry %d read back as %+v, want %+v", i, got, want)
		}
	}

	// The third entry, field by field at the plugin's offsets.
	e := table + 2*shotEntrySize
	if u32(e) != 0 || int32(u32(e+4)) != 101 || binary.LittleEndian.Uint16(data[e+8:]) != 9 ||
		binary.LittleEndian.Uint16(data[e+10:]) != 1|4 {
		t.Errorf("entry head % x", data[e:e+12])
	}
	for at, want := range map[int]float32{12: 0.0169429, 16: 0.0006, 20: 1.25, 24: 0.0084862, 28: 0, 32: 0.0084567,
		36: 0.0162367, 40: -3.564, 44: 0.25, 48: 27, 52: 7.0714, 56: -1.5, 60: 0, 64: -0.75, 68: -0.4286, 72: -2.5,
		76: 0.125} {
		if got := f32(e + at); got != want {
			t.Errorf("entry at %d: %v, want %v", at, got, want)
		}
	}
	// Unknown is NaN.
	d := table
	if binary.LittleEndian.Uint16(data[d+10:]) != shotShooterDied || !math.IsNaN(float64(f32(d+24))) ||
		!math.IsNaN(float64(f32(d+36))) || !math.IsNaN(float64(f32(d+60))) || !math.IsNaN(float64(f32(d+76))) {
		t.Errorf("died entry % x", data[d:d+shotEntrySize])
	}
}

func TestShotTableMustMatchTheRecords(t *testing.T) {
	header := fileHeader{firstTick: 100, tickCount: 3, flags: flagShotTable}
	players := []playerEntry{{steamID: 1}, {steamID: 2}}
	rows := [][]record{{{}, {shots: 1}, {}}, {{}, {shots: 1}, {}}}
	good := []shotEntry{{playerIndex: 0, tick: 101}, {playerIndex: 1, tick: 101}}
	if err := writeFile(&bytes.Buffer{}, header, players, rows, good, nil); err != nil {
		t.Fatal(err)
	}
	for name, c := range map[string]struct {
		shots []shotEntry
		flags uint32
		error string
	}{
		"out of order":     {[]shotEntry{good[1], good[0]}, flagShotTable, "out of order"},
		"count differs":    {good[:1], flagShotTable, "1 shots in the record, 0 in the table"},
		"outside the file": {append(good, shotEntry{playerIndex: 1, tick: 103}), flagShotTable, "outside the file"},
		"unknown player":   {append(good, shotEntry{playerIndex: 2, tick: 102}), flagShotTable, "outside the file"},
		"no flag":          {good, 0, "no flagShotTable"},
	} {
		h := header
		h.flags = c.flags
		err := writeFile(&bytes.Buffer{}, h, players, rows, c.shots, nil)
		if err == nil || !strings.Contains(err.Error(), c.error) {
			t.Errorf("%s: %v, want %q", name, err, c.error)
		}
	}
	// Without the table the counts are the records' own (weapon_fire or m_fLastShotTime).
	if err := writeFile(&bytes.Buffer{}, fileHeader{firstTick: 100, tickCount: 3}, players, rows, nil, nil); err != nil {
		t.Error(err)
	}
}

// The kill table, as hud_history_file.cpp reads it: after the shot table, by tick.
func TestKillTableLayout(t *testing.T) {
	header := fileHeader{firstTick: 100, tickCount: 3, tickInterval: 1.0 / 64, flags: flagShotTable}
	players := []playerEntry{{steamID: 1, name: "a"}, {steamID: 2, name: "b"}}
	rows := [][]record{{{}, {shots: 1}, {}}, {{}, {}, {}}}
	shots := []shotEntry{{playerIndex: 0, tick: 101}}
	nan := unknownFloat
	headshot := killEntry{tick: 101, killer: 0, victim: 1, assister: noPlayer, itemDef: 7,
		flags: killHeadshot | killInMatch | killAfterPlant, round: 14, roundSeconds: 37.25, roundTimeSeconds: 115,
		distance: 512.5, weapon: "AK-47"}
	world := killEntry{tick: 102, killer: noPlayer, victim: 0, assister: noPlayer, roundSeconds: nan,
		roundTimeSeconds: nan, distance: nan, weapon: "World with a name far too long for the table"}
	kills := []killEntry{headshot, world}

	var out bytes.Buffer
	if err := writeFile(&out, header, players, rows, shots, kills); err != nil {
		t.Fatal(err)
	}
	data := out.Bytes()
	table := headerSize + 2*playerEntrySize + 2*3*recordSize + shotEntrySize
	if want := table + 2*killEntrySize; len(data) != want {
		t.Fatalf("%d bytes, want %d", len(data), want)
	}
	u32 := func(at int) uint32 { return binary.LittleEndian.Uint32(data[at:]) }
	u16 := func(at int) uint16 { return binary.LittleEndian.Uint16(data[at:]) }
	f32 := func(at int) float32 { return math.Float32frombits(u32(at)) }
	if u32(96) != 2 || u32(100) != killEntrySize {
		t.Errorf("header kill count %d, entry size %d", u32(96), u32(100))
	}
	// The first entry, field by field at the plugin's offsets.
	e := table
	if int32(u32(e)) != 101 || u32(e+4) != 0 || u32(e+8) != 1 || u32(e+12) != noPlayer || u16(e+16) != 7 ||
		u16(e+18) != killHeadshot|killInMatch|killAfterPlant || u16(e+20) != 14 {
		t.Errorf("entry head % x", data[e:e+24])
	}
	if f32(e+24) != 37.25 || f32(e+28) != 115 || f32(e+32) != 512.5 {
		t.Errorf("entry floats %v %v %v", f32(e+24), f32(e+28), f32(e+32))
	}
	if got := string(bytes.TrimRight(data[e+36:e+36+killWeaponSize], "\x00")); got != "AK-47" {
		t.Errorf("weapon %q", got)
	}
	w := table + killEntrySize
	if u32(w+4) != noPlayer || !math.IsNaN(float64(f32(w+24))) || data[w+killEntrySize-1] != 0 {
		t.Errorf("world entry % x", data[w:w+killEntrySize])
	}
	if got := decodeKillEntry(data[table:]); got != headshot {
		t.Errorf("read back as %+v, want %+v", got, headshot)
	}

	for name, c := range map[string]struct {
		kills []killEntry
		error string
	}{
		"out of order":     {[]killEntry{world, headshot}, "out of order"},
		"outside the file": {[]killEntry{{tick: 103, victim: 0, killer: noPlayer, assister: noPlayer}}, "outside the file"},
		"unknown victim":   {[]killEntry{{tick: 101, victim: 2, killer: 0, assister: noPlayer}}, "not in the table"},
		"unknown killer":   {[]killEntry{{tick: 101, victim: 0, killer: 5, assister: noPlayer}}, "not in the table"},
	} {
		err := writeFile(&bytes.Buffer{}, header, players, rows, shots, c.kills)
		if err == nil || !strings.Contains(err.Error(), c.error) {
			t.Errorf("%s: %v, want %q", name, err, c.error)
		}
	}
}

func TestPutStringCutsAtCharacterBoundary(t *testing.T) {
	out := make([]byte, 6)
	putString(out, "abcdé") // é is two bytes: 5 + 1 doesn't fit with the NUL
	if got := string(bytes.TrimRight(out, "\x00")); got != "abcd" {
		t.Errorf("%q", got)
	}
}
