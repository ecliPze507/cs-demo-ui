# Scripted mouse input and window captures for the CS2 TEST COPY only. Sends input only while that game window is in
# front, captures only that window (PrintWindow). Steps come from a file, one per line:
#   move X Y            cursor to window client coordinates, then 0.3 s for the game to take it in
#   click               left click
#   down / up           left button down / up (for drags)
#   drag X Y N          move to X Y in N steps (button held after "down")
#   wheel N             N notches of the mouse wheel where the cursor is: up (away from the player) positive
#   sleep S
#   fromnow             later waitlogs only see csdm.log lines written after this point
#   waitlog REGEX [S]   wait for a csdm.log line matching REGEX (default timeout 60 s); each line matches once
#   shot NAME           capture the window to <outdir>/NAME.png
#   note TEXT           print a note into the timeline
# Usage: python -I drive.py <game pid> <steps file> <outdir> <csdm.log>   (session.ps1 -Mode steps finds the pid)
#        python -I drive.py --shot <game pid> <file.png>                  (capture.ps1)
# Tips for steps files: tools/ingame/README.md.
import ctypes
import re
import struct
import sys
import time
import zlib
from ctypes import wintypes

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32")
kernel32 = ctypes.WinDLL("kernel32")
user32.SetProcessDPIAware()


class MOUSEINPUT(ctypes.Structure):
    _fields_ = [("dx", wintypes.LONG), ("dy", wintypes.LONG), ("mouseData", wintypes.DWORD),
                ("dwFlags", wintypes.DWORD), ("time", wintypes.DWORD), ("dwExtraInfo", ctypes.c_size_t)]


class _U(ctypes.Union):
    _fields_ = [("mi", MOUSEINPUT), ("pad", ctypes.c_byte * 32)]


class INPUT(ctypes.Structure):
    _fields_ = [("type", wintypes.DWORD), ("u", _U)]


def mouse(flags, data=0):
    inp = INPUT(type=0)
    inp.u.mi = MOUSEINPUT(0, 0, data & 0xFFFFFFFF, flags, 0, 0)
    if user32.SendInput(1, ctypes.byref(inp), ctypes.sizeof(INPUT)) != 1:
        raise OSError(ctypes.get_last_error())


def window_pid(hwnd):
    pid = wintypes.DWORD()
    user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
    return pid.value


def game_window(pid):
    found = []
    proc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

    def visit(hwnd, _):
        if window_pid(hwnd) == pid and user32.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True

    user32.EnumWindows(proc(visit), 0)
    return found[0] if found else None


def in_front(pid):
    return window_pid(user32.GetForegroundWindow()) == pid


def focus(hwnd):
    front = user32.GetForegroundWindow()
    mine = kernel32.GetCurrentThreadId()
    theirs = user32.GetWindowThreadProcessId(front, None)
    user32.AttachThreadInput(mine, theirs, True)
    user32.ShowWindow(hwnd, 9)
    user32.BringWindowToTop(hwnd)
    user32.SetForegroundWindow(hwnd)
    user32.AttachThreadInput(mine, theirs, False)
    time.sleep(0.5)


def capture(hwnd, path):
    """The window's client area to a PNG. Returns PrintWindow's result and the size."""
    rect = wintypes.RECT()
    user32.GetClientRect(hwnd, ctypes.byref(rect))
    w, h = rect.right, rect.bottom
    hdc = user32.GetDC(hwnd)
    mem = gdi32.CreateCompatibleDC(hdc)
    bmp = gdi32.CreateCompatibleBitmap(hdc, w, h)
    gdi32.SelectObject(mem, bmp)
    ok = user32.PrintWindow(hwnd, mem, 3)  # PW_CLIENTONLY | PW_RENDERFULLCONTENT
    info = struct.pack("<IiiHHIIiiII", 40, w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
    buf = ctypes.create_string_buffer(w * h * 4)
    gdi32.GetDIBits(mem, bmp, 0, h, buf, info, 0)
    gdi32.DeleteObject(bmp)
    gdi32.DeleteDC(mem)
    user32.ReleaseDC(hwnd, hdc)
    raw = bytearray()
    data = buf.raw
    for y in range(h):
        row = data[y * w * 4:(y + 1) * w * 4]
        raw.append(0)
        rgb = bytearray(w * 3)
        rgb[0::3] = row[2::4]
        rgb[1::3] = row[1::4]
        rgb[2::3] = row[0::4]
        raw += rgb

    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)
    return ok, w, h


