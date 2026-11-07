"""Names the scripts copy from the C++ sources: the session install and the launcher's journals, the HUD's log files and
the log lines the scripts wait for (tools/common.psm1), the plugin's environment (tools/testbench.ps1), and the columns
compare_reference.py reads from the HUD's CSVs. python -I -m unittest discover -s tools"""

import ast
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PLUGIN = ROOT / "plugin" / "cs2-server-plugin"
SHARED = ROOT / "shared"
LAUNCHER = ROOT / "launcher" / "src"

# compare_reference.py's readers of the reference parser's files and of measure_weapon_speeds.py's table: what they
# read by name are those files' columns.
REFERENCE_READERS = {"FireBullets", "Reference", "ReferenceRow", "load_fire_bullets", "load_shots", "load_hurts",
                     "load_attacks", "load_rounds", "load_limits"}
# What else compare_reference.py reads by name that isn't a row of the HUD's: its tallies and results, the weapon
# table's rows (load_weapon_recovery), its bursts, and the sets and strings it looks in.
OWN_VALUES = {"BUTTON_BITS", "tallies", "unmeasured", "result", "data", "weapon", "self.weapon", "a", "b", "burst",
              "speed", "verdicts", "nearby", "text"}


def read(path):
    return path.read_text(encoding="utf-8")


def ps_string(text, name):
    """$Name = 'value' in a PowerShell script."""
    match = re.search(rf"^\${name}\s*=\s*'((?:[^']|'')*)'", text, re.MULTILINE | re.IGNORECASE)
    if not match:
        raise AssertionError(f"${name} not found")
    return match.group(1).replace("''", "'")


def ps_table(text, name):
    """$Name = @{ ... } or [ordered]@{ ... }, one key = value a line: {key: value}, single-quoted values unquoted."""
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
    """A C++ constant written as one string literal."""
    match = re.search(rf"\b{name}(?:\[\])?\s*=\s*\"((?:[^\"\\]|\\.)*)\"", text)
    if not match:
        raise AssertionError(f"{name} not found")
    return match.group(1)


def string_literals(text):
    return re.findall(r"\"((?:[^\"\\\n]|\\.)*)\"", text)


def plugin_sources():
    return [p for p in sorted(PLUGIN.rglob("*")) if p.suffix in (".h", ".cpp") and "deps" not in p.parts]


def hud_columns():
    """Every name hud_csv_rows.cpp gives a column of the HUD's CSVs (and the few words it writes as values)."""
    return {s for s in string_literals(read(PLUGIN / "hud_csv_rows.cpp")) if re.fullmatch(r"[a-z][a-z0-9_]*", s)}


def columns_read(source):
    """The names compare_reference.py reads from the rows of the HUD's CSVs: r["name"], r.get("name"), "name" in r,
    names it reads through a module-level *_COLUMNS tuple, and the columns read_log renames. Leaves out the reference
    readers, OWN_VALUES and the names it adds to the rows itself."""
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
        # A run's set of logs: <name>.csv (hud-ticks.csv), <name>.<x>.csv (hud-<x>.csv), <name>.log.
        for file, suffix in logs.items():
            stem, extension = file.rsplit(".", 1)
            plain = file in ("hud-ticks.csv", log_file)
            self.assertEqual(suffix, f".{extension}" if plain else f".{stem.removeprefix('hud-')}.{extension}", file)
        # The companions compare_reference.py looks for next to a log.
        for suffix in re.findall(r"path\.stem\s*\+\s*\"([^\"]+)\"", read(ROOT / "tools" / "compare_reference.py")):
            self.assertIn(suffix, logs.values())

    def test_log_lines(self):
        lines = ps_table(self.common, "LogLines")
        self.assertTrue(re.fullmatch(lines["FirstFrame"], cpp_string(read(SHARED / "hud_contract.h"),
                                                                     "kHudLogFirstFrame")))
        # Each one matches a line the programs write (printf's %d as 1, %s left out), in the files common.psm1 names.
        sources = [PLUGIN / "main.cpp", PLUGIN / "hud_frame_hook.cpp", PLUGIN / "hud_gameinfo.cpp",
                   LAUNCHER / "main.cpp", LAUNCHER / "session.cpp", SHARED / "hud_contract.h"]
        written = [s.replace("%d", "1").replace("%s", "") for p in sources for s in string_literals(read(p))]
        for name, pattern in lines.items():
            self.assertTrue(any(re.search(pattern, s) for s in written), f"$LogLines.{name}: '{pattern}'")

    def test_plugin_environment(self):
        # testbench.ps1 sets or clears every variable the plugin reads, so none comes in from the shell.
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
