"""The pinned versions in tools/pins.txt, for the Python tools (tools/common.psm1's Get-Pin reads the same file)."""

from pathlib import Path

PINS = Path(__file__).resolve().parent / "pins.txt"


def pin(name: str) -> str:
    """A value from tools/pins.txt ("name = value" lines)."""
    for line in PINS.read_text(encoding="utf-8").splitlines():
        key, equals, value = line.partition("=")
        if equals and not key.lstrip().startswith("#") and key.strip() == name:
            return value.strip()
    raise KeyError(f"no pin {name!r} in tools/pins.txt")
