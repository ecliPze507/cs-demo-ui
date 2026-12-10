# End-to-end check of cs-demo-ui.exe on a CS2 test copy. Run it through tools/window_check.ps1, which sets up the test
# copy, a scratch LOCALAPPDATA and the window's dump, and cleans up.
#
# The window writes what each frame drew to HUD_DEV_WINDOW_DUMP (kind, rect, text), so this clicks controls by their
# label and times each step from the input to the first frame that shows its result. Screenshots and report.md go to
# --out.
#
# Input reaches the window as the messages a person's input makes: the mouse's move, press and release, the
# keyboard's characters. Injected input (SendInput) would be dropped whenever a window of a higher integrity level,
# such as a Windows Security prompt, is in front. Drag and drop is a real OLE drag from another process, so it needs
# the window to be on top on screen.
import argparse
import ctypes
import os
import shutil
import statistics
import subprocess
import sys
import time
from ctypes import wintypes

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "ingame"))
import drive  # noqa: E402  (mouse, focus, capture)

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi")
kernel32.GetTickCount64.restype = ctypes.c_ulonglong
kernel32.OpenProcess.restype = wintypes.HANDLE
user32.GetClipboardData.restype = wintypes.HANDLE
kernel32.GlobalLock.restype = ctypes.c_void_p
kernel32.GlobalLock.argtypes = [wintypes.HGLOBAL]
kernel32.GlobalUnlock.argtypes = [wintypes.HGLOBAL]
kernel32.GlobalAlloc.restype = wintypes.HGLOBAL
kernel32.GlobalAlloc.argtypes = [wintypes.UINT, ctypes.c_size_t]
user32.SetClipboardData.argtypes = [wintypes.UINT, wintypes.HANDLE]
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.SendMessageW.restype = ctypes.c_ssize_t

WM_NULL, WM_CLOSE, WM_SETTEXT, WM_KEYDOWN, WM_KEYUP, WM_CHAR = 0x0000, 0x0010, 0x000C, 0x0100, 0x0101, 0x0102
WM_SYSCOMMAND, WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, BM_CLICK = 0x0112, 0x0200, 0x0201, 0x0202, 0x00F5
SC_CLOSE = 0xF060
SW_RESTORE = 9
VK_CONTROL = 0x11
CREATE_NO_WINDOW = 0x08000000
SYNCHRONIZE = 0x00100000
PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
WINDOW_CLASS = "cs-demo-ui-window"
HWND_TOPMOST = wintypes.HWND(-1)
SWP_NOMOVE, SWP_NOSIZE = 0x2, 0x1

DRAG_SOURCE = r"""
# An OLE drag of one file, as Explorer starts it, dropped where the cursor is: on the window under test.
param([string]$Path, [int]$X, [int]$Y)
Add-Type -AssemblyName System.Windows.Forms
$form = New-Object Windows.Forms.Form
$form.Text = 'window-check drag source'
$form.FormBorderStyle = 'None'
$form.StartPosition = 'Manual'
$form.Location = New-Object Drawing.Point(40, 40)
$form.Size = New-Object Drawing.Size(220, 70)
$form.ShowInTaskbar = $false
$state = @{ Calls = 0 }
$form.Add_QueryContinueDrag({
    param($sender, $e)
    $state.Calls++
    $e.Action = if ($state.Calls -lt 20) { [Windows.Forms.DragAction]::Continue } else { [Windows.Forms.DragAction]::Drop }
})
$timer = New-Object Windows.Forms.Timer
$timer.Interval = 300
$timer.Add_Tick({
    $timer.Stop()
    [Windows.Forms.Cursor]::Position = New-Object Drawing.Point($X, $Y)
    $data = New-Object Windows.Forms.DataObject([Windows.Forms.DataFormats]::FileDrop, [string[]]@($Path))
    [void]$form.DoDragDrop($data, [Windows.Forms.DragDropEffects]::Copy)
    $form.Close()
})
$form.Add_Shown({ $timer.Start() })
[Windows.Forms.Application]::Run($form)
"""


