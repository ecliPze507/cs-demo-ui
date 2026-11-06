"""Formats the C++ sources with clang-format 23, or checks them (--check, for CI).

Covers our files: hud_* in plugin/, and every tracked .cpp/.h outside plugin/ except deps/. Upstream's plugin files
are left alone, so subtree pulls don't conflict over layout; upstream formats them with the same version. The root
.clang-format is plugin/.clang-format's style, for launcher/, shared/, tests/ and tools/.

Install the pinned version into out/clang-format, where this script looks first:
    python -m pip install --target out/clang-format --only-binary=:all: --require-hashes -r tools/requirements-format.txt

Usage: python -I tools/format.py [--check] [--clang-format PATH]
"""

import argparse
import os
import shutil
import subprocess
import sys

REQUIRED_MAJOR = 23
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PINNED = os.path.join(ROOT, "out", "clang-format", "clang_format", "data", "bin", "clang-format.exe")


def default_clang_format():
    if os.environ.get("CLANG_FORMAT"):
        return os.environ["CLANG_FORMAT"]
    if os.path.exists(PINNED):
        return PINNED
    return shutil.which("clang-format")


def sources():
    # New files too, before they're added: a check that missed them passed locally and failed in CI (6 Nov 2026).
    out = subprocess.run(
        ["git", "ls-files", "--cached", "--others", "--exclude-standard", "*.cpp", "*.h"],
        cwd=ROOT,
        capture_output=True,
        text=True,
        check=True,
    )
    for path in sorted(set(out.stdout.splitlines())):
        parts = path.split("/")
        if "deps" in parts:
            continue
        if parts[0] == "plugin" and not parts[-1].startswith("hud_"):
            continue
        yield path


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="change nothing; fail if a file isn't formatted")
    parser.add_argument("--clang-format", default=default_clang_format())
    args = parser.parse_args()

    if not args.clang_format:
        sys.exit("clang-format not found: install tools/requirements-format.txt or pass --clang-format")
    version = subprocess.run([args.clang_format, "--version"], capture_output=True, text=True, check=True).stdout
    major = version.split("version ")[-1].split(".")[0]
    if major != str(REQUIRED_MAJOR):
        sys.exit(f"need clang-format {REQUIRED_MAJOR}, got: {version.strip()}")

    files = list(sources())
    mode = ["--dry-run", "--Werror"] if args.check else ["-i"]
    failed = []
    # In batches: Windows caps a command line at 32k characters.
    for start in range(0, len(files), 50):
        batch = files[start:start + 50]
        result = subprocess.run([args.clang_format, "--style=file", *mode, *batch], cwd=ROOT,
                                capture_output=True, text=True)
        if result.returncode:
            failed += sorted({line.split(":")[0] for line in result.stderr.splitlines() if ": error:" in line})
            if not args.check:
                sys.stderr.write(result.stderr)

    if failed:
        print("Not formatted (run python -I tools/format.py):", *failed, sep="\n  ")
        return 1
    print(f"{len(files)} files {'checked: all formatted' if args.check else 'formatted in place'}.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