def main():
    # The console's code page (cp1252) can't print every character of a note or log line.
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    if sys.argv[1] == "--shot":
        pid, path = int(sys.argv[2]), sys.argv[3]
        hwnd = game_window(pid)
        if not hwnd:
            sys.exit("no game window")
        ok, w, h = capture(hwnd, path)
        print(f"captured {w}x{h} ok={bool(ok)} -> {path}")
        return
    pid, steps_path, outdir, log_path = int(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4]
    hwnd = game_window(pid)
    if not hwnd:
        sys.exit("no game window")
    # From the start of the log: a marker can come before this script starts. The markers are unique per run.
    log_pos = 0
    t0 = time.time()

    def say(text):
        print(f"{time.time() - t0:8.3f} {text}", flush=True)

    for line in open(steps_path, encoding="utf-8"):
        parts = line.strip().split(maxsplit=1)
        if not parts or parts[0].startswith("#"):
            continue
        op, arg = parts[0], (parts[1] if len(parts) > 1 else "")
        if op == "sleep":
            time.sleep(float(arg))
            continue
        if op == "note":
            say(f"note {arg}")
            continue
        if op == "fromnow":
            with open(log_path, "rb") as f:
                f.seek(0, 2)
                log_pos = f.tell()
            say(f"fromnow: log position {log_pos}")
            continue
        if op == "waitlog":
            pieces = arg.rsplit(maxsplit=1)
            timeout = 60.0
            if len(pieces) == 2 and re.fullmatch(r"[0-9.]+", pieces[1]):
                arg, timeout = pieces[0], float(pieces[1])
            pattern = re.compile(arg)
            deadline = time.time() + timeout
            hit = None
            while hit is None:
                with open(log_path, "rb") as f:
                    f.seek(log_pos)
                    complete = f.read().split(b"\n")[:-1]
                # The position moves by each line's bytes as read: a line that isn't valid UTF-8 decodes to
                # replacement characters of another length.
                for raw in complete:
                    log_pos += len(raw) + 1
                    text = raw.decode("utf-8", "replace")
                    if pattern.search(text):
                        hit = text
                        say(f"waitlog hit: {hit.strip()}")
                        break
                if hit is not None:
                    break
                if time.time() > deadline:
                    sys.exit(f"waitlog timeout: {arg}")
                time.sleep(0.02)
            continue
        if op == "shot":
            ok, _, _ = capture(hwnd, f"{outdir}/{arg}.png")
            say(f"shot {arg} ok={ok}")
            continue
        if not in_front(pid):
            focus(hwnd)
        if not in_front(pid):
            sys.exit(f"not sending: the game isn't in front (pid {window_pid(user32.GetForegroundWindow())} is)")
        if op == "move":
            x, y = (int(v) for v in arg.split())
            pt = wintypes.POINT(x, y)
            user32.ClientToScreen(hwnd, ctypes.byref(pt))
            user32.SetCursorPos(pt.x, pt.y)
            mouse(0x1)
            # A click right after a move can get lost at 4x.
            time.sleep(0.3)
            say(f"move {x} {y}")
        elif op == "click":
            mouse(0x2)
            time.sleep(0.04)
            mouse(0x4)
            say(f"click {arg}".strip())
        elif op == "wheel":
            for _ in range(abs(int(arg))):
                mouse(0x800, 120 if int(arg) > 0 else -120)  # MOUSEEVENTF_WHEEL, WHEEL_DELTA
                time.sleep(0.1)
            say(f"wheel {arg}")
        elif op == "down":
            mouse(0x2)
            say(f"down {arg}".strip())
        elif op == "up":
            mouse(0x4)
            say(f"up {arg}".strip())
        elif op == "drag":
            x, y, steps = (int(v) for v in arg.split())
            start = wintypes.POINT()
            user32.GetCursorPos(ctypes.byref(start))
            user32.ScreenToClient(hwnd, ctypes.byref(start))
            for i in range(1, steps + 1):
                pt = wintypes.POINT(round(start.x + (x - start.x) * i / steps), round(start.y + (y - start.y) * i / steps))
                user32.ClientToScreen(hwnd, ctypes.byref(pt))
                user32.SetCursorPos(pt.x, pt.y)
                mouse(0x1)
                time.sleep(0.02)
            say(f"drag to {x} {y} in {steps} steps")
        else:
            sys.exit(f"unknown step {line!r}")


main()
