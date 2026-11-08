package main

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// fixtureFile holds what writeFile writes for fixtureParts. The plugin's unit tests read it field by field
// (test_history.cpp), so the reader is checked against this writer. After a change to the layout, rewrite it with
// HUD_UPDATE_FIXTURE=1 go test, then update test_history.cpp.
var fixtureFile = filepath.Join("..", "..", "tests", "fixtures", "history.hudhist")

// Every field set: three players (one a bot with a name too long for its entry), a shot table with and without Extra,
// a kill by a player and one by the world, and three hit punches, two on one tick.
func fixtureParts() (fileHeader, []playerEntry, [][]record, []shotEntry, []killEntry, []kickEntry) {
	header := fileHeader{firstTick: 100, tickCount: 3, tickInterval: 1.0 / 64, demoSize: 461318231,
		flags: flagShotTable, mapName: "de_ancient"}
	players := []playerEntry{{steamID: 76561198246607476, controllerIndex: 9, name: "b1t"},
		{steamID: 0, controllerIndex: 3, name: "BOT Kurt with a name far too long to fit in forty-eight bytes"},
		{steamID: 5, controllerIndex: 6, name: "c"}}
	a := record{vx: -144.3, vy: 5.98, buttons: 0x8 | 1<<33, itemDef: 7, pawnIndex: 104,
		flags: recordPresent | recordAlive | recordHasVelocity | recordHasButtons | recordInMatch, onGround: yes,
		isScoped: no, weaponMode: unknown, isCrouched: yes, shots: 1}
	b := record{vx: 0.5, vy: -250, itemDef: 9, pawnIndex: 200,
		flags:    recordPresent | recordAlive | recordHasVelocity | recordHasModifier | recordHit | recordModifierRead,
		onGround: no, isScoped: yes, weaponMode: yes, isCrouched: no, shots: 2, modifier: 0.265846}
	c := record{flags: recordPresent, shots: 1}
	rows := [][]record{{{}, a, {}}, {b, {}, {}}, {{}, c, {}}}
	nan := unknownFloat
	died := shotEntry{playerIndex: 1, tick: 100, itemDef: 4, flags: shotShooterDied, inaccuracy: 0.0056,
		spread: 0.002, recoilIndexBefore: 0, inaccuracyMove: nan, inaccuracyAir: nan, penaltyBefore: 0.0056,
		penaltyAfter: nan, punchBefore: [3]float32{0, 0, 0}, punchSinceBefore: 4252.0713,
		punchAfter: [3]float32{nan, nan, nan}, punchSinceAfter: nan, aimPunchPitch: nan, aimPunchYaw: nan}
	burst := died
	burst.flags = 0
	withExtra := shotEntry{playerIndex: 0, tick: 101, itemDef: 9, flags: shotHasExtra | shotModeSecondary | shotHitsEnemy,
		inaccuracy: 0.0169429, spread: 0.0006, recoilIndexBefore: 1.25, inaccuracyMove: 0.0084862, inaccuracyAir: 0,
		penaltyBefore: 0.0084567, penaltyAfter: 0.0162367, punchBefore: [3]float32{-3.564, 0.25, 27},
		punchSinceBefore: 7.0714, punchAfter: [3]float32{-1.5, 0, -0.75}, punchSinceAfter: -0.4286,
		aimPunchPitch: -2.5, aimPunchYaw: 0.125}
	shots := []shotEntry{died, burst, withExtra, {playerIndex: 2, tick: 101, itemDef: 9}}
	// Between them the two kills set every flag, each bit on another kill than the bits next to it.
	headshot := killEntry{tick: 101, killer: 0, victim: 1, assister: 2, itemDef: 7,
		flags: killHeadshot | killThroughSmoke | killAttackerBlind | killInMatch | killAfterPlant, round: 14,
		roundSeconds: 37.25, roundTimeSeconds: 115, distance: 512.5, weapon: "AK-47"}
	world := killEntry{tick: 102, killer: noPlayer, victim: 0, assister: noPlayer,
		flags: killWallbang | killNoScope | killTeamKill | killFlashAssist, roundSeconds: nan, roundTimeSeconds: nan,
		distance: nan, weapon: "World with a name far too long for the table"}
	kicks := []kickEntry{{playerIndex: 0, tick: 100, angle: [3]float32{-0.537231445, 0, 0}},
		{playerIndex: 2, tick: 100, angle: [3]float32{-1.96985495, 0.25, -0.75}},
		{playerIndex: 1, tick: 102, angle: [3]float32{-3.35863495, -1.5, 2}}}
	return header, players, rows, shots, []killEntry{headshot, world}, kicks
}

func TestFixture(t *testing.T) {
	var out bytes.Buffer
	header, players, rows, shots, kills, kicks := fixtureParts()
	if err := writeFile(&out, header, players, rows, shots, kills, kicks); err != nil {
		t.Fatal(err)
	}
	if os.Getenv("HUD_UPDATE_FIXTURE") != "" {
		if err := os.WriteFile(fixtureFile, out.Bytes(), 0o644); err != nil {
			t.Fatal(err)
		}
		return
	}
	want, err := os.ReadFile(fixtureFile)
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(out.Bytes(), want) {
		t.Errorf("%s isn't what writeFile writes now: rewrite it with HUD_UPDATE_FIXTURE=1 and update "+
			"test_history.cpp", fixtureFile)
	}
}

