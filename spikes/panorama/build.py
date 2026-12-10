"""Writes the spike's VPK: the game's own demo controller script with the panel and one demo's data appended.

    python -I spikes/panorama/build.py --stock <huddemocontroller.vts_c> --history <demo>.hudhist --out cs_demo_ui.vpk
    python -I spikes/panorama/build.py --game "<CS2>\\game\\csgo" --synthetic --out cs_demo_ui.vpk

--stock is the compiled script as the game ships it (panorama/scripts/hud/huddemocontroller.vts_c in pak01);
--game takes it out of that install's pak01_dir.vpk. It is never stored in this repo: it is Valve's, and it must be
the running build's.
"""

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # python -I leaves the script's folder out

import encode  # noqa: E402
import hudhist  # noqa: E402
import vpk  # noqa: E402
import vres  # noqa: E402

SCRIPT_PATH = "panorama/scripts/hud/huddemocontroller.vts_c"
PANEL = Path(__file__).resolve().parent / "panel"
BEGIN, END = "/*cs-demo-ui spike begin*/", "/*cs-demo-ui spike end*/"


def data_script(index, chunks):
    names = {f"{player}_{chunk}": text for (player, chunk), text in sorted(chunks.items())}
    return (f"var CsDemoUiData = {json.dumps(index, separators=(',', ':'))};\n"
            f"var CsDemoUiChunks = {json.dumps(names, separators=(',', ':'))};\n")


def panel_script(history, weapons, tick_offset=0):
    index, chunks = encode.encode(history, weapons)
    index["tickOffset"] = tick_offset
    parts = [BEGIN, data_script(index, chunks)]
    parts += [(PANEL / name).read_text(encoding="utf-8") for name in ("core.js", "panel.js")]
    return "\n".join(parts + [END, ""])


def appended(stock_script, addition):
    """Valve's script, then ours. A script that already has ours (a VPK used as --stock) gets it replaced."""
    text = stock_script.decode("utf-8")
    if BEGIN in text:
        text = text[:text.index(BEGIN)].rstrip("\n")
    return (text + "\n" + addition).encode("utf-8")


def build(stock_resource, history, weapons, tick_offset=0):
    script = appended(vres.script_of(stock_resource), panel_script(history, weapons, tick_offset))
    return vpk.build({SCRIPT_PATH: vres.with_script(stock_resource, script)})


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--stock", type=Path)
    source.add_argument("--game", type=Path, help="CS2's game\\csgo folder")
    data = parser.add_mutually_exclusive_group(required=True)
    data.add_argument("--history", type=Path)
    data.add_argument("--synthetic", action="store_true", help="made-up players from tick 1000, 32 s")
    parser.add_argument("--players", help="comma-separated player table indices to keep (default: all)")
    parser.add_argument("--tick-offset", type=int, default=0, help="file tick = nTick + this")
    parser.add_argument("--loose", action="store_true",
                        help="write --out as a folder with the file under panorama\\..., not a VPK")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args(argv)

    stock = args.stock.read_bytes() if args.stock else vpk.read_from_game(args.game / "pak01_dir.vpk", SCRIPT_PATH)
    history = hudhist.synthetic() if args.synthetic else hudhist.read(args.history.read_bytes())
    if args.players:
        keep = [int(p) for p in args.players.split(",")]
        history.shots = [(keep.index(p), tick) for p, tick in history.shots if p in keep]
        history.players = [history.players[p] for p in keep]
        history.records = [history.records[p] for p in keep]
    blob = build(stock, history, encode.weapon_table(), args.tick_offset)
    files = vpk.read(blob)
    if args.loose:
        for path, content in files.items():
            target = args.out / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(content)
    else:
        args.out.write_bytes(blob)
    print(f"{args.out}: {len(blob):,} bytes, {len(history.players)} players, {history.tick_count:,} ticks "
          f"from {history.first_tick}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
