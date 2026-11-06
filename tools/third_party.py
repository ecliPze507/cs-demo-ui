#!/usr/bin/env python3
"""The third-party code inside cs-demo-ui's release binaries, in one place.

  python -I tools/third_party.py notices           # writes THIRD-PARTY-NOTICES.md
  python -I tools/third_party.py notices --check   # fails if THIRD-PARTY-NOTICES.md is out of date (CI)
  python -I tools/third_party.py sbom --version 1.0.0 --output dist/cs-demo-ui.cdx.json   # CycloneDX 1.6 SBOM
  python -I tools/third_party.py go-check out/history/hud-history.exe   # the Go modules below are what it links (CI)

Versions come from git (submodule commits, HEAD), tools/pins.txt and tools/history/go.mod, licence texts from the files
in the checkout (the Go modules' copies in tools/history/licences, which go-check compares with the module cache).
Standard library only. After a `git subtree pull` of the plugin, update upstream_commit in tools/pins.txt; after a
change to tools/history/go.mod, update GO_MODULES and the licence copies.
"""

import argparse
import json
import os
import subprocess
import sys
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NOTICES = ROOT / "THIRD-PARTY-NOTICES.md"
DEPS = "plugin/cs2-server-plugin/deps"
HISTORY = ROOT / "tools" / "history"
GO_LICENCES = "tools/history/licences"


def pin(name: str) -> str:
    """A value from tools/pins.txt ("name = value" lines)."""
    for line in (ROOT / "tools" / "pins.txt").read_text(encoding="utf-8").splitlines():
        key, equals, value = line.partition("=")
        if equals and not key.lstrip().startswith("#") and key.strip() == name:
            return value.strip()
    raise KeyError(f"no pin {name!r} in tools/pins.txt")


UPSTREAM_COMMIT = pin("upstream_commit")
GO_TOOLCHAIN = pin("go_toolchain")
# The module tools/history/build.ps1 replaces with a copy built without its network code.
GO_PATCHED = "github.com/markus-wa/demoinfocs-golang/v6"

# Everything compiled or linked into server.dll, hud-launcher.exe or hud-history.exe. The MSVC runtime, linked
# statically, needs no notice.
COMPONENTS = [
    {
        "ref": "cs-demo-manager-plugin",
        "name": "CS Demo Manager CS2 server plugin",
        "supplier": "AkiVer",
        "repo": "akiver/cs-demo-manager",
        "commit": UPSTREAM_COMMIT,
        "licence": "MIT",
        "licence_file": "plugin/LICENSE",
        "about": "The plugin cs-demo-ui forks (`plugin/`), in server.dll.",
    },
    {
        "ref": "imgui",
        "name": "Dear ImGui",
        "supplier": "Omar Cornut",
        "repo": "ocornut/imgui",
        "submodule": f"{DEPS}/imgui",
        "licence": "MIT",
        "licence_file": f"{DEPS}/imgui/LICENSE.txt",
        "about": "Draws the HUD panel, in server.dll.",
    },
    {
        "ref": "nlohmann-json",
        "name": "JSON for Modern C++",
        "supplier": "Niels Lohmann",
        "repo": "nlohmann/json",
        "submodule": f"{DEPS}/json",
        "licence": "MIT",
        "licence_file": f"{DEPS}/json/LICENSE.MIT",
        "about": "Reads and writes the panel settings, in server.dll; reads them in hud-launcher.exe.",
    },
    {
        "ref": "saira-semi-condensed",
        "name": "Saira Semi Condensed (font)",
        "supplier": "The Saira Project Authors",
        "repo": "google/fonts",
        "commit": "f2480dad6f8e7b1f42c023d3542e55eb8c3a2822",
        "licence": "OFL-1.1",
        "licence_file": "fonts/saira-semi-condensed/OFL.txt",
        "about": "The HUD panel's typeface, Bold and SemiBold, unmodified (`fonts/saira-semi-condensed/`), embedded in "
        "server.dll as resources.",
    },
    {
        "ref": "protobuf",
        "name": "Protocol Buffers",
        "supplier": "Google",
        "repo": "protocolbuffers/protobuf",
        "version": "3.21.8",
        "licence": "BSD-3-Clause",
        "licence_file": f"{DEPS}/s2sdk/thirdparty/protobuf-3.21.8/LICENSE",
        "about": "Decodes demo messages, in server.dll (linked from s2sdk's prebuilt libprotobuf.lib).",
    },
    {
        "ref": "s2sdk",
        "name": "Source 2 SDK (AlliedModders s2sdk)",
        "supplier": "Valve Corporation; AlliedModders",
        "repo": "alliedmodders/s2sdk",
        "submodule": f"{DEPS}/s2sdk",
        "licence": None,
        "about": "Valve's engine headers the plugin compiles against, in server.dll.",
        "terms": (
            "The plugin is built against Valve's Source 2 SDK headers as published in AlliedModders' s2sdk. Those files "
            "carry \"Copyright Valve Corporation, All rights reserved.\" They are not covered by the MIT licence or by "
            "any other open-source licence, and s2sdk ships no licence file. Valve's terms apply to that code."
        ),
    },
]


