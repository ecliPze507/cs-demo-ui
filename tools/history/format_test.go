package main

import (
	"bytes"
	"encoding/binary"
	"math"
	"strings"
	"testing"
)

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
	if err := writeFile(&out, header, players, rows, nil); err != nil {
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
	for at, want := range map[int]uint32{8: 5, 12: headerSize, 16: playerEntrySize, 20: recordSize, 24: 2,
		28: 100, 32: 3, 48: flagShotsFromGameEvents, 88: 0, 92: 80} {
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

// Version 5's shot table, as hud_history_file.cpp reads it: after the records, sorted by tick and player.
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
	if err := writeFile(&out, header, players, rows, shots); err != nil {
		t.Fatal(err)
	}
	data := out.Bytes()
	table := headerSize + 3*playerEntrySize + 3*3*recordSize
	if want := table + 4*shotEntrySize; len(data) != want {
		t.Fatalf("%d bytes, want %d", len(data), want)
	}
	u32 := func(at int) uint32 { return binary.LittleEndian.Uint32(data[at:]) }
	f32 := func(at int) float32 { return math.Float32frombits(u32(at)) }
	for at, want := range map[int]uint32{8: 5, 48: flagShotTable, 88: 4, 92: 80} {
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
	if err := writeFile(&bytes.Buffer{}, header, players, rows, good); err != nil {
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
		err := writeFile(&bytes.Buffer{}, h, players, rows, c.shots)
		if err == nil || !strings.Contains(err.Error(), c.error) {
			t.Errorf("%s: %v, want %q", name, err, c.error)
		}
	}
	// Without the table the counts are the records' own (weapon_fire or m_fLastShotTime).
	if err := writeFile(&bytes.Buffer{}, fileHeader{firstTick: 100, tickCount: 3}, players, rows, nil); err != nil {
		t.Error(err)
	}
}

func TestPutStringCutsAtCharacterBoundary(t *testing.T) {
	out := make([]byte, 6)
	putString(out, "abcdé") // é is two bytes: 5 + 1 doesn't fit with the NUL
	if got := string(bytes.TrimRight(out, "\x00")); got != "abcd" {
		t.Errorf("%q", got)
	}
}