def post(hwnd, message, wparam=0, lparam=0):
    if not user32.PostMessageW(hwnd, message, wparam, lparam):
        raise OSError(ctypes.get_last_error())


def now():
    return kernel32.GetTickCount64()


class Dump:
    def __init__(self, frame, tick, phase, items):
        self.frame, self.tick, self.phase, self.items = frame, tick, phase, items

    def find(self, kind=None, text=None):
        for item in self.items:
            if (kind is None or item["kind"] == kind or (kind == "row" and item["kind"].startswith("row-"))) and (
                    text is None or text in item["text"]):
                return item
        return None

    def texts(self, kind=None):
        return [i["text"] for i in self.items if kind is None or i["kind"] == kind]


def read_dump(path):
    try:
        with open(path, encoding="utf-8") as f:
            lines = f.read().split("\n")
    except OSError:
        return None
    head = lines[0].split("\t")
    if len(head) < 4 or head[0] != "frame":
        return None
    items = []
    for line in lines[1:]:
        parts = line.split("\t")
        if len(parts) >= 6:
            items.append({"kind": parts[0], "x0": float(parts[1]), "y0": float(parts[2]), "x1": float(parts[3]),
                          "y1": float(parts[4]), "text": "\t".join(parts[5:])})
    return Dump(int(head[1]), int(head[2]), head[3], items)


def dialog_edit(dialog):
    """The file name box of a file dialog: the Edit inside its ComboBoxEx32."""
    found = []
    proc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

    def visit(hwnd, _):
        name = ctypes.create_unicode_buffer(64)
        user32.GetClassNameW(hwnd, name, 64)
        parent = ctypes.create_unicode_buffer(64)
        user32.GetClassNameW(user32.GetParent(user32.GetParent(hwnd)), parent, 64)
        if name.value == "Edit" and parent.value == "ComboBoxEx32":
            found.append(hwnd)
        return True

    user32.EnumChildWindows(dialog, proc(visit), 0)
    return found[0] if found else None


def processes(name):
    out = subprocess.run(["tasklist", "/FI", f"IMAGENAME eq {name}", "/FO", "CSV", "/NH"], capture_output=True,
                         text=True).stdout
    return [int(line.split('","')[1]) for line in out.splitlines() if line.startswith('"')]


def visible_windows(pid):
    found = []
    proc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

    def visit(hwnd, _):
        if drive.window_pid(hwnd) == pid and user32.IsWindowVisible(hwnd):
            name = ctypes.create_unicode_buffer(64)
            user32.GetClassNameW(hwnd, name, 64)
            found.append((hwnd, name.value))
        return True

    user32.EnumWindows(proc(visit), 0)
    return found


class FILETIME(ctypes.Structure):
    _fields_ = [("lo", wintypes.DWORD), ("hi", wintypes.DWORD)]


class MEMORY(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("faults", wintypes.DWORD)] + [
        (n, ctypes.c_size_t) for n in ("peakWs", "ws", "a", "b", "c", "d", "pagefile", "peakPagefile", "private")]


def cpu_ms(handle):
    times = [FILETIME() for _ in range(4)]
    kernel32.GetProcessTimes(handle, *[ctypes.byref(t) for t in times])
    return sum((t.hi << 32 | t.lo) for t in times[2:]) / 10000


def private_mb(handle):
    info = MEMORY()
    info.cb = ctypes.sizeof(MEMORY)
    psapi.GetProcessMemoryInfo(handle, ctypes.byref(info), info.cb)
    return info.private / 1048576


def clipboard_text():
    if not user32.OpenClipboard(None):
        return None
    try:
        handle = user32.GetClipboardData(13)
        if not handle:
            return None
        data = kernel32.GlobalLock(handle)
        try:
            return ctypes.wstring_at(data)
        finally:
            kernel32.GlobalUnlock(handle)
    finally:
        user32.CloseClipboard()


