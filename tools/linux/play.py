#!/usr/bin/env python3
"""Plays a CS2 demo with the cs-demo-ui panel on Linux: the counterpart of cs-demo-ui.exe.

Installs the plugin and its Vulkan layer into the game for this run, adds the session line to gameinfo.gi, starts CS2
through the Steam Linux Runtime and removes everything once the game closes. Steam must be running.

    python3 -I tools/linux/play.py demo.dem [--player STEAMID] [--game CS2_FOLDER] [-- extra CS2 options]

Build first (from plugin/cs2-server-plugin): `make build-sniper` (or `make build`). The history reader, optional, is
out/history/hud-history: `cd tools/history && CGO_ENABLED=0 go build -trimpath -o ../../out/history/hud-history .`
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import uuid
from pathlib import Path

# shared/gameinfo_session.h and shared/hud_contract.h
SESSION_FOLDER = "cs_demo_ui"
SESSION_MARKER = "// cs-demo-ui session"
GAMEINFO_TEMP_SUFFIX = ".cs-demo-ui.tmp"
ENV_FOLLOW_PLAYER = "HUD_FOLLOW_PLAYER"
ENV_HISTORY_FILE = "HUD_HISTORY_FILE"

# The layer's manifest, as CS Demo Manager writes it (src/node/counter-strike/launcher/cs2-server-plugin.ts). The
# loader enables an implicit layer only with a disable_environment, which nothing sets.
LAYER_LIBRARY = "libcsdm_vulkan_layer.so"
LAYER_ENABLE_ENV = "ENABLE_CSDM_OVERLAY"
LAYER_DISABLE_ENV = "DISABLE_CSDM_OVERLAY"

ROOT = Path(__file__).resolve().parents[2]
BUILT = ROOT / "static" / "cs2"
HISTORY_TOOL = ROOT / "out" / "history" / "hud-history"
DATA = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share") / "cs-demo-ui"
STEAM = Path.home() / ".local" / "share" / "Steam"


def fail(message):
    print(f"cs-demo-ui: {message}", file=sys.stderr)
    sys.exit(1)


def say(message):
    print(f"cs-demo-ui: {message}")


def tokens(line):
    """The words of a gameinfo.gi line, quotes removed, without its // comment."""
    line = line.rstrip("\r\n")
    words, i = [], 0
    while i < len(line):
        if line[i] in " \t":
            i += 1
        elif line.startswith("//", i):
            break
        elif line[i] == '"':
            close = line.find('"', i + 1)
            close = len(line) if close < 0 else close
            words.append(line[i + 1 : close])
            i = close + 1
        else:
            match = re.compile(r'[^ \t"]+?(?=//|[ \t"]|$)').match(line, i)
            words.append(match.group(0))
            i = match.end()
    return words


def normalise(path):
    return path.lower().replace("\\", "/").rstrip("/")


def is_session_line(line):
    words = tokens(line)
    return SESSION_MARKER in line or (len(words) >= 2 and normalise(words[1]) == f"csgo/{SESSION_FOLDER}")


def without_session_lines(content):
    lines = content.splitlines(keepends=True)
    kept = [line for line in lines if not is_session_line(line)]
    return "".join(kept), len(lines) - len(kept)


def with_session_line(content, session_id):
    """Adds the plugin's search path ahead of `Game csgo` in SearchPaths, like InsertSessionLine."""
    lines = content.splitlines(keepends=True)
    in_search_paths = False
    for index, line in enumerate(lines):
        words = tokens(line)
        if not in_search_paths:
            in_search_paths = len(words) == 1 and words[0].lower() == "searchpaths"
            continue
        if words == ["}"]:
            break
        if len(words) == 2 and words[0].lower() == "game" and normalise(words[1]) == "csgo":
            body = line.rstrip("\r\n")
            ending = line[len(body) :] or ("\r\n" if "\r\n" in content else "\n")
            indent = body[: len(body) - len(body.lstrip(" \t"))]
            lines.insert(index, f"{indent}Game\tcsgo/{SESSION_FOLDER}\t{SESSION_MARKER} {session_id}{ending}")
            return "".join(lines)
    fail('gameinfo.gi has no "Game csgo" search path')


