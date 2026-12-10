import json
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

import build
import encode
import hudhist
import vpk
import vres

HERE = Path(__file__).resolve().parent
STOCK_SCRIPT = b'"use strict";\nvar HudDemoController;\n(function (HudDemoController) {\n})(HudDemoController || (HudDemoController = {}));'


def stock_resource():
    """Shaped like the game's huddemocontroller.vts_c: RED2, DATA, then a block after the script (STAT)."""
    red2, stat = b"R" * 23, b"S" * 9
    body = red2 + STOCK_SCRIPT + stat
    out = bytearray(16 + 36) + body
    struct.pack_into("<IHHII", out, 0, len(out), 12, 2, 8, 3)
    at = 52
    for i, (name, part) in enumerate(((b"RED2", red2), (b"DATA", STOCK_SCRIPT), (b"STAT", stat))):
        field = 16 + i * 12 + 4
        struct.pack_into("<4sII", out, 16 + i * 12, name, at - field, len(part))
        at += len(part)
    return bytes(out)


class Resource(unittest.TestCase):
    def test_reads_the_script(self):
        self.assertEqual(vres.script_of(stock_resource()), STOCK_SCRIPT)

    def test_a_longer_script_moves_the_block_after_it(self):
        changed = vres.with_script(stock_resource(), STOCK_SCRIPT + b"\nvar more;")
        self.assertEqual(struct.unpack_from("<I", changed)[0], len(changed))
        blocks = {name: changed[start:start + size] for _, name, start, size in vres.blocks_of(changed)}
        self.assertEqual(blocks, {b"RED2": b"R" * 23, b"DATA": STOCK_SCRIPT + b"\nvar more;", b"STAT": b"S" * 9})
        self.assertEqual(vres.with_script(changed, STOCK_SCRIPT), stock_resource())

    def test_new_script_is_the_48_byte_form(self):
        made = vres.new_script(b"var a;")
        self.assertEqual(made[:16], struct.pack("<IHHII", 54, 12, 4, 8, 2))
        self.assertEqual(made[16:40], b"RED2" + struct.pack("<II", 28, 0) + b"DATA" + struct.pack("<II", 16, 6))
        self.assertEqual(vres.script_of(made), b"var a;")

    def test_refuses_a_wrong_size(self):
        with self.assertRaises(vres.ResourceError):
            vres.script_of(stock_resource() + b"x")