def go_module(ref, name, supplier, module, version, repo, licence, licence_file, module_licence, about):
    return {
        "ref": ref,
        "name": name,
        "supplier": supplier,
        "module": module,
        "version": version,
        "repo": repo,
        "licence": licence,
        "licence_file": f"{GO_LICENCES}/{licence_file}",
        "module_licence": module_licence,
        "about": about,
        "purl": f"pkg:golang/{module}@{version}",
    }


# What hud-history.exe links: exactly the modules `go version -m` lists for it (go-check), and Go itself.
GO_MODULES = [
    go_module("demoinfocs-golang", "demoinfocs-golang", "Markus Walther", "github.com/markus-wa/demoinfocs-golang/v6",
              "v6.0.0-rc.1", "markus-wa/demoinfocs-golang", "MIT", "demoinfocs-golang.txt", "LICENSE.md",
              "Reads the demo, in hud-history.exe. Built without its live CSTV broadcast reader, its only network code "
              "(`tools/history/build.ps1` leaves out the one line of `pkg/demoinfocs/parser.go` that refers to it)."),
    go_module("go-unassert", "go-unassert", "Markus Walther", "github.com/markus-wa/go-unassert", "v0.1.3",
              "markus-wa/go-unassert", "MIT", "go-unassert.txt", "LICENSE.md",
              "Used by demoinfocs-golang, in hud-history.exe."),
    go_module("gobitread", "gobitread", "Markus Walther", "github.com/markus-wa/gobitread", "v0.2.5",
              "markus-wa/gobitread", "MIT", "gobitread.txt", "LICENSE.md",
              "Used by demoinfocs-golang, in hud-history.exe."),
    go_module("godispatch", "godispatch", "Markus Walther", "github.com/markus-wa/godispatch", "v1.5.1",
              "markus-wa/godispatch", "MIT", "godispatch.txt", "LICENSE.md",
              "Used by demoinfocs-golang, in hud-history.exe."),
    go_module("ice-cipher-go", "ice-cipher-go", "Markus Walther", "github.com/markus-wa/ice-cipher-go", "v1.0.0",
              "markus-wa/ice-cipher-go", "MIT", "ice-cipher-go.txt", "LICENSE.md",
              "Used by demoinfocs-golang, in hud-history.exe."),
    go_module("quickhull-go", "quickhull-go", "Markus Walther", "github.com/markus-wa/quickhull-go/v2", "v2.2.0",
              "markus-wa/quickhull-go", "MIT", "quickhull-go.txt", "LICENSE.md",
              "Used by demoinfocs-golang, in hud-history.exe."),
    go_module("golang-geo", "S2 geometry library in Go (golang/geo)", "Google", "github.com/golang/geo",
              "v0.0.0-20230421003525-6adc56603217", "golang/geo", "Apache-2.0", "geo.txt", "LICENSE",
              "Vector types used by demoinfocs-golang, in hud-history.exe."),
    go_module("golang-snappy", "Snappy compression in Go (golang/snappy)", "The Snappy-Go Authors",
              "github.com/golang/snappy", "v1.0.0", "golang/snappy", "BSD-3-Clause", "snappy.txt", "LICENSE",
              "Decompresses demo data for demoinfocs-golang, in hud-history.exe."),
    go_module("protobuf-go", "Go Protocol Buffers", "The Go Authors", "google.golang.org/protobuf", "v1.36.12",
              "protocolbuffers/protobuf-go", "BSD-3-Clause", "protobuf-go.txt", "LICENSE",
              "Decodes demo messages for demoinfocs-golang, in hud-history.exe."),
]
GO_STDLIB = {
    "ref": "go-stdlib",
    "name": "Go standard library and runtime",
    "supplier": "The Go Authors",
    "version": GO_TOOLCHAIN,
    "repo": "golang/go",
    "licence": "BSD-3-Clause",
    "licence_file": f"{GO_LICENCES}/go.txt",
    "about": f"Compiled into hud-history.exe ({GO_TOOLCHAIN}).",
    "purl": f"pkg:golang/stdlib@{GO_TOOLCHAIN.removeprefix('go')}",
}
COMPONENTS += GO_MODULES + [GO_STDLIB]

