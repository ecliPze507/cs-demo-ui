"""MSVC's LTCG places a function-local static with a run-time initializer, and in hud-csgo.dll an anonymous
namespace's globals, by the build folder."""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PLUGIN = ROOT / "plugin" / "cs2-server-plugin"
SHARED = ROOT / "shared"
CSGO = ROOT / "csgo-plugin"
LAUNCHER = ROOT / "launcher"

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

    def test_no_run_time_local_statics_in_the_launcher(self):
        sources = [path for folder in ("core", "src", "window") for pattern in ("*.cpp", "*.h")
                   for path in (LAUNCHER / folder).glob(pattern)]
        self.assertGreater(len(sources), 30)
        found = {path.relative_to(ROOT).as_posix(): lines for path in sources
                 if (lines := offenders(path.read_text(encoding="utf-8")))}
        self.assertEqual(found, {}, "make these file-scope statics, read on first use")

    def test_no_anonymous_namespace_in_the_csgo_plugin(self):
        # LTCG orders hud-csgo.dll's globals by name, and an anonymous namespace's names carry a hash of the folder.
        sources = [*CSGO.glob("*.cpp"), *CSGO.glob("*.h")]
        anonymous = re.compile(r"^\s*namespace\s*\{", re.M)
        found = [path.name for path in sources if anonymous.search(path.read_text(encoding="utf-8"))]
        self.assertEqual(found, [], "use a named namespace")


if __name__ == "__main__":
    unittest.main()
