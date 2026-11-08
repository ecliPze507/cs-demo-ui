from pathlib import Path

PINS = Path(__file__).resolve().parent / "pins.txt"


def pin(name: str) -> str:
    for line in PINS.read_text(encoding="utf-8").splitlines():
        key, equals, value = line.partition("=")
        if equals and not key.lstrip().startswith("#") and key.strip() == name:
            return value.strip()
    raise KeyError(f"no pin {name!r} in tools/pins.txt")