func TestShotTableMustMatchTheRecords(t *testing.T) {
	header := fileHeader{firstTick: 100, tickCount: 3, flags: flagShotTable}
	players := []playerEntry{{steamID: 1}, {steamID: 2}}
	rows := [][]record{{{}, {shots: 1}, {}}, {{}, {shots: 1}, {}}}
	good := []shotEntry{{playerIndex: 0, tick: 101}, {playerIndex: 1, tick: 101}}
	if err := writeFile(&bytes.Buffer{}, header, players, rows, good, nil, nil); err != nil {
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
		err := writeFile(&bytes.Buffer{}, h, players, rows, c.shots, nil, nil)
		if err == nil || !strings.Contains(err.Error(), c.error) {
			t.Errorf("%s: %v, want %q", name, err, c.error)
		}
	}
	// Without the table the counts are the records' own (weapon_fire or m_fLastShotTime).
	if err := writeFile(&bytes.Buffer{}, fileHeader{firstTick: 100, tickCount: 3}, players, rows, nil, nil,
		nil); err != nil {
		t.Error(err)
	}
}

func TestKillTableMustMatchThePlayers(t *testing.T) {
	header := fileHeader{firstTick: 100, tickCount: 3, tickInterval: 1.0 / 64, flags: flagShotTable}
	players := []playerEntry{{steamID: 1, name: "a"}, {steamID: 2, name: "b"}}
	rows := [][]record{{{}, {shots: 1}, {}}, {{}, {}, {}}}
	shots := []shotEntry{{playerIndex: 0, tick: 101}}
	first := killEntry{tick: 101, killer: 0, victim: 1, assister: noPlayer}
	second := killEntry{tick: 102, killer: noPlayer, victim: 0, assister: noPlayer}
	if err := writeFile(&bytes.Buffer{}, header, players, rows, shots, []killEntry{first, second}, nil); err != nil {
		t.Fatal(err)
	}
	for name, c := range map[string]struct {
		kills []killEntry
		error string
	}{
		"out of order":     {[]killEntry{second, first}, "out of order"},
		"outside the file": {[]killEntry{{tick: 103, victim: 0, killer: noPlayer, assister: noPlayer}}, "outside the file"},
		"unknown victim":   {[]killEntry{{tick: 101, victim: 2, killer: 0, assister: noPlayer}}, "not in the table"},
		"unknown killer":   {[]killEntry{{tick: 101, victim: 0, killer: 5, assister: noPlayer}}, "not in the table"},
	} {
		err := writeFile(&bytes.Buffer{}, header, players, rows, shots, c.kills, nil)
		if err == nil || !strings.Contains(err.Error(), c.error) {
			t.Errorf("%s: %v, want %q", name, err, c.error)
		}
	}
}

func TestKickTableMustBeSortedInsideTheFile(t *testing.T) {
	header := fileHeader{firstTick: 100, tickCount: 3}
	players := []playerEntry{{steamID: 1}, {steamID: 2}}
	rows := [][]record{{{}, {}, {}}, {{}, {}, {}}}
	first := kickEntry{playerIndex: 1, tick: 100, angle: [3]float32{-0.5, 0, 0}}
	second := kickEntry{playerIndex: 0, tick: 102}
	both := kickEntry{playerIndex: 0, tick: 100}
	if err := writeFile(&bytes.Buffer{}, header, players, rows, nil, nil, []kickEntry{both, first, second}); err != nil {
		t.Fatal(err)
	}
	for name, c := range map[string]struct {
		kicks []kickEntry
		error string
	}{
		"out of order":       {[]kickEntry{second, first}, "out of order"},
		"players unsorted":   {[]kickEntry{first, both}, "out of order"},
		"twice on one tick":  {[]kickEntry{first, first}, "out of order"},
		"before the file":    {[]kickEntry{{playerIndex: 0, tick: 99}}, "outside the file"},
		"after the file":     {[]kickEntry{{playerIndex: 0, tick: 103}}, "outside the file"},
		"not in the players": {[]kickEntry{{playerIndex: 2, tick: 101}}, "outside the file"},
	} {
		err := writeFile(&bytes.Buffer{}, header, players, rows, nil, nil, c.kicks)
		if err == nil || !strings.Contains(err.Error(), c.error) {
			t.Errorf("%s: %v, want %q", name, err, c.error)
		}
	}
}

// The shot report's rule (tools/shotreport matchHits): a hurt goes to its attacker's latest shot on its tick or up to
// 2 ticks before, else to one the tick after; only one that damaged an enemy marks it.
func TestMatchHurts(t *testing.T) {
	shot := func(key uint64, tick int32) firedShot { return firedShot{key: key, entry: shotEntry{tick: tick}} }
	shots := []firedShot{shot(1, 100), shot(2, 100), shot(1, 103), shot(1, 110), shot(1, 120), shot(2, 130)}
	hurts := []collectedHurt{
		{tick: 100, attacker: 1, damagesEnemy: true},  // its own tick: shot 0
		{tick: 105, attacker: 1, damagesEnemy: true},  // 2 after 103: shot 2
		{tick: 109, attacker: 1, damagesEnemy: true},  // a tick before 110: shot 3
		{tick: 120, attacker: 1, damagesEnemy: false}, // a teammate, or no damage: shot 4 isn't marked
		{tick: 125, attacker: 1, damagesEnemy: true},  // 5 after 120, none after: no shot
		{tick: 130, attacker: 3, damagesEnemy: true},  // no shots of that player
	}
	if unmatched := matchHurts(shots, hurts); unmatched != 2 {
		t.Errorf("%d hurts without a shot, want 2", unmatched)
	}
	for i, want := range []bool{true, false, true, true, false, false} {
		if got := shots[i].entry.flags&shotHitsEnemy != 0; got != want {
			t.Errorf("shot %d (tick %d): hits an enemy %v, want %v", i, shots[i].entry.tick, got, want)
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
