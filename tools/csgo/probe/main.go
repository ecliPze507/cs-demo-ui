// Probe lists what a CS:GO demo holds for the HUD: header rates, the player and weapon fields by keyword, how many
// ticks lie between snapshots, and one player's values tick by tick.
//
//	probe demo.dem [out.csv [player ...]]
//
// The CSV holds the busiest shooter, or the named players with a name column.
package main

import (
	"encoding/csv"
	"fmt"
	"math"
	"os"
	"sort"
	"strconv"
	"strings"

	dem "github.com/markus-wa/demoinfocs-golang/v4/pkg/demoinfocs"
	"github.com/markus-wa/demoinfocs-golang/v4/pkg/demoinfocs/common"
	"github.com/markus-wa/demoinfocs-golang/v4/pkg/demoinfocs/events"
	st "github.com/markus-wa/demoinfocs-golang/v4/pkg/demoinfocs/sendtables"
)

var keywords = []string{
	"velocity", "punch", "flags", "penalty", "recoil", "shot", "attack", "duck", "walk", "scope", "zoom", "tickbase",
	"simulation", "button", "movestate", "modifier", "clip", "weaponmode", "itemdefinition", "activeweapon", "origin",
	"eyeangles", "ground",
}

var classes = []string{"CCSPlayer", "CAK47", "CWeaponAWP", "CCSGameRulesProxy"}

type row struct {
	tick, frame int
	values      []string
}

func main() {
	if len(os.Args) < 2 {
		fmt.Fprintln(os.Stderr, "usage: probe demo.dem [out.csv]")
		os.Exit(2)
	}
	if err := run(os.Args[1], argument(2)); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}

func argument(i int) string {
	if len(os.Args) > i {
		return os.Args[i]
	}
	return ""
}

func run(path, csvPath string) error {
	file, err := os.Open(path)
	if err != nil {
		return err
	}
	defer file.Close()

	p := dem.NewParser(file)
	defer p.Close()

	header, err := p.ParseHeader()
	if err != nil {
		return err
	}
	fmt.Printf("server %q map %s protocol %d network protocol %d\n", header.ServerName, header.MapName,
		header.Protocol, header.NetworkProtocol)
	fmt.Printf("playback %.1f s, %d ticks, %d frames: %.2f frames/s\n", header.PlaybackTime.Seconds(),
		header.PlaybackTicks, header.PlaybackFrames, header.FrameRate())

	p.RegisterEventHandler(func(events.DataTablesParsed) {
		printFields(p.ServerClasses())
	})

	fires := map[uint64]int{}
	names := map[uint64]string{}
	hurts := 0
	p.RegisterEventHandler(func(e events.WeaponFire) {
		if e.Shooter != nil {
			fires[e.Shooter.SteamID64]++
			names[e.Shooter.SteamID64] = e.Shooter.Name
		}
	})
	p.RegisterEventHandler(func(events.PlayerHurt) { hurts++ })

	steps := map[int]int{}
	lastTick := -1
	rows := map[uint64][]row{}
	playerNames := map[uint64]string{}
	p.RegisterEventHandler(func(events.FrameDone) {
		tick := p.GameState().IngameTick()
		if lastTick >= 0 {
			steps[tick-lastTick]++
		}
		lastTick = tick
		for _, player := range p.GameState().Participants().Playing() {
			playerNames[player.SteamID64] = player.Name
			if player.IsAlive() && player.Entity != nil {
				rows[player.SteamID64] = append(rows[player.SteamID64], row{tick, p.CurrentFrame(), valuesOf(player)})
			}
		}
	})

	if err := p.ParseToEnd(); err != nil {
		fmt.Printf("parse stopped: %v\n", err)
	}

	fmt.Printf("tick rate %.2f, tick time %v\n", p.TickRate(), p.TickTime())
	fmt.Println("ticks between frames (step: frames):", histogram(steps))
	fmt.Printf("weapon_fire by %d players, player_hurt %d\n", len(fires), hurts)

	var busiest uint64
	for id, n := range fires {
		if n > fires[busiest] {
			busiest = id
		}
	}
	fmt.Printf("busiest shooter %s: %d shots, %d alive frames\n", names[busiest], fires[busiest], len(rows[busiest]))
	printChanges(rows[busiest])
	if csvPath == "" {
		return nil
	}
	if len(os.Args) <= 3 {
		return writeCSV(csvPath, rows[busiest])
	}
	var named []row
	for id, name := range playerNames {
		for _, wanted := range os.Args[3:] {
			if name == wanted {
				for _, r := range rows[id] {
					named = append(named, row{r.tick, r.frame, append([]string{name}, r.values...)})
				}
			}
		}
	}
	columns = append([]string{"tick", "frame", "name"}, columns[2:]...)
	return writeCSV(csvPath, named)
}