class Build(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.history = hudhist.synthetic(tick_count=600)
        cls.weapons = encode.weapon_table()
        cls.blob = build.build(stock_resource(), cls.history, cls.weapons)

    def test_vpk_holds_only_the_demo_controller_script(self):
        files = vpk.read(self.blob)
        self.assertEqual(list(files), ["panorama/scripts/hud/huddemocontroller.vts_c"])
        script = vres.script_of(files[build.SCRIPT_PATH]).decode("utf-8")
        self.assertTrue(script.startswith(STOCK_SCRIPT.decode()))
        self.assertEqual(script.count(build.BEGIN), 1)
        self.assertIn("var CsDemoUiData = {", script)

    def test_building_on_its_own_output_replaces_the_panel(self):
        again = build.build(vpk.read(self.blob)[build.SCRIPT_PATH], self.history, self.weapons)
        self.assertEqual(again, self.blob)

    def test_reads_the_stock_script_from_a_game_vpk_in_parts(self):
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            stock = stock_resource()
            # A _dir file whose one entry lives in pak01_003.vpk at offset 5, with 4 preload bytes in the tree.
            entry = struct.pack("<IHHIIH", __import__("zlib").crc32(stock), 4, 3, 5, len(stock) - 4, 0xFFFF)
            tree = b"vts_c\0panorama/scripts/hud\0huddemocontroller\0" + entry + stock[:4] + b"\0\0\0"
            (folder / "pak01_dir.vpk").write_bytes(struct.pack("<7I", 0x55AA1234, 2, len(tree), 0, 0, 48, 0) + tree)
            (folder / "pak01_003.vpk").write_bytes(b"-----" + stock[4:])
            self.assertEqual(vpk.read_from_game(folder / "pak01_dir.vpk", build.SCRIPT_PATH), stock)
            with self.assertRaises(vpk.VpkError):
                vpk.read_from_game(folder / "pak01_dir.vpk", "panorama/scripts/hud/other.vts_c")


@unittest.skipUnless(shutil.which("node"), "needs Node")
class PanelInNode(unittest.TestCase):
    """The appended script against a stand-in for Panorama (panel/fake_panorama.js)."""

    @classmethod
    def setUpClass(cls):
        cls.history = hudhist.synthetic(tick_count=600)
        cls.weapons = encode.weapon_table()
        cls.folder = tempfile.TemporaryDirectory()
        cls.script = Path(cls.folder.name) / "script.js"
        text = STOCK_SCRIPT.decode() + "\n" + build.panel_script(cls.history, cls.weapons)
        cls.script.write_text(text, encoding="utf-8", newline="\n")

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def expected(self, player, tick):
        r = self.history.records[player][tick - self.history.first_tick]
        state = encode.state_of(r, self.weapons)
        name, unscoped, scoped, _ = self.weapons[r.weapon]
        limit = 0.34 * (scoped if state & encode.STATE_MODE else unscoped)
        speed = encode.speed_of(r)
        return {
            "CsDemoUiWeapon": name + ("  scoped" if state & encode.STATE_SCOPED else ""),
            "CsDemoUiSpeed": str(int(speed + 0.5)),
            "CsDemoUiWord": encode.WORDS[state & 7],
            "limit": f"limit {int(limit + 0.5)}",
        }

    def state(self, tick, pawn, scale=1.0, paused=False):
        return {"nTick": tick, "nSpectatingPlayerId": pawn, "fTimeScale": scale, "bIsPaused": paused,
                "nSecondsPerTick": 1 / 64}

    def run_steps(self, steps, canvas=True, svg=None):
        plan = Path(self.folder.name) / "steps.json"
        plan.write_text(json.dumps({"canvas": canvas, "steps": steps}), encoding="utf-8")
        command = ["node", str(HERE / "panel" / "fake_panorama.js"), str(self.script), str(plan)]
        done = subprocess.run(command + ([str(svg)] if svg else []), capture_output=True, text=True, check=True)
        return json.loads(done.stdout)

    def test_every_tick_shows_the_file_values(self):
        players = [{"nEntIndex": 1, "nPawnEntIndex": 100}, {"nEntIndex": 2, "nPawnEntIndex": 101}]
        steps, words = [], set()
        for tick in range(1070, 1590):
            want = self.expected(0, tick)
            words.add(want["CsDemoUiWord"])
            steps.append({"state": self.state(tick, 100), "players": players,
                          "expect": {k: v for k, v in want.items() if k != "limit"}})
        result = self.run_steps(steps)
        self.assertEqual(result["failures"], [])
        self.assertEqual(words, {"ACCURATE", "AT LIMIT", "MOVING", "IN AIR"})
        self.assertEqual(result["clears"], len(steps))
        self.assertGreater(result["lines"], 20)

    def test_player_by_steam_id_pawn_list_or_the_files_pawn(self):
        other = self.expected(1, 1200)
        del other["limit"]
        cases = [
            {"xuid": str(self.history.players[1].steam_id), "pawn": 999, "players": []},
            {"xuid": "0", "pawn": 55, "players": [{"nEntIndex": 2, "nPawnEntIndex": 55}]},
            {"xuid": "0", "pawn": 101, "players": []},
        ]
        for case in cases:
            result = self.run_steps([{"state": self.state(1200, case["pawn"]), "players": case["players"],
                                      "xuid": case["xuid"], "expect": other}])
            self.assertEqual(result["failures"], [], case)

    def test_no_data_outside_the_file_or_for_an_unknown_pawn(self):
        result = self.run_steps([
            {"state": self.state(50, 100), "expect": {"CsDemoUiWord": "NO DATA", "CsDemoUiSpeed": ""}},
            {"state": self.state(1200, 7), "expect": {"CsDemoUiWord": "NO DATA",
                                                       "CsDemoUiWeapon": "no player in the file for pawn 7"}},
        ])
        self.assertEqual(result["failures"], [])

    def test_slow_motion_glides_between_two_ticks(self):
        first = encode.speed_of(self.history.records[0][140])
        second = encode.speed_of(self.history.records[0][141])
        self.assertGreater(abs(second - first), 4)
        # At 0.25x a tick lasts 62.5 ms: 31 ms in, the number is about halfway.
        halfway = first + (second - first) * (31 / 62.5)
        result = self.run_steps([
            {"state": self.state(1140, 100, 0.25), "ms": 5},
            {"state": self.state(1141, 100, 0.25), "ms": 5, "expect": {"CsDemoUiSpeed": str(int(first + 0.5))}},
            {"state": self.state(1141, 100, 0.25), "ms": 31, "expect": {"CsDemoUiSpeed": str(int(halfway + 0.5))}},
            {"state": self.state(1141, 100, 0.25), "ms": 60, "expect": {"CsDemoUiSpeed": str(int(second + 0.5))}},
            {"state": self.state(1141, 100, 0.25, paused=True), "ms": 1,
             "expect": {"CsDemoUiSpeed": str(int(second + 0.5))}},
        ])
        self.assertEqual(result["failures"], [])
        self.assertEqual(result["clears"], 2)

    def test_without_a_canvas_it_draws_bars(self):
        result = self.run_steps([{"state": self.state(1300, 100)}], canvas=False)
        self.assertEqual(result["failures"], [])
        self.assertEqual((result["bars"], result["clears"]), (128, 0))
        self.assertIn("canvas no", result["debug"])


if __name__ == "__main__":
    unittest.main()
