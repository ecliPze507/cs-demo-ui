import ast
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PLUGIN = ROOT / "plugin" / "cs2-server-plugin"
SHARED = ROOT / "shared"
LAUNCHER = ROOT / "launcher" / "src"

REFERENCE_READERS = {"FireBullets", "Reference", "ReferenceRow", "load_fire_bullets", "load_shots", "load_hurts",
                     "load_attacks", "load_commands", "load_rounds", "load_limits"}
OWN_VALUES = {"BUTTON_BITS", "tallies", "unmeasured", "result", "data", "weapon", "self.weapon", "a", "b", "burst",
              "speed", "verdicts", "nearby", "text"}


def read(path):
    return path.read_text(encoding="utf-8")


def ps_string(text, name):
    match = re.search(rf"^\${name}\s*=\s*'((?:[^']|'')*)'", text, re.MULTILINE | re.IGNORECASE)
    if not match:
        raise AssertionError(f"${name} not found")
    return match.group(1).replace("''", "'")


def ps_table(text, name):
    match = re.search(rf"^\s*\${name}\s*=\s*(?:\[ordered\])?@\{{\s*$(.*?)^\s*\}}", text,
                      re.MULTILINE | re.DOTALL | re.IGNORECASE)
    if not match:
        raise AssertionError(f"${name} not found")
    table = {}
    for line in match.group(1).splitlines():
        entry = re.match(r"\s*('(?:[^']|'')*'|[\w-]+)\s*=\s*(.*?)\s*$", line)
        if entry:
            key, value = (re.sub(r"^'(.*)'$", r"\1", s, flags=re.DOTALL).replace("''", "'") for s in entry.groups())
            table[key] = value
    return table


def cpp_string(text, name):
    match = re.search(rf"\b{name}(?:\[\])?\s*=\s*\"((?:[^\"\\]|\\.)*)\"", text)
    if not match:
        raise AssertionError(f"{name} not found")
    return match.group(1)


def string_literals(text):
    return re.findall(r"\"((?:[^\"\\\n]|\\.)*)\"", text)


def plugin_sources():
    return [p for p in sorted(PLUGIN.rglob("*")) if p.suffix in (".h", ".cpp") and "deps" not in p.parts]


def hud_columns():
    return {s for s in string_literals(read(PLUGIN / "hud_csv_rows.cpp")) if re.fullmatch(r"[a-z][a-z0-9_]*", s)}


def columns_read(source):
    tree = ast.parse(source)
    read_names, added = set(), set()

    def constant(node):
        return node.value if isinstance(node, ast.Constant) and isinstance(node.value, str) else None

    def visit(node, in_reader):
        if isinstance(node, (ast.FunctionDef, ast.ClassDef)) and node.name in REFERENCE_READERS:
            in_reader = True
        if not in_reader:
            if isinstance(node, ast.Subscript) and constant(node.slice) and ast.unparse(node.value) not in OWN_VALUES:
                (added if isinstance(node.ctx, ast.Store) else read_names).add(constant(node.slice))
            elif isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute) and node.func.attr == "get" \
                    and node.args and constant(node.args[0]) and ast.unparse(node.func.value) not in OWN_VALUES:
                read_names.add(constant(node.args[0]))
            elif isinstance(node, ast.Compare) and constant(node.left) and len(node.ops) == 1 \
                    and isinstance(node.ops[0], (ast.In, ast.NotIn)) \
                    and isinstance(node.comparators[0], (ast.Name, ast.Subscript, ast.Attribute)) \
                    and ast.unparse(node.comparators[0]) not in OWN_VALUES:
                read_names.add(constant(node.left))
            elif isinstance(node, ast.Call) and isinstance(node.func, ast.Name) and node.func.id == "read_log" \
                    and len(node.args) > 1 and isinstance(node.args[1], ast.Dict):
                read_names.update(constant(k) for k in node.args[1].keys)
        for child in ast.iter_child_nodes(node):
            visit(child, in_reader)

    visit(tree, False)
    for node in tree.body:
        if isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id.endswith("_COLUMNS")
                                                for t in node.targets):
            read_names.update(constant(e) for e in node.value.elts)
    return read_names - added


class NamesInSync(unittest.TestCase):
    def setUp(self):
        self.common = read(ROOT / "tools" / "common.psm1")

    def test_session_install(self):
        header = read(SHARED / "gameinfo_session.h")
        self.assertEqual(ps_string(self.common, "SessionFolder"), cpp_string(header, "kSessionFolder"))
        self.assertEqual(ps_string(self.common, "SessionMarker"), cpp_string(header, "kSessionMarker"))

    def test_journal_folder(self):
        sub = re.search(r"journalFolder\s*=\s*dataFolder\s*\+\s*L\"\\\\(\w+)\"", read(LAUNCHER / "main.cpp"))
        self.assertTrue(sub, "journalFolder not found in launcher/src/main.cpp")
        data = cpp_string(read(SHARED / "hud_contract.h"), "kHudDataFolder")
        self.assertEqual(ps_string(self.common, "JournalFolder"), f"{data}\\{sub.group(1)}")

    def test_hud_logs(self):
        logs = ps_table(self.common, "HudLogs")
        csvs = re.findall(r"CsvFile\s+\w+\s*=\s*\{\s*\"([^\"]+)\"", read(PLUGIN / "hud_csv.cpp"))
        log_file = cpp_string(read(SHARED / "hud_contract.h"), "kHudLogFile")
        self.assertGreater(len(csvs), 3)
        self.assertEqual(set(logs), set(csvs) | {log_file})
        for file, suffix in logs.items():
            stem, extension = file.rsplit(".", 1)
            plain = file in ("hud-ticks.csv", log_file)
            self.assertEqual(suffix, f".{extension}" if plain else f".{stem.removeprefix('hud-')}.{extension}", file)
        for suffix in re.findall(r"path\.stem\s*\+\s*\"([^\"]+)\"", read(ROOT / "tools" / "compare_reference.py")):
            self.assertIn(suffix, logs.values())

    def test_log_lines(self):
        lines = ps_table(self.common, "LogLines")
        self.assertTrue(re.fullmatch(lines["FirstFrame"], cpp_string(read(SHARED / "hud_contract.h"),
                                                                     "kHudLogFirstFrame")))
        sources = [PLUGIN / "main.cpp", PLUGIN / "hud_frame_hook.cpp", PLUGIN / "hud_gameinfo.cpp",
                   LAUNCHER / "main.cpp", LAUNCHER / "session.cpp", SHARED / "hud_contract.h"]
        written = [s.replace("%d", "1").replace("%s", "") for p in sources for s in string_literals(read(p))]
        for name, pattern in lines.items():
            self.assertTrue(any(re.search(pattern, s) for s in written), f"$LogLines.{name}: '{pattern}'")

    def test_testbench_sets_exactly_the_variables_the_plugin_reads(self):
        names = set(ps_table(read(ROOT / "tools" / "testbench.ps1"), "hudEnv"))
        read_by_plugin = {s for p in plugin_sources() + [SHARED / "hud_contract.h"] for s in string_literals(read(p))
                          if re.fullmatch(r"HUD_[A-Z_]+", s)}
        self.assertEqual(names, read_by_plugin)

    def test_compare_reference_columns(self):
        names = columns_read(read(ROOT / "tools" / "compare_reference.py"))
        self.assertGreater(len(names), 30)
        self.assertEqual(sorted(names - hud_columns()), [], "not a column of the HUD's (hud_csv_rows.cpp)")


if __name__ == "__main__":
    unittest.main()