def write_atomic(path, text):
    temp = path.with_name(path.name + GAMEINFO_TEMP_SUFFIX)
    with open(temp, "w", newline="", encoding="utf-8") as file:
        file.write(text)
        file.flush()
        os.fsync(file.fileno())
    shutil.copymode(path, temp)
    os.replace(temp, path)


def remove_session_line(gameinfo):
    content = gameinfo.read_text(encoding="utf-8")
    cleaned, removed = without_session_lines(content)
    if removed:
        write_atomic(gameinfo, cleaned)
    return removed


def find_game():
    """The CS2 folder from Steam's library list."""
    libraries = STEAM / "steamapps" / "libraryfolders.vdf"
    if libraries.exists():
        for path in re.findall(r'"path"\s+"([^"]+)"', libraries.read_text(encoding="utf-8", errors="replace")):
            game = Path(path) / "steamapps" / "common" / "Counter-Strike Global Offensive"
            if (game / "game" / "cs2.sh").exists():
                return game
    fail("CS2 not found in the Steam libraries: pass --game")


def find_runtime(game):
    """The Steam Linux Runtime 3.0 (sniper) entry point CS2 runs in."""
    candidates = [game.parent / "SteamLinuxRuntime_sniper", STEAM / "steamapps" / "common" / "SteamLinuxRuntime_sniper"]
    for folder in candidates:
        if (folder / "_v2-entry-point").exists():
            return folder / "_v2-entry-point"
    fail("Steam Linux Runtime 3.0 (sniper) isn't installed: install it from the Steam library, or start CS2 once")


def is_running(name):
    return subprocess.run(["pgrep", "-x", name], stdout=subprocess.DEVNULL).returncode == 0