NOT_INCLUDED = (
    "Not in the release binaries: easywsclient (CS Demo Manager's WebSocket client, compiled out of this build so the "
    "plugin opens no sockets), demoinfocs-golang's live CSTV broadcast reader (`pkg/demoinfocs/cstv`, an HTTP client, "
    "left out of hud-history.exe's build so it has no network code) and doctest (unit tests only)."
)


def git(*args: str) -> str:
    return subprocess.run(["git", *args], cwd=ROOT, check=True, capture_output=True, text=True).stdout.strip()


def commit_of(component: dict) -> str:
    if "commit" in component:
        return component["commit"]
    if "submodule" in component:
        # "160000 commit <sha>\t<path>": the commit this checkout pins, without needing the submodule fetched.
        return git("ls-tree", "HEAD", component["submodule"]).split()[2]
    return ""


def version_of(component: dict) -> str:
    return component.get("version") or commit_of(component)


def make_notices() -> str:
    lines = [
        "# Third-party notices",
        "",
        "cs-demo-ui's release binaries, `server.dll`, `hud-launcher.exe` and `hud-history.exe`, contain code from these "
        "projects, under these terms.",
        "",
        "Generated by `tools/third_party.py notices`; don't edit by hand.",
        "",
    ]
    for component in COMPONENTS:
        source = f"https://github.com/{component['repo']}"
        commit = commit_of(component)
        version = component.get("version")
        pinned = f"version {version}" if version else f"commit `{commit}`"
        if "module" in component:
            pinned = f"Go module `{component['module']}`, {pinned}"
        lines +=[f"## {component['name']}", "", f"- Source: {source}, {pinned}", f"- {component['about']}"]
        if component["licence"]:
            text = (ROOT / component["licence_file"]).read_text(encoding="utf-8").strip()
            lines += [f"- Licence: {component['licence']}", "", "```text", text, "```", ""]
        else:
            lines += ["- Licence: none (see below)", "", component["terms"], ""]
    lines += ["## Not included", "", NOT_INCLUDED, ""]
    return "\n".join(lines)


def make_sbom(version: str) -> dict:
    head = git("rev-parse", "HEAD")
    timestamp = git("log", "-1", "--format=%cI", "HEAD")
    components = []
    for component in COMPONENTS:
        commit = commit_of(component)
        entry = {
            "type": "library",
            "bom-ref": component["ref"],
            "name": component["name"],
            "version": version_of(component),
            "supplier": {"name": component["supplier"]},
            "licenses": (
                [{"license": {"id": component["licence"]}}]
                if component["licence"]
                else [{"license": {"name": "Valve Source 2 SDK terms (all rights reserved)"}}]
            ),
            "externalReferences": [{"type": "vcs", "url": f"https://github.com/{component['repo']}"}],
            "description": component["about"],
        }
        if "purl" in component:
            entry["purl"] = component["purl"]
        elif commit:
            entry["purl"] = f"pkg:github/{component['repo']}@{commit}"
        components.append(entry)
    return {
        "bomFormat": "CycloneDX",
        "specVersion": "1.6",
        # Derived from the version and commit, so the same release always gets the same SBOM.
        "serialNumber": f"urn:uuid:{uuid.uuid5(uuid.NAMESPACE_URL, f'cs-demo-ui/{version}/{head}')}",
        "version": 1,
        "metadata": {
            "timestamp": timestamp,
            "tools": {"components": [{"type": "application", "name": "tools/third_party.py"}]},
            "component": {
                "type": "application",
                "bom-ref": "cs-demo-ui",
                "name": "cs-demo-ui",
                "version": version,
                "licenses": [{"license": {"id": "MIT"}}],
                "purl": f"pkg:github/kauffinger/cs-demo-ui@{head}",
                "externalReferences": [{"type": "vcs", "url": "https://github.com/kauffinger/cs-demo-ui"}],
            },
        },
        "components": components,
        "dependencies": [{"ref": "cs-demo-ui", "dependsOn": [c["ref"] for c in COMPONENTS]}],
    }


def go(*args: str) -> str:
    env = dict(os.environ, GOTOOLCHAIN=GO_TOOLCHAIN, GOFLAGS="-mod=readonly")
    return subprocess.run(["go", *args], cwd=HISTORY, env=env, check=True, capture_output=True, text=True).stdout


