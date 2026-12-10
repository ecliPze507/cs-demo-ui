import base64
import struct
import unittest
from pathlib import Path

import console_ticks
import encode
import hudhist
import lead_rule

FIXTURE = Path(__file__).resolve().parents[2] / "tests" / "fixtures" / "history.hudhist"
ALIVE = hudhist.FLAG_PAWN | hudhist.FLAG_ALIVE | hudhist.FLAG_VELOCITY | hudhist.FLAG_KEYS
GROUND, AIR = 2, 1


def record(speed, weapon=7, ground=GROUND, scoped=1, mode=1, flags=ALIVE, keys=0):
    return hudhist.Record(vx=speed, vy=0.0, keys=keys, weapon=weapon, pawn=5, flags=flags,
                          states=ground | scoped << 2 | mode << 4)


class HistoryFile(unittest.TestCase):
    def test_reads_the_repo_fixture(self):
        history = hudhist.read(FIXTURE.read_bytes())
        self.assertEqual((history.first_tick, history.tick_count, history.map_name), (100, 3, "de_ancient"))
        self.assertEqual(history.players[0].name, "b1t")
        self.assertEqual(len(history.records), 3)
        self.assertEqual(history.shots, [(1, 100), (1, 100), (0, 101), (2, 101)])

    def test_synthetic_round_trip(self):
        made = hudhist.synthetic(tick_count=300)
        back = hudhist.read(hudhist.write(made))
        self.assertEqual(back.shots, sorted(made.shots, key=lambda s: (s[1], s[0])))
        self.assertEqual(back.records[1][95].keys, made.records[1][95].keys)
        self.assertAlmostEqual(back.records[0][40].vx, made.records[0][40].vx, places=3)


class Words(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.weapons = encode.weapon_table()

    def word(self, r):
        return encode.WORDS[encode.state_of(r, self.weapons) & 7]

    def test_table_comes_from_the_plugin(self):
        self.assertEqual(self.weapons[7], ("AK-47", 215.0, 215.0, True))
        self.assertEqual(self.weapons[9][:3], ("AWP", 200.0, 100.0))
        self.assertFalse(self.weapons[42][3])
        self.assertEqual(self.weapons[42][0], "Knife")

    def test_ak_limit_is_73_1(self):
        self.assertEqual(self.word(record(72.9)), "ACCURATE")
        self.assertEqual(self.word(record(73.06)), "AT LIMIT")
        self.assertEqual(self.word(record(73.1)), "AT LIMIT")
        self.assertEqual(self.word(record(73.14)), "AT LIMIT")
        self.assertEqual(self.word(record(73.2)), "MOVING")

    def test_air_unknown_knife_dead(self):
        self.assertEqual(self.word(record(10, ground=AIR)), "IN AIR")
        self.assertEqual(self.word(record(10, ground=0)), "UNKNOWN")
        self.assertEqual(self.word(record(250, weapon=42)), "SPEED")
        self.assertEqual(encode.state_of(record(0, flags=hudhist.FLAG_PAWN), self.weapons), encode.WORD_NONE)

    def test_scoped_awp_uses_the_scoped_speed(self):
        self.assertEqual(self.word(record(50, weapon=9)), "ACCURATE")
        scoped = record(50, weapon=9, scoped=2)
        self.assertEqual(self.word(scoped), "MOVING")
        self.assertTrue(encode.state_of(scoped, self.weapons) & encode.STATE_MODE)

    def test_keys(self):
        r = record(0, keys=hudhist.IN_FORWARD | hudhist.IN_RIGHT | hudhist.IN_WALK | 0x1)
        self.assertEqual(encode.keys_of(r), 0x80 | 1 | 8 | 16)
        self.assertEqual(encode.keys_of(record(0, flags=hudhist.FLAG_PAWN, keys=8)), 0)


class Chunks(unittest.TestCase):
    def test_chunks_hold_every_tick(self):
        history = hudhist.synthetic(tick_count=encode.CHUNK_TICKS + 10)
        weapons = encode.weapon_table()
        index, chunks = encode.encode(history, weapons)
        self.assertEqual(sorted(chunks), [(0, 0), (0, 1), (1, 0), (1, 1)])
        first = base64.b64decode(chunks[(0, 0)])
        last = base64.b64decode(chunks[(0, 1)])
        self.assertEqual((len(first), len(last)), (encode.CHUNK_TICKS * 6, 60))
        speed, state, keys = struct.unpack_from("<fBB", first, 20 * 6)
        self.assertEqual(speed, encode.speed_of(history.records[0][20]))
        self.assertEqual(state, encode.state_of(history.records[0][20], weapons))
        self.assertEqual(index["players"][0]["weapons"], [[0, 7]])
        self.assertEqual(index["players"][1]["pawns"], [[0, 101]])
        self.assertEqual(len(index["players"][0]["shots"]), sum(1 for p, _ in history.shots if p == 0))


class LeadRule(unittest.TestCase):
    def test_finds_the_rule_the_rows_were_made_with(self):
        rows = [{"steamid": "1", "demo": t, "panel": t + int(lat + 0.5) - 2, "latency": lat, "timescale": 1.0}
                for t, lat in ((1000 + i, 3.0 + (i % 40) / 10) for i in range(400))]
        name, exact, near, constant, total = lead_rule.score(rows)[1.0][0]
        self.assertEqual((name, exact, constant, total), ("demo tick + round(latency) + c", 400, -2, 400))

    def test_solve(self):
        table = {("1", t): 4.5 for t in range(900, 1100)}
        self.assertEqual(lead_rule.solve(table, "1", 1000, 0), 1004)
        self.assertEqual(lead_rule.solve(table, "1", 1000, 0.5), 1005)


class ConsoleLog(unittest.TestCase):
    def rows(self):
        lines = [f"[Panorama] csdemoui,{2 * i},{5000 + i},{100000 + 16 * i},1,0,100,7656,0,{i}.500" for i in range(40)]
        lines += ["csdemoui,90,5040,101000,1,1,100,7656,0,3.000", "other line",
                  "csdemoui,95,9000,102000,0.25,0,100,,-1,", "csdemoui,99,9001,102062,0.25,0,100,,-1,"]
        return console_ticks.panel_rows("\n".join(lines))

    def test_reads_the_panel_lines(self):
        rows = self.rows()
        self.assertEqual(len(rows), 43)
        self.assertEqual((rows[3]["tick"], rows[3]["speed"], rows[-1]["speed"], rows[-1]["player"]), (5003, 3.5, None, -1))
        found = console_ticks.summary(rows)
        self.assertEqual(found[1.0]["steps"], {1: 39})
        self.assertEqual(found[1.0]["ms"], 16)
        self.assertEqual(found[0.25]["ms"], 62)

    def test_compares_with_the_plugin_log(self):
        plugin = [{"demo_tick": str(5000 + i), "paused": "0"} for i in range(40)] + [{"demo_tick": "5040", "paused": "1"}]
        both, only_panel, only_plugin, paused_panel, paused_plugin = console_ticks.compare(self.rows()[:41], plugin)
        self.assertEqual((both, only_panel, only_plugin, paused_panel, paused_plugin), (40, 0, 0, [5040], [5040]))


if __name__ == "__main__":
    unittest.main()
