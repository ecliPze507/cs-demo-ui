"""Formats the C++ sources with the pinned clang-format, or checks them (--check, for CI).

Covers our files: hud_* in plugin/, and every tracked .cpp/.h outside plugin/ except deps/. Upstream's plugin files
are left alone, so subtree pulls don't conflict over layout; upstream formats them with the same major version. The
root .clang-format is plugin/.clang-format's style, for launcher/, shared/, tests/ and tools/.

The pin is tools/requirements-format.txt. This script uses the copy pip installed into out/clang-format of this
checkout, else of the main checkout (for a git worktree), else the one on PATH; --install installs the pinned version
into this checkout's out/clang-format when neither checkout has it.

Usage: python -I tools/format.py [--check] [--install] [--clang-format PATH]
"""

import argparse
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REQUIREMENTS = os.path.join(ROOT, "tools", "requirements-format.txt")
INSTALLED = os.path.join("out", "clang-format", "clang_format", "data", "bin", "clang-format.exe")


def required_major():
    with open(REQUIREMENTS, encoding="utf-8") as handle:
        return re.search(r"^clang-format==(\d+)\.", handle.read(), re.M).group(1)


def main_checkout():
    """The main checkout of this repository: the first entry of `git worktree list`."""
    out = subprocess.run(["git", "worktree", "list", "--porcelain"], cwd=ROOT, capture_output=True, text=True,
                         check=True)
    return out.stdout.splitlines()[0].removeprefix("worktree ")


def install():
    subprocess.run([sys.executable, "-m", "pip", "install", "--disable-pip-version-check", "--target",
                    os.path.join(ROOT, "out", "clang-format"), "--only-binary=:all:", "--require-hashes", "-r",
                    REQUIREMENTS], check=True)
    return os.path.join(ROOT, INSTALLED)


def find_clang_format(may_install):
    if os.environ.get("CLANG_FORMAT"):
        return os.environ["CLANG_FORMAT"]
    for checkout in ROOT, main_checkout():
        if os.path.exists(os.path.join(checkout, INSTALLED)):
            return os.path.join(checkout, INSTALLED)
    return install() if may_install else shutil.which("clang-format")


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
    parser.add_argument("--install", action="store_true", help="install the pinned clang-format if it isn't there")
    parser.add_argument("--clang-format")
    args = parser.parse_args()

    clang_format = args.clang_format or find_clang_format(args.install)
    if not clang_format:
        sys.exit("clang-format not found: run with --install, or pass --clang-format")
    version = subprocess.run([clang_format, "--version"], capture_output=True, text=True, check=True).stdout
    major = version.split("version ")[-1].split(".")[0]
    if major != required_major():
        sys.exit(f"need clang-format {required_major()}, got: {version.strip()}")

    files = list(sources())
    mode = ["--dry-run", "--Werror"] if args.check else ["-i"]
    failed, unexplained = [], False
    # In batches: Windows caps a command line at 32k characters.
    for start in range(0, len(files), 50):
        batch = files[start:start + 50]
        result = subprocess.run([clang_format, "--style=file", *mode, *batch], cwd=ROOT,
                                capture_output=True, text=True)
        if result.returncode:
            named = sorted({line.split(":")[0] for line in result.stderr.splitlines() if ": error:" in line})
            failed += named
            # A failure that names no file (a bad .clang-format, a file it can't read) fails too.
            unexplained |= not named
            if not args.check or not named:
                sys.stderr.write(result.stderr)

    if failed:
        print("Not formatted (run python -I tools/format.py):", *failed, sep="\n  ")
    if unexplained:
        print("clang-format failed; its output is above.")
    if failed or unexplained:
        return 1
    print(f"{len(files)} files {'checked: all formatted' if args.check else 'formatted in place'}.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
