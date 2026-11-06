"""server.dll must be the same wherever it's built (release.yml builds it twice and compares). MSVC's link-time code
generation places a function-local static with a run-time initializer, and its guard, by the build folder, so our
plugin code has none. python -I -m unittest discover -s tools"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PLUGIN = ROOT / "plugin" / "cs2-server-plugin"
SHARED = ROOT / "shared"

# An indented static (inside a function) of a std:: type, or initialized by a call or a lambda.
RUN_TIME_STATIC = re.compile(r"^\s+static\s+(?!constexpr\b)(?:const\s+)?(?:std::|[^;=]*=[^;]*[(\[])")


def offenders(text):
    return [line.strip() for line in text.splitlines() if RUN_TIME_STATIC.match(line)]


class BuildFolderTest(unittest.TestCase):
    def test_pattern(self):
        self.assertEqual(len(offenders("    static const bool isOn = [] {\n    static std::set<int> seen;\n"
                                       "    static const Status status = Read();\n")), 3)
        self.assertEqual(offenders('    static const char* const kNames[2] = {"a", "b"};\n    static bool isReady = '
                                   'false;\n    static constexpr int kSize = Size();\nstatic std::string list;\n'), [])

    def test_no_run_time_local_statics(self):
        sources = [*PLUGIN.glob("hud_*.cpp"), *PLUGIN.glob("hud_*.h"), *SHARED.glob("*.cpp"), *SHARED.glob("*.h")]
        found = {path.name: lines for path in sources if (lines := offenders(path.read_text(encoding="utf-8")))}
        self.assertEqual(found, {}, "make these file-scope statics, read on first use")


if __name__ == "__main__":
    unittest.main()