def set_clipboard_text(text):
    if text is None or not user32.OpenClipboard(None):
        return
    try:
        user32.EmptyClipboard()
        data = (text + "\0").encode("utf-16-le")
        handle = kernel32.GlobalAlloc(0x2, len(data))
        ctypes.memmove(kernel32.GlobalLock(handle), data, len(data))
        kernel32.GlobalUnlock(handle)
        user32.SetClipboardData(13, handle)
    finally:
        user32.CloseClipboard()


class Check:
    def __init__(self, args):
        self.args = args
        self.dump_path = os.environ["HUD_DEV_WINDOW_DUMP"]
        self.out = args.out
        self.steps = []
        self.latencies = []
        self.hwnd = None
        self.process = None
        self.fake = None

    # --- reporting ---

    def step(self, name, ok, detail="", shot=None):
        self.steps.append((name, ok, detail, shot))
        print(f"{'PASS' if ok else 'FAIL'}  {name}  {detail}", flush=True)

    def shot(self, name, hwnd=None):
        time.sleep(0.3)  # the compositor shows a new frame a little after it's drawn
        path = os.path.join(self.out, name + ".png")
        drive.capture(hwnd or self.hwnd, path)
        return name + ".png"

    # --- the window ---

    def dump(self):
        # The window replaces the file each frame: a read can meet the swap.
        for _ in range(100):
            d = read_dump(self.dump_path)
            if d is not None:
                return d
            time.sleep(0.01)
        return None

    def wait(self, test, seconds=10.0, since=0):
        """The first dump drawn at or after `since` for which test(dump) holds, else None."""
        deadline = time.time() + seconds
        while time.time() < deadline:
            d = self.dump()
            if d is not None and d.tick >= since and test(d):
                return d
            time.sleep(0.01)
        return None

    def point(self, item):
        pt = wintypes.POINT(int((item["x0"] + item["x1"]) / 2), int((item["y0"] + item["y1"]) / 2))
        user32.ClientToScreen(self.hwnd, ctypes.byref(pt))
        return pt

    def keep_in_front(self):
        user32.SetWindowPos(self.hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE)

    def click(self, item):
        """Clicks an item from the dump; returns the tick of the input. The move, press and release are posted in one
        burst, so they reach the window before the WM_MOUSELEAVE that Windows posts when the real cursor isn't over
        it (another window in front)."""
        self.keep_in_front()
        x, y = int((item["x0"] + item["x1"]) / 2), int((item["y0"] + item["y1"]) / 2)
        pt = self.point(item)
        user32.SetCursorPos(pt.x, pt.y)
        where = y << 16 | x
        at = now()
        post(self.hwnd, WM_MOUSEMOVE, 0, where)
        post(self.hwnd, WM_LBUTTONDOWN, 1, where)
        post(self.hwnd, WM_LBUTTONUP, 0, where)
        return at

    def is_covered(self, item):
        """Something else is under the item on screen, e.g. a Windows Security prompt's dimmed overlay."""
        top = user32.WindowFromPoint(self.point(item))
        return user32.GetAncestor(top, 2) != self.hwnd

    def type_text(self, text):
        for ch in text:
            post(self.hwnd, WM_CHAR, ord(ch), 1)
            time.sleep(0.015)

    def ctrl_key(self, vk):
        """Ctrl+key: Ctrl held in the window thread's key state, the key as messages."""
        mine = kernel32.GetCurrentThreadId()
        theirs = user32.GetWindowThreadProcessId(self.hwnd, None)
        user32.AttachThreadInput(mine, theirs, True)
        try:
            state = (ctypes.c_ubyte * 256)()
            user32.GetKeyboardState(state)
            state[VK_CONTROL] |= 0x80
            user32.SetKeyboardState(state)
            post(self.hwnd, WM_KEYDOWN, vk, 1)
            time.sleep(0.05)
            at = now()
            post(self.hwnd, WM_KEYUP, vk, 0xC0000001)
            time.sleep(0.2)
            state[VK_CONTROL] &= 0x7F
            user32.SetKeyboardState(state)
        finally:
            user32.AttachThreadInput(mine, theirs, False)
        return at

    def act(self, name, kind, text, test, seconds=10.0, shot=None):
        """Clicks the item, waits for the result, records the step and its latency."""
        d = self.dump()
        item = d.find(kind, text) if d else None
        if item is None:
            self.step(name, False, f"no {kind} '{text}' on screen")
            return None
        at = self.click(item)
        result = self.wait(test, seconds, since=at)
        if result is None:
            self.step(name, False, f"no result within {seconds:.0f} s")
            return None
        latency = result.tick - at
        self.latencies.append((name, latency))
        self.step(name, True, f"{latency} ms", self.shot(shot) if shot else None)
        return result

    def park_mouse(self):
        # Off the window, so hover doesn't keep it drawing.
        user32.SetCursorPos(5, 5)
        post(self.hwnd, WM_MOUSEMOVE, 0, 0xFFFF << 16 | 0xFFFF)

    def start_fake_anticheat(self):
        folder = os.path.join(self.out, "fake-faceit")
        os.makedirs(folder, exist_ok=True)
        exe = os.path.join(folder, "faceit.exe")
        if not os.path.exists(exe):
            shutil.copy(os.path.join(os.environ["SystemRoot"], "System32", "PING.EXE"), exe)
        self.fake = subprocess.Popen([exe, "-n", "900", "127.0.0.1"], creationflags=CREATE_NO_WINDOW,
                                     stdout=subprocess.DEVNULL)

    def stop_fake_anticheat(self):
        if self.fake is not None:
            self.fake.kill()
            self.fake.wait()
            self.fake = None

    def cs2_pid(self, seconds):
        deadline = time.time() + seconds
        while time.time() < deadline:
            pids = processes("cs2.exe")
            if pids:
                return pids[0]
            time.sleep(0.2)
        return None

    # --- the run ---

    def run(self):
        a = self.args
        saved_clipboard = clipboard_text()
        try:
            self.scenario(a)
        finally:
            self.stop_fake_anticheat()
            set_clipboard_text(saved_clipboard)
        self.report()
        return 0 if all(ok for _, ok, _, _ in self.steps) else 1

    def scenario(self, a):
        # Start, empty data folder.
        if os.path.exists(self.dump_path):
            os.remove(self.dump_path)
        started = now()
        self.process = subprocess.Popen([a.window])
        d = self.wait(lambda d: d.phase == "ready" and d.find("drop"), 15)
        self.hwnd = user32.FindWindowW(WINDOW_CLASS, None)
        if d is None or not self.hwnd:
            self.step("starts", False, "no ready screen in 15 s")
            return
        rect = wintypes.RECT()
        user32.GetWindowRect(self.hwnd, ctypes.byref(rect))
        user32.SetWindowPos(self.hwnd, HWND_TOPMOST, 1910 - (rect.right - rect.left), 60, 0, 0, SWP_NOSIZE)
        handle = kernel32.OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, False, self.process.pid)
        checks = d.find("checks")
        self.step("starts on the ready screen", True, f"{d.tick - started} ms to the first frame",
                  self.shot("01-ready-empty"))
        self.step("footer: quiet while Steam runs and CS2 is closed", checks is None,
                  checks["text"] if checks else "nothing shown")
        self.park_mouse()
        time.sleep(2)  # the redraw after the mouse moved
        cpu0 = cpu_ms(handle)
        time.sleep(5)
        idle = cpu_ms(handle) - cpu0
        self.step("idle: under 2% CPU", idle < 100, f"{idle:.0f} ms CPU in 5 s")

        # Camera: a player, typed in.
        self.act("follow menu opens", "link", "you", lambda d: d.find("item", "a player"), shot="02-follow-menu")
        self.act("pick 'a player'", "item", "a player", lambda d: d.find("input"))
        d = self.dump()
        self.click(d.find("input"))
        at = now()
        self.type_text(a.player)
        d = self.wait(lambda d: d.find("input", a.player), 5)
        self.park_mouse()
        ini = os.path.join(os.environ["LOCALAPPDATA"], "cs-demo-ui", "window.ini")
        saved = open(ini, encoding="utf-8").read().strip() if os.path.exists(ini) else ""
        self.step("type a SteamID64", d is not None and saved == f"player = {a.player}",
                  f"saved '{saved}'", self.shot("03-follow-player"))
        self.latencies.append(("typing (17 keys)", (d.tick - at) if d else -1))

        # Open demo with Ctrl+O, while a stand-in faceit.exe blocks: the window waits.
        self.start_fake_anticheat()
        self.keep_in_front()
        self.ctrl_key(ord("O"))
        dialog = None
        deadline = time.time() + 10
        while time.time() < deadline and dialog is None:
            dialog = next((w for w, c in visible_windows(self.process.pid) if c == "#32770"), None)
            time.sleep(0.1)
        self.step("Ctrl+O opens the file dialog", dialog is not None, "", self.shot("04-open-dialog", dialog)
                  if dialog else None)
        if dialog is None:
            return
        time.sleep(1.0)
        name_box = dialog_edit(dialog)
        path = ctypes.create_unicode_buffer(a.demo)
        user32.SendMessageW(name_box, WM_SETTEXT, 0, ctypes.addressof(path))
        time.sleep(0.3)
        at = now()
        post(user32.GetDlgItem(dialog, 1), BM_CLICK)
        # The demo is read first: the score and the bad shots in duels, with CS2 not started.
        d = self.wait(lambda d: d.phase == "done" and d.find("link", "Watch in CS2"), 120, since=at)
        shots = [i for i in d.items if i["kind"] == "shot"] if d else []
        self.step("results before CS2: the score and the bad shots in duels",
                  d is not None and d.find("score") is not None and d.find("label", "BAD SHOTS IN DUELS") is not None
                  and not processes("cs2.exe"),
                  f"{d.tick - at} ms, {len(shots)} shots, first: {shots[0]['text'] if shots else 'none'}" if d
                  else "no results in 120 s", self.shot("05-results") if d else None)
        if d is None:
            return
        self.latencies.append(("Open in dialog -> results", d.tick - at))
        d = self.act("Watch in CS2 waits while FACEIT runs, with the fix", "link", "Watch in CS2",
                     lambda d: d.phase == "busy" and d.find("row-busy", "FACEIT is running"), 15, shot="05-waiting")
        if d is None:
            return
        self.act("Cancel stops before CS2", "link", "Cancel",
                 lambda d: d.phase == "done" and d.find("row", "Stopped"), shot="06-stopped")
        self.act("Watch another: recent list", "link", "Watch another",
                 lambda d: d.phase == "ready" and d.find("recent", os.path.basename(a.demo)), shot="07-recent")
        d = self.dump()
        item = d.find("recent", os.path.basename(a.demo)) if d else None
        self.step("recent row names the map", item is not None and "Mirage" in item["text"],
                  item["text"] if item else "")

        # Recent row, then a shot row while blocked, then the block goes: it carries on by itself.
        self.act("recent row shows the results again", "recent", os.path.basename(a.demo),
                 lambda d: d.phase == "done" and d.find("link", "Watch in CS2"), 60)
        d = self.act("a shot row starts CS2 on that shot", "shot", None,
                     lambda d: d.phase == "busy" and d.find("row-busy", "FACEIT is running"), 15)
        if d is None:
            return
        time.sleep(1.5)
        gone = now()
        self.stop_fake_anticheat()
        d = self.wait(lambda d: d.find("row", "Starting CS2") or d.find("row", "CS2 is loading the demo"), 20, since=gone)
        self.step("carries on once FACEIT closes", d is not None, f"{d.tick - gone} ms" if d else "still waiting")
        if d is None:
            return
        self.latencies.append(("FACEIT closed -> carries on", d.tick - gone))
        cs2 = self.cs2_pid(60)
        self.step("CS2 starts", cs2 is not None)
        if cs2 is None:
            return
        cs2_handle = kernel32.OpenProcess(SYNCHRONIZE, False, cs2)
        launchers = processes("hud-launcher.exe")
        shown = [c for pid in launchers for _, c in visible_windows(pid)]
        self.step("no console window", launchers != [] and not shown, f"launcher windows: {shown}")
        d = self.wait(lambda d: d.find("row-done", "HUD running in CS2"), 120)
        self.keep_in_front()
        time.sleep(0.5)
        self.step("HUD running row", d is not None, "", self.shot("08-watching") if d else None)
        self.park_mouse()
        cpu0 = cpu_ms(handle)
        time.sleep(10)
        self.step("while watching: near-idle", cpu_ms(handle) - cpu0 < 200,
                  f"{cpu_ms(handle) - cpu0:.0f} ms CPU in 10 s, {private_mb(handle):.0f} MB private")

        # A second demo given while busy: the second start hands it over and exits.
        at = time.time()
        second = subprocess.run([a.window, a.demo2], timeout=15)
        handoff = (time.time() - at) * 1000
        d = self.wait(lambda d: d.find("text", "waits in Recent"), 5)
        self.keep_in_front()
        self.step("a second demo waits in Recent", d is not None and second.returncode == 0,
                  f"second start exited in {handoff:.0f} ms", self.shot("09-one-at-a-time") if d else None)

        # A shot row while CS2 runs: the launcher hands the plugin the jump.
        d = self.dump()
        rows = [i for i in d.items if i["kind"] == "shot"] if d else []
        if rows:
            self.click(rows[0])
            time.sleep(1.0)
            self.keep_in_front()
        self.step("shot rows listed while CS2 runs", bool(rows), f"{len(rows)} rows")

        # Details and Copy log.
        self.act("Details shows the log", "link", "Details", lambda d: d.find("log", "CS2 is running"),
                 shot="10-details")
        d = self.dump()
        self.step("a shot row while CS2 runs asks for the jump",
                  d is not None and d.find("log", "Jumping to the shot at tick") is not None)
        self.act("Copy log", "link", "Copy log", lambda d: True)
        time.sleep(0.3)
        copied = clipboard_text() or ""
        self.step("log on the clipboard", "CS2 is running" in copied, f"{len(copied.splitlines())} lines")
        self.act("Hide details", "link", "Hide details", lambda d: d.find("row-done", "HUD running in CS2"))

        # Closing the window mid-session only minimizes it.
        user32.PostMessageW(self.hwnd, WM_SYSCOMMAND, SC_CLOSE, 0)
        time.sleep(1)
        iconic = bool(user32.IsIconic(self.hwnd))
        self.step("close mid-session minimizes", iconic and self.process.poll() is None)
        user32.ShowWindow(self.hwnd, SW_RESTORE)
        d = self.wait(lambda d: d.find("row-done", "HUD running in CS2") and not d.find("row", "Reading the whole demo")
                      and not d.find("row-warning"), 60)
        self.step("whole demo read: its row goes", d is not None)

        # Close CS2: the window cleans up and sums up.
        cs2_window = drive.game_window(cs2)
        user32.PostMessageW(cs2_window, WM_CLOSE, 0, 0)
        kernel32.WaitForSingleObject(cs2_handle, 60000)
        exited = now()
        d = self.wait(lambda d: d.phase == "done", 60)
        self.keep_in_front()
        time.sleep(0.5)
        clean = d.find("row-done", "CS2 is back to normal.") if d else None
        summary = d.find("text", "first shots") if d else None
        self.step("done: clean", clean is not None, f"{d.tick - exited} ms after CS2 exited" if d else "",
                  self.shot("11-done") if d else None)
        self.step("done: the followed player's first shots", summary is not None, summary["text"] if summary else "")
        if d:
            self.latencies.append(("CS2 exited -> done", d.tick - exited))
        self.act("Watch another: both demos in Recent", "link", "Watch another",
                 lambda d: d.phase == "ready" and d.find("recent", os.path.basename(a.demo2)), shot="12-ready-recent")

        # A real drag and drop (OLE, as from Explorer), while blocked again, then cancel.
        drop = self.dump().find("drop")
        self.keep_in_front()
        if self.is_covered(drop):
            self.step("drag and drop shows the results", False, "not run: another window covers this one on screen")
        else:
            self.drag_and_drop(a, self.point(drop))

        # The ... menu: clean-up and About.
        self.act("menu opens", "menu", "", lambda d: d.find("item", "About"), shot="14-menu")
        self.act("Remove the HUD from CS2", "item", "Remove the HUD from CS2",
                 lambda d: d.phase == "done" and d.find("row-done", "CS2 is back to normal."), 30, shot="15-cleanup")
        self.act("Watch another", "link", "Watch another", lambda d: d.phase == "ready")
        self.act("menu opens", "menu", "", lambda d: d.find("item", "About"))
        self.act("About shows the hashes", "item", "About", lambda d: d.find("text", "SHA-256"), shot="16-about")
        self.act("About closes", "link", "Close", lambda d: d.find("drop"))

        # Closing on the ready screen quits.
        self.park_mouse()
        user32.PostMessageW(self.hwnd, WM_SYSCOMMAND, SC_CLOSE, 0)
        try:
            self.process.wait(5)
            self.step("close when idle quits", True)
        except subprocess.TimeoutExpired:
            self.step("close when idle quits", False, "still running")

    def drag_and_drop(self, a, target):
        self.start_fake_anticheat()
        source_script = os.path.join(self.out, "drag-source.ps1")
        with open(source_script, "w", encoding="utf-8", newline="\n") as f:
            f.write(DRAG_SOURCE)
        at = now()
        source = subprocess.Popen(["powershell", "-NoProfile", "-STA", "-ExecutionPolicy", "Bypass", "-File",
                                   source_script, "-Path", a.demo, "-X", str(target.x), "-Y", str(target.y)])
        d = self.wait(lambda d: d.phase == "done" and d.find("title", os.path.basename(a.demo))
                      and d.find("link", "Watch in CS2"), 30, since=at)
        self.step("drag and drop shows the results", d is not None, "" if d else "nothing happened",
                  self.shot("13-dropped") if d else None)
        source.wait(10)
        self.act("Watch in CS2 waits again", "link", "Watch in CS2",
                 lambda d: d.phase == "busy" and d.find("row-busy", "FACEIT is running"), 15)
        self.act("Cancel", "link", "Cancel", lambda d: d.phase == "done")
        self.stop_fake_anticheat()
        self.act("Watch another", "link", "Watch another", lambda d: d.phase == "ready")

    def report(self):
        lines = ["# cs-demo-ui.exe end-to-end check", "", "| Step | Result | Detail | Screenshot |", "|---|---|---|---|"]
        for name, ok, detail, shot in self.steps:
            lines.append(f"| {name} | {'PASS' if ok else 'FAIL'} | {detail} | {f'![]({shot})' if shot else ''} |")
        clicks = [ms for name, ms in self.latencies if ms >= 0 and "->" not in name and "typing" not in name]
        lines += ["", "## Response times", "", "From the input to the first frame that shows its result "
                  "(GetTickCount64, in steps of about 16 ms).", "",
                  "| Step | ms |", "|---|---|"]
        lines += [f"| {name} | {ms} |" for name, ms in self.latencies]
        if clicks:
            lines += ["", f"Clicks: median {statistics.median(clicks):.0f} ms, slowest {max(clicks)} ms "
                      f"({len(clicks)} clicks)."]
        passed = sum(ok for _, ok, _, _ in self.steps)
        lines += ["", f"{passed} of {len(self.steps)} passed."]
        with open(os.path.join(self.out, "report.md"), "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(lines) + "\n")
        print(f"{passed} of {len(self.steps)} passed")


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser()
    parser.add_argument("--window", required=True)
    parser.add_argument("--demo", required=True)
    parser.add_argument("--demo2", required=True)
    parser.add_argument("--player", required=True)
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)
    sys.exit(Check(args).run())


if __name__ == "__main__":
    main()