def same_text(a: Path, b: Path) -> bool:
    return a.read_text(encoding="utf-8").strip() == b.read_text(encoding="utf-8").strip()


def go_check(binary: Path) -> list:
    """What's wrong between hud-history.exe's build info, GO_MODULES and the licence copies: nothing when empty."""
    problems = []
    try:
        info = go("version", "-m", str(binary.resolve())).splitlines()
    except subprocess.CalledProcessError as error:
        return [f"no Go build info in {binary}: {error.stderr.strip() or error.stdout.strip()}"]
    toolchain = info[0].rsplit(": ", 1)[-1].strip()
    if toolchain != GO_TOOLCHAIN:
        problems.append(f"built with {toolchain}, not {GO_TOOLCHAIN}")
    linked, replaced, settings = {}, {}, {}
    last = None
    for line in info[1:]:
        fields = line.strip().split("\t")
        if fields[0] == "dep":
            linked[fields[1]] = fields[2]
            last = fields[1]
        elif fields[0] == "=>":
            replaced[last] = fields[1]
        elif fields[0] == "build" and "=" in fields[1]:
            key, _, value = fields[1].partition("=")
            settings[key] = value
    expected = {c["module"]: c["version"] for c in GO_MODULES}
    for module in sorted(set(linked) | set(expected)):
        if linked.get(module) != expected.get(module):
            problems.append(f"{module}: linked {linked.get(module, 'no')}, listed {expected.get(module, 'no')}")
    # A relative path, so the build info names no folder of the machine that built it.
    if set(replaced) != {GO_PATCHED} or not replaced[GO_PATCHED].startswith("../"):
        problems.append(f"replaced modules {replaced}, expected only {GO_PATCHED}, by a relative path")
    for key, value in {"-trimpath": "true", "CGO_ENABLED": "0", "GOOS": "windows", "GOARCH": "amd64"}.items():
        if settings.get(key) != value:
            problems.append(f"build setting {key}={settings.get(key)}, expected {value}")

    # The licence copies are the modules' own, as go.sum pins them (the module cache, after `go mod verify`).
    folders = {}
    for line in go("list", "-m", "-f", "{{.Path}}\t{{.Version}}\t{{.Dir}}", "all").splitlines():
        path, version, folder = (line.split("\t") + ["", ""])[:3]
        folders[(path, version)] = folder
    for component in GO_MODULES:
        folder = folders.get((component["module"], component["version"]))
        if not folder:
            problems.append(f"{component['module']} {component['version']} isn't in the module cache: build first")
        elif not same_text(Path(folder) / component["module_licence"], ROOT / component["licence_file"]):
            problems.append(f"{component['licence_file']} isn't {component['module']}'s {component['module_licence']}")
    goroot = Path(go("env", "GOROOT").strip())
    if not same_text(goroot / "LICENSE", ROOT / GO_STDLIB["licence_file"]):
        problems.append(f"{GO_STDLIB['licence_file']} isn't {goroot / 'LICENSE'}")
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    notices = commands.add_parser("notices", help="write THIRD-PARTY-NOTICES.md")
    notices.add_argument("--check", action="store_true", help="only check it's up to date")
    sbom = commands.add_parser("sbom", help="write a CycloneDX SBOM")
    sbom.add_argument("--version", required=True)
    sbom.add_argument("--output", type=Path, required=True)
    check = commands.add_parser("go-check", help="check hud-history.exe links exactly the Go modules listed")
    check.add_argument("binary", type=Path)
    args = parser.parse_args()

    if args.command == "go-check":
        problems = go_check(args.binary)
        for problem in problems:
            print(f"go-check: {problem}")
        if not problems:
            print(f"{args.binary} links exactly the {len(GO_MODULES)} Go modules listed, built with {GO_TOOLCHAIN}; "
                  "the licence copies match")
        return 1 if problems else 0

    if args.command == "notices":
        text = make_notices()
        if args.check:
            current = NOTICES.read_text(encoding="utf-8") if NOTICES.exists() else ""
            if current != text:
                print("THIRD-PARTY-NOTICES.md is out of date: run python -I tools/third_party.py notices")
                return 1
            print("THIRD-PARTY-NOTICES.md is up to date")
            return 0
        NOTICES.write_text(text, encoding="utf-8", newline="\n")
        print(f"Wrote {NOTICES}")
        return 0

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(make_sbom(args.version), indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"Wrote {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