def install(game):
    """Copies the plugin and the layer into the game's session folder; returns the folder."""
    plugin, layer = BUILT / "libserver.so", BUILT / LAYER_LIBRARY
    for built in (plugin, layer):
        if not built.exists():
            fail(f"{built} is missing: build it first (make build-sniper in plugin/cs2-server-plugin)")

    folder = game / "game" / "csgo" / SESSION_FOLDER
    shutil.rmtree(folder, ignore_errors=True)
    (folder / "bin" / "linuxsteamrt64").mkdir(parents=True)
    shutil.copy2(plugin, folder / "bin" / "linuxsteamrt64" / "libserver.so")

    vulkan = folder / "vulkan"
    (vulkan / "implicit_layer.d").mkdir(parents=True)
    shutil.copy2(layer, vulkan / LAYER_LIBRARY)
    manifest = {
        "file_format_version": "1.2.0",
        "layer": {
            "name": "VK_LAYER_csdm_overlay",
            "type": "GLOBAL",
            "library_path": str(vulkan / LAYER_LIBRARY),
            "api_version": "1.3.0",
            "implementation_version": "1",
            "description": "cs-demo-ui in-game panel",
            "enable_environment": {LAYER_ENABLE_ENV: "1"},
            "disable_environment": {LAYER_DISABLE_ENV: "1"},
        },
    }
    (vulkan / "implicit_layer.d" / "csdm_overlay.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return folder


def start_history(demo):
    """Reads the whole demo in the background, so the graph has the seconds before a seek. None when unavailable."""
    if not HISTORY_TOOL.exists():
        say(f"{HISTORY_TOOL} isn't built: after a seek, the graph starts empty")
        return None, None
    stat = demo.stat()
    tool = hashlib.sha256(HISTORY_TOOL.read_bytes()).hexdigest()
    key = hashlib.sha256(f"{demo}\0{stat.st_size}\0{stat.st_mtime_ns}\0{tool}".encode()).hexdigest()[:24]
    cache = DATA / "history"
    cache.mkdir(parents=True, exist_ok=True)
    path = cache / f"{key}.hudh"
    if path.exists():
        say("The whole demo was read before: after a seek, the graph shows the seconds before it.")
        return path, None
    process = subprocess.Popen(
        [str(HISTORY_TOOL), "-demo", str(demo), "-out", str(path)],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        preexec_fn=lambda: os.nice(10),
    )
    return path, process


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("demo", type=Path)
    parser.add_argument("--player", help="SteamID64 of the player to follow")
    parser.add_argument("--game", type=Path, help="CS2 folder, the one holding game/cs2.sh")
    parser.add_argument("extra", nargs="*", help="CS2 launch options, after --")
    args = parser.parse_args()

    demo = args.demo.resolve()
    if not demo.is_file():
        fail(f"{demo} isn't a file")
    game = (args.game or find_game()).resolve()
    if not (game / "game" / "cs2.sh").exists():
        fail(f"{game} isn't a CS2 folder (no game/cs2.sh)")
    runtime = find_runtime(game)
    if is_running("cs2"):
        fail("CS2 is already running: close it first")
    if not is_running("steam"):
        fail("Steam isn't running: start it first")

    gameinfo = game / "game" / "csgo" / "gameinfo.gi"
    if remove_session_line(gameinfo):
        say("Removed a session line left in gameinfo.gi by an earlier run")

    folder = install(game)
    history, history_process = start_history(demo)
    write_atomic(gameinfo, with_session_line(gameinfo.read_text(encoding="utf-8"), uuid.uuid4().hex))

    env = dict(os.environ)
    layers = str(folder / "vulkan" / "implicit_layer.d")
    env["VK_ADD_IMPLICIT_LAYER_PATH"] = ":".join(filter(None, [layers, env.get("VK_ADD_IMPLICIT_LAYER_PATH")]))
    # Older loaders only search $XDG_DATA_DIRS/vulkan/implicit_layer.d.
    env["XDG_DATA_DIRS"] = ":".join([str(folder), env.get("XDG_DATA_DIRS") or "/usr/local/share:/usr/share"])
    env[LAYER_ENABLE_ENV] = "1"
    # The runtime's container sees the home folder and the Steam libraries; make sure it sees the demo too.
    shared = [str(demo.parent)] + ([str(history.parent)] if history else [])
    env["PRESSURE_VESSEL_FILESYSTEMS_RO"] = ":".join(filter(None, shared + [env.get("PRESSURE_VESSEL_FILESYSTEMS_RO")]))
    env.pop(ENV_FOLLOW_PLAYER, None)
    env.pop(ENV_HISTORY_FILE, None)
    if args.player:
        env[ENV_FOLLOW_PLAYER] = args.player
    if history:
        env[ENV_HISTORY_FILE] = str(history)

    command = [str(runtime), "--verb=waitforexitandrun", "--", str(game / "game" / "cs2.sh"), "-insecure", "-novid"]
    if not any(argument.lstrip("+") == "cl_demo_predict" for argument in args.extra):
        command += ["+cl_demo_predict", "2"]
    command += ["+playdemo", str(demo)] + args.extra

    log = game / "game" / "bin" / "linuxsteamrt64" / "csdm.log"
    say(f"Starting CS2 on {demo.name}. The plugin log: {log}")
    previous = signal.signal(signal.SIGINT, signal.SIG_IGN)
    try:
        subprocess.run(command, env=env, cwd=game / "game")
    finally:
        signal.signal(signal.SIGINT, previous)
        if history_process and history_process.poll() is None:
            history_process.terminate()
            history_process.wait()
            for partial in history.parent.glob(history.name + ".*"):
                partial.unlink(missing_ok=True)
        if remove_session_line(gameinfo):
            say("Removed the session line from gameinfo.gi (the plugin didn't load, see the log)")
        shutil.rmtree(folder, ignore_errors=True)
    say("CS2 closed, the plugin is removed.")


if __name__ == "__main__":
    main()
