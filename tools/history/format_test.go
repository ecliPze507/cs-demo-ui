package main

import (
	"bytes"
	"encoding/binary"
	"math"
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
	if err := writeFile(&out, header, players, rows); err != nil {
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
	for at, want := range map[int]uint32{8: fileVersion, 12: headerSize, 16: playerEntrySize, 20: recordSize, 24: 2,
		28: 100, 32: 3, 48: flagShotsFromGameEvents} {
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

func TestPutStringCutsAtCharacterBoundary(t *testing.T) {
	out := make([]byte, 6)
	putString(out, "abcdé") // é is two bytes: 5 + 1 doesn't fit with the NUL
	if got := string(bytes.TrimRight(out, "\x00")); got != "abcd" {
		t.Errorf("%q", got)
	}
}