func printFields(all st.ServerClasses) {
	for _, name := range classes {
		class := all.FindByName(name)
		if class == nil {
			fmt.Printf("\n%s: no such class\n", name)
			continue
		}
		entries := class.PropertyEntries()
		sort.Strings(entries)
		fmt.Printf("\n%s: %d fields\n", name, len(entries))
		for _, entry := range entries {
			lower := strings.ToLower(entry)
			for _, keyword := range keywords {
				if strings.Contains(lower, keyword) {
					fmt.Println("  " + entry)
					break
				}
			}
		}
	}
	fmt.Println()
}

var columns = []string{
	"tick", "frame", "speed", "velocity_modifier", "flags", "walking", "scoped", "duck_amount", "punch_pitch",
	"punch_yaw", "punch_vel_pitch", "tick_base", "old_buttons", "move_state", "shots_fired", "weapon", "penalty", "recoil_index", "last_shot_time", "clip",
}

func valuesOf(player *common.Player) []string {
	e := player.Entity
	velocity := player.Velocity()
	punch, _ := e.PropertyValue("localdata.m_Local.m_aimPunchAngle")
	punchVel, _ := e.PropertyValue("localdata.m_Local.m_aimPunchAngleVel")
	values := []string{
		number(math.Hypot(velocity.X, velocity.Y)),
		floatOf(e, "cslocaldata.m_flVelocityModifier"),
		intOf(e, "m_fFlags"),
		intOf(e, "m_bIsWalking"),
		intOf(e, "m_bIsScoped"),
		floatOf(e, "m_flDuckAmount"),
		number(punch.VectorVal.X),
		number(punch.VectorVal.Y),
		number(punchVel.VectorVal.X),
		intOf(e, "localdata.m_nTickBase"),
		intOf(e, "localdata.m_Local.m_nOldButtons"),
		intOf(e, "m_iMoveState"),
		intOf(e, "cslocaldata.m_iShotsFired"),
	}
	weapon := player.ActiveWeapon()
	if weapon == nil || weapon.Entity == nil {
		return append(values, "", "", "", "", "")
	}
	w := weapon.Entity
	return append(values, weapon.String(), floatOf(w, "m_fAccuracyPenalty"), floatOf(w, "m_flRecoilIndex"),
		floatOf(w, "m_fLastShotTime"), intOf(w, "m_iClip1"))
}

func number(v float64) string {
	return strconv.FormatFloat(v, 'f', 4, 64)
}

func floatOf(e st.Entity, name string) string {
	value, ok := e.PropertyValue(name)
	if !ok {
		return ""
	}
	return number(float64(value.FloatVal))
}

func intOf(e st.Entity, name string) string {
	value, ok := e.PropertyValue(name)
	if !ok {
		return ""
	}
	return strconv.Itoa(value.IntVal)
}

func histogram(counts map[int]int) string {
	keys := make([]int, 0, len(counts))
	for key := range counts {
		keys = append(keys, key)
	}
	sort.Ints(keys)
	parts := make([]string, 0, len(keys))
	for _, key := range keys {
		parts = append(parts, fmt.Sprintf("%d: %d", key, counts[key]))
	}
	return strings.Join(parts, ", ")
}

// printChanges says for each column on how many of the player's frames it was present and on how many it changed.
func printChanges(rows []row) {
	if len(rows) == 0 {
		return
	}
	for i, column := range columns[2:] {
		present, changed := 0, 0
		for j, r := range rows {
			if r.values[i] != "" {
				present++
			}
			if j > 0 && r.values[i] != rows[j-1].values[i] {
				changed++
			}
		}
		fmt.Printf("  %-18s present %6d  changed %6d\n", column, present, changed)
	}
}

func writeCSV(path string, rows []row) error {
	file, err := os.Create(path)
	if err != nil {
		return err
	}
	defer file.Close()
	w := csv.NewWriter(file)
	if err := w.Write(columns); err != nil {
		return err
	}
	for _, r := range rows {
		record := append([]string{strconv.Itoa(r.tick), strconv.Itoa(r.frame)}, r.values...)
		if err := w.Write(record); err != nil {
			return err
		}
	}
	w.Flush()
	return w.Error()
}
