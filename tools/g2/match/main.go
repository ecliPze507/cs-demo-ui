// Command match lists every gun shot in a G2 ground-truth demo with the demo's state around it, as CSV on stdout:
// one row per change of a weapon's m_fLastShotTime, which is the time the game's FireBullets log prints for the
// shot, so analyze.py can join the two by time. It reads the demo with demoinfocs-golang only; nothing is shared
// with the HUD.
//
// Usage: match <demo.dem> > shots.csv
package main

import (
	"context"
	"encoding/csv"
	"fmt"
	"math"
	"os"
	"strconv"
	"strings"

	demoinfocs "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs"
	events "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/events"
	"github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/sendtables"
)

// The pawn and weapon values kept from each tick, so a shot can be judged by the tick before it too.
type pawnState struct {
	tick                   int
	vx, vy, vz             float64
	flags                  int64
	duckAmount             float64
	ducked, walking, scope bool
}

type weaponState struct {
	tick        int
	penalty     float64
	recoilIndex float64
	mode        int64
}

const handleIndexMask = (1 << 14) - 1

func floatProp(e *sendtables.Entity, name string) (float64, bool) {
	v, ok := e.PropertyValue(name)
	if !ok || v.Any == nil {
		return 0, false
	}
	return float64(v.Float()), true
}

func intProp(e *sendtables.Entity, name string) (int64, bool) {
	v, ok := e.PropertyValue(name)
	if !ok || v.Any == nil {
		return 0, false
	}
	switch x := v.Any.(type) {
	case int32:
		return int64(x), true
	case int64:
		return x, true
	case uint32:
		return int64(x), true
	case uint64:
		return int64(x), true
	case bool:
		if x {
			return 1, true
		}
		return 0, true
	}
	return 0, false
}

func boolProp(e *sendtables.Entity, name string) bool {
	v, ok := e.PropertyValue(name)
	return ok && v.Any != nil && v.BoolVal()
}

func readPawn(e *sendtables.Entity, tick int) pawnState {
	s := pawnState{tick: tick}
	s.vx, _ = floatProp(e, "m_vecVelocity.m_vecX")
	s.vy, _ = floatProp(e, "m_vecVelocity.m_vecY")
	s.vz, _ = floatProp(e, "m_vecVelocity.m_vecZ")
	s.flags, _ = intProp(e, "m_fFlags")
	s.duckAmount, _ = floatProp(e, "m_pMovementServices.m_flDuckAmount")
	s.ducked = boolProp(e, "m_pMovementServices.m_bDucked")
	s.walking = boolProp(e, "m_bIsWalking")
	s.scope = boolProp(e, "m_bIsScoped")
	return s
}

func readWeapon(e *sendtables.Entity, tick int) weaponState {
	s := weaponState{tick: tick}
	s.penalty, _ = floatProp(e, "m_fAccuracyPenalty")
	s.recoilIndex, _ = floatProp(e, "m_flRecoilIndex")
	s.mode, _ = intProp(e, "m_weaponMode")
	return s
}

// Grenades change m_fLastShotTime all the time and fire no bullets; knives, the taser and the bomb aren't guns either.
func isGun(class string) bool {
	for _, not := range []string{"Grenade", "Flashbang", "Decoy", "Molotov", "Incendiary", "Knife", "Taser", "C4"} {
		if strings.Contains(class, not) {
			return false
		}
	}
	return true
}

func f(x float64) string { return strconv.FormatFloat(x, 'f', 6, 64) }
func b(x bool) string {
	if x {
		return "1"
	}
	return "0"
}

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintln(os.Stderr, "usage: match <demo.dem>")
		os.Exit(2)
	}
	file, err := os.Open(os.Args[1])
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	defer file.Close()
	parser := demoinfocs.NewParser(file)
	out := csv.NewWriter(os.Stdout)
	out.Write([]string{"tick", "shot_time", "player", "weapon", "item", "mode", "scoped",
		"speed", "speed_prev", "vz", "vz_prev", "on_ground", "on_ground_prev", "ducked", "duck_amount", "duck_amount_prev",
		"walking", "penalty", "penalty_prev", "recoil_index", "recoil_index_prev"})

	lastShot := map[int]float64{}
	pawns := map[int]pawnState{}
	weapons := map[int]weaponState{}
	parser.RegisterEventHandler(func(events.FrameDone) {
		gs := parser.GameState()
		tick := gs.IngameTick()
		names := map[int]string{}
		for _, pl := range gs.Participants().All() {
			if pawn := pl.PlayerPawnEntity(); pawn != nil {
				names[pawn.ID()] = pl.Name
			}
		}
		nowPawns := map[int]pawnState{}
		for id := range names {
			if e := gs.Entities()[id]; e != nil {
				nowPawns[id] = readPawn(e, tick)
			}
		}
		for id, e := range gs.Entities() {
			if !isGun(e.ServerClass().Name()) {
				continue
			}
			lst, ok := floatProp(e, "m_fLastShotTime")
			if !ok {
				continue
			}
			now := readWeapon(e, tick)
			prevShot, seen := lastShot[id]
			if seen && lst != prevShot && lst > 0 {
				owner, _ := intProp(e, "m_hOwnerEntity")
				pawnID := int(owner & handleIndexMask)
				pawn, hasPawn := nowPawns[pawnID]
				prevPawn, hasPrev := pawns[pawnID]
				prevWeapon, hasPrevWeapon := weapons[id]
				if hasPawn {
					if !hasPrev {
						prevPawn = pawn
					}
					if !hasPrevWeapon {
						prevWeapon = now
					}
					item, _ := intProp(e, "m_iItemDefinitionIndex")
					out.Write([]string{
						strconv.Itoa(tick), strconv.FormatFloat(lst, 'f', 6, 64), names[pawnID], e.ServerClass().Name(),
						strconv.FormatInt(item, 10), strconv.FormatInt(now.mode, 10), b(pawn.scope),
						f(math.Hypot(pawn.vx, pawn.vy)), f(math.Hypot(prevPawn.vx, prevPawn.vy)), f(pawn.vz), f(prevPawn.vz),
						b(pawn.flags&1 != 0), b(prevPawn.flags&1 != 0), b(pawn.ducked), f(pawn.duckAmount), f(prevPawn.duckAmount),
						b(pawn.walking), f(now.penalty), f(prevWeapon.penalty), f(now.recoilIndex), f(prevWeapon.recoilIndex),
					})
				}
			}
			lastShot[id] = lst
			weapons[id] = now
		}
		pawns = nowPawns
	})
	err = parser.ParseToEnd(context.Background())
	out.Flush()
	if err != nil {
		fmt.Fprintln(os.Stderr, "parse:", err)
	}
}
