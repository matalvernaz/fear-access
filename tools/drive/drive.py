"""Drives F.E.A.R. on the game PC to test the mod without anyone at the keyboard.

There are two ways to run the game, and every start must say which:

--hidden    The game runs on a desktop nobody sees (tools/drive/unseen.py). No window comes up,
            the mod speaks into its log only, the game's sound is off, and no real key is ever
            sent, so the person at the computer isn't disturbed. A guard runs beside the game
            and ends it at once if it plays sound, changes the display mode or shows a window.
            It is never the installed game that runs hidden, but a copy of it with a newer
            DirectX wrapper, the only kind whose Direct3D works on such a desktop
            (tools/drive/hidden_game.py makes the copy and says why). While a hidden run is on,
            every command here works on the copy; afterwards "--game hidden" names it.
--in-front  The game takes the screen, real keys are sent to it, and the screen reader says the
            mod's lines aloud. Only when whoever uses the computer has said it is free.

    python -I tools/drive/drive.py state
    python -I tools/drive/drive.py start --hidden
    python -I tools/drive/drive.py boot --hidden     start unseen and load the test profile's quick save
    python -I tools/drive/drive.py keys down enter   in a hidden run: posted to the game, never real keys
    python -I tools/drive/drive.py menu --stay Options Accessibility "Steady aim"
                                                     go down a menu to each item by what the mod says
    python -I tools/drive/drive.py windows           the windows of a hidden run
    python -I tools/drive/drive.py close
    python -I tools/drive/drive.py --game hidden wait "screen opened" --from-start

Keys in a hidden run (keys, goto, boot) are never real ones. Each press is the pair of messages a
keyboard would cause, posted to the game's own window on its desktop, which is how its menus and
the mod's own keys take them; and a hold in the mod's test keyboard (src/plugin/hidden.c), which
the game's actions are read from in such a run: walking, Fire, everything in its Controls list.
The real keyboard and mouse never reach a hidden game.

In front, it brings the game to the front, presses keys as real input events, and prints what
the mod wrote to its log in answer, so a test reads as: key, then what was said.

    python -I tools/drive/drive.py start --in-front
    python -I tools/drive/drive.py focus
    python -I tools/drive/drive.py keys down down enter
    python -I tools/drive/drive.py keys w@1500 semi --all
    python -I tools/drive/drive.py wait "screen opened: CScreenMain" --timeout 90
    python -I tools/drive/drive.py shot C:/some/folder/picture.png
    python -I tools/drive/drive.py close

With the mod's test channel on (dev on, before the game starts; src/plugin/dev.c):

    python -I tools/drive/drive.py dev on
    python -I tools/drive/drive.py boot --in-front   start, skip the logos, load the quick save
    python -I tools/drive/drive.py where             the player's place, view and what it's on
    python -I tools/drive/drive.py face 90 0         turn the view (degrees: yaw, then pitch down)
    python -I tools/drive/drive.py goto 1245 -1100   walk to a point (x and z, centimetres)
    python -I tools/drive/drive.py ask "ray 0 0 0 100 0 0"   any request of dev.c's

The computer may be somebody's, in use, with a screen reader running, so the rules are strict:
- While a hidden run is on, no real key is sent and no window is brought to the front, whatever
  the command.
- No key is ever sent to get the game in front. If Windows refuses the switch, nothing is sent.
- Before every key the game must be the window in front, or the run stops.
- If a real keyboard or mouse was used in the last few seconds, the run stops: someone is at
  the PC. tools/drive/input_watch.ps1, run alongside, tells real input from this tool's own.
- A held key is always let go, and a key some stopped run left down is let go first.

Key names: letters and digits, f1 to f12, up down left right, enter esc space tab backspace,
pageup pagedown home end insert delete, semi quote comma period slash bslash lbr rbr minus
equals grave, lshift rshift lctrl rctrl lalt ralt. "name@1500" holds the key 1500 ms;
"name~1500" holds it as a keyboard does, with the key's repeats.
"a+b" holds a while b is pressed. "wait:800" just waits. "text:Hello" types the letters.
"""

import argparse
import contextlib
import ctypes
import io
import os
import re
import subprocess
import sys
import tempfile
import time
from ctypes import wintypes

# Run with "python -I", which leaves this file's folder off the module path.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hidden_game
import unseen

DEFAULT_GAME = r"C:\GOG Games\F.E.A.R. Platinum Collection"
PROCESS_NAME = "FEAR.exe"

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

VK = {
    "enter": 0x0D, "esc": 0x1B, "space": 0x20, "tab": 0x09, "backspace": 0x08,
    "pageup": 0x21, "pagedown": 0x22, "end": 0x23, "home": 0x24,
    "left": 0x25, "up": 0x26, "right": 0x27, "down": 0x28, "insert": 0x2D, "delete": 0x2E,
    "semi": 0xBA, "equals": 0xBB, "comma": 0xBC, "minus": 0xBD, "period": 0xBE, "slash": 0xBF,
    "grave": 0xC0, "lbr": 0xDB, "bslash": 0xDC, "rbr": 0xDD, "quote": 0xDE,
    "lshift": 0xA0, "rshift": 0xA1, "lctrl": 0xA2, "rctrl": 0xA3, "lalt": 0xA4, "ralt": 0xA5,
}
for _n in range(1, 13):
    VK["f%d" % _n] = 0x6F + _n
# Keys that carry the "extended" flag on a real keyboard. Without it the arrows would arrive
# as the number pad's.
EXTENDED = {"pageup", "pagedown", "end", "home", "left", "up", "right", "down", "insert",
            "delete", "rctrl", "ralt"}

# Log lines that come many times a second; counted instead of printed unless --all.
NOISE = re.compile(r"\] (walls: |audio: played |audio: moved |scan: list |scan: dropped |  \d+\. |  ray |dev: t=)")


class KEYBDINPUT(ctypes.Structure):
    _fields_ = [("wVk", wintypes.WORD), ("wScan", wintypes.WORD), ("dwFlags", wintypes.DWORD),
                ("time", wintypes.DWORD), ("dwExtraInfo", ctypes.c_size_t)]


class MOUSEINPUT(ctypes.Structure):
    _fields_ = [("dx", wintypes.LONG), ("dy", wintypes.LONG), ("mouseData", wintypes.DWORD),
                ("dwFlags", wintypes.DWORD), ("time", wintypes.DWORD),
                ("dwExtraInfo", ctypes.c_size_t)]


class _INPUTUNION(ctypes.Union):
    _fields_ = [("ki", KEYBDINPUT), ("mi", MOUSEINPUT)]


class INPUT(ctypes.Structure):
    _fields_ = [("type", wintypes.DWORD), ("u", _INPUTUNION)]


class LASTINPUTINFO(ctypes.Structure):
    _fields_ = [("cbSize", wintypes.UINT), ("dwTime", wintypes.DWORD)]


class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wintypes.DWORD), ("cntUsage", wintypes.DWORD),
                ("th32ProcessID", wintypes.DWORD), ("th32DefaultHeapID", ctypes.c_size_t),
                ("th32ModuleID", wintypes.DWORD), ("cntThreads", wintypes.DWORD),
                ("th32ParentProcessID", wintypes.DWORD), ("pcPriClassBase", wintypes.LONG),
                ("dwFlags", wintypes.DWORD), ("szExeFile", wintypes.WCHAR * 260)]


user32.SendInput.argtypes = [wintypes.UINT, ctypes.POINTER(INPUT), ctypes.c_int]
user32.SendInput.restype = wintypes.UINT
user32.GetForegroundWindow.restype = wintypes.HWND
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user32.GetWindowThreadProcessId.restype = wintypes.DWORD
user32.MapVirtualKeyW.argtypes = [wintypes.UINT, wintypes.UINT]
user32.MapVirtualKeyW.restype = wintypes.UINT
user32.GetAsyncKeyState.argtypes = [ctypes.c_int]
user32.GetAsyncKeyState.restype = ctypes.c_short
user32.IsWindowVisible.argtypes = [wintypes.HWND]
user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.SetForegroundWindow.argtypes = [wintypes.HWND]
user32.BringWindowToTop.argtypes = [wintypes.HWND]
user32.ShowWindow.argtypes = [wintypes.HWND, ctypes.c_int]
user32.IsIconic.argtypes = [wintypes.HWND]
user32.SwitchToThisWindow.argtypes = [wintypes.HWND, wintypes.BOOL]
user32.SetFocus.argtypes = [wintypes.HWND]
user32.SetFocus.restype = wintypes.HWND
user32.AttachThreadInput.argtypes = [wintypes.DWORD, wintypes.DWORD, wintypes.BOOL]
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.GetWindowRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
user32.GetClientRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
user32.ClientToScreen.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.POINT)]
kernel32.GetTickCount.restype = wintypes.DWORD
kernel32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
kernel32.Process32FirstW.argtypes = [wintypes.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]
kernel32.Process32NextW.argtypes = [wintypes.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]

# A hidden run's notes: which game it is and on which desktop, and what its guard wrote.
HIDDEN_FOLDER = os.path.join(tempfile.gettempdir(), "fear_access_hidden")
RUN_FILE = os.path.join(HIDDEN_FOLDER, "run.txt")
HIDDEN_VARIABLE = "FEAR_ACCESS_HIDDEN_RUN"   # src/plugin/hidden.c reads it in the game
SPEECH_HELPER = "fear_access_speech.exe"     # what reaches the screen reader; never runs in a hidden run
PLAIN_SETTINGS = ".before-hidden-runs"       # the test copy's settings.cfg as an in-front run wants it
HIDDEN_SIZE = "640x480"                      # a hidden game's window: nobody looks at it, and small is little work
FPS_VARIABLE = "FEAR_ACCESS_HIDDEN_FPS"      # src/plugin/hidden.c holds a hidden game to this many frames a second

WATCH_FILE = os.path.join(tempfile.gettempdir(), "fear_access_physical_input.txt")
SENT_FILE = os.path.join(tempfile.gettempdir(), "fear_access_keys_sent.txt")
HELD_FILE = os.path.join(tempfile.gettempdir(), "fear_access_keys_held.txt")


class Stop(Exception):
    """The run must end here; the message says why."""


def game_pid():
    snapshot = kernel32.CreateToolhelp32Snapshot(2, 0)
    entry = PROCESSENTRY32W()
    entry.dwSize = ctypes.sizeof(PROCESSENTRY32W)
    found = 0
    try:
        more = kernel32.Process32FirstW(snapshot, ctypes.byref(entry))
        while more:
            if entry.szExeFile.lower() == PROCESS_NAME.lower():
                found = entry.th32ProcessID
                break
            more = kernel32.Process32NextW(snapshot, ctypes.byref(entry))
    finally:
        kernel32.CloseHandle(snapshot)
    return found


def game_window(pid):
    """The game's visible top-level window, or 0."""
    windows = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def each(hwnd, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            windows.append(hwnd)
        return True

    user32.EnumWindows(each, 0)
    # The DirectX wrapper GOG ships opens a window of its own in the game's process
    # ("D3DProxyWindow"); the game's is the one named F.E.A.R.
    for hwnd in windows:
        if window_title(hwnd) == "F.E.A.R.":
            return hwnd
    return windows[0] if windows else 0


def window_title(hwnd):
    text = ctypes.create_unicode_buffer(256)
    user32.GetWindowTextW(hwnd, text, 256)
    return text.value


def front_window_text():
    hwnd = user32.GetForegroundWindow()
    if not hwnd:
        return "no window"
    return "\"%s\"" % window_title(hwnd)


def tick():
    return kernel32.GetTickCount()


def someone_at_the_pc(idle_seconds):
    """True when a real keyboard or mouse was used in the last idle_seconds."""
    now = tick()
    try:
        with open(WATCH_FILE) as f:
            written, physical = (int(x) for x in f.read().split()[:2])
        if 0 <= now - written < 3000:
            idle = now - physical
            return 0 <= idle < idle_seconds * 1000
    except (OSError, ValueError):
        pass
    # Without the watcher, any input after this tool's last key counts.
    info = LASTINPUTINFO()
    info.cbSize = ctypes.sizeof(LASTINPUTINFO)
    user32.GetLastInputInfo(ctypes.byref(info))
    try:
        with open(SENT_FILE) as f:
            sent = int(f.read().strip())
    except (OSError, ValueError):
        sent = 0
    idle = now - info.dwTime
    return info.dwTime > sent + 300 and 0 <= idle < idle_seconds * 1000


def watcher_running():
    try:
        with open(WATCH_FILE) as f:
            written = int(f.read().split()[0])
        return 0 <= tick() - written < 3000
    except (OSError, ValueError, IndexError):
        return False


def hidden_run():
    """(pid, desktop name) of the hidden run that is on, or None. The run's note names the
    process it began with; the game may have started itself again since, under another pid."""
    pid = game_pid()
    if not pid:
        return None
    try:
        with open(RUN_FILE) as f:
            first, name = f.readline().split()[:2]
        if pid in unseen.family(int(first), PROCESS_NAME):
            return pid, name
    except (OSError, ValueError):
        pass
    # No note of it (a cleaned temporary folder): look for the game on this tool's desktops.
    for name in unseen.desktop_names():
        if name.startswith(unseen.PREFIX):
            try:
                if unseen.desktop_windows(name, pid):
                    return pid, name
            except unseen.Problem:
                pass
    return None


def hidden_run_game():
    """The folder of the game a hidden run plays in: the copy made for hidden runs. The run's
    note names it on its second line."""
    try:
        with open(RUN_FILE) as f:
            f.readline()
            folder = f.readline().strip()
        if folder and os.path.isfile(os.path.join(folder, "FEAR.exe")):
            return folder
    except OSError:
        pass
    return hidden_game.folder()


def never_in_a_hidden_run(what):
    """Real keys and window switching land on the desktop of the person at the computer, so
    while a hidden run is on they are refused outright, whoever asks."""
    if hidden_run():
        raise Stop("A hidden test run is on, so %s is refused: it would land on the real desktop, "
                   "not in the game." % what)


# Keys in a hidden run.
WM_KEYDOWN, WM_KEYUP, WM_CHAR = 0x0100, 0x0101, 0x0102
HIDDEN_HELD_FILE = os.path.join(tempfile.gettempdir(), "fear_access_hidden_keys_held.txt")
# Shift and Control reach a window as one key each, whichever side was pressed; the scan code tells the side.
SIDED = {0xA0: 0x10, 0xA1: 0x10, 0xA2: 0x11, 0xA3: 0x11}


class HiddenKey:
    """One key as a keyboard would send it to a window: the virtual key, and in the message's other
    number the scan code and whether the key is an "extended" one. The scan code, with the extended
    flag as its top bit, is also the key's number in DirectInput, by which the engine's keyboard and
    so the mod's test keyboard know it (0x11 is W, 0xC8 the Up arrow, 0x36 the right Shift)."""

    def __init__(self, name):
        code = key_code(name)
        if code in (0xA4, 0xA5):
            raise Stop("Alt isn't built for hidden runs: a window is sent other messages for it. Nothing more was sent.")
        mapped = user32.MapVirtualKeyW(code, 4)
        if not mapped & 0xFF:
            raise Stop("Windows knows no scan code for the key %s. Nothing more was sent." % name)
        self.name = name
        self.scan = mapped & 0xFF
        self.extended = name in EXTENDED or (mapped & 0xFF00) in (0xE000, 0xE100)
        self.virtual_key = SIDED.get(code, code)
        self.down = 1 | (self.scan << 16) | ((1 if self.extended else 0) << 24)
        self.repeat = self.down | 0x40000000
        self.up = self.down | 0xC0000000
        self.direct_input = self.scan | (0x80 if self.extended else 0)


def hidden_ask(args, request, wait=0.6):
    """Hands the mod's test channel one request in a hidden run. True once the mod has taken it. False
    if it didn't within the wait, as while a level loads and no frame of the mod's runs; the request
    is then taken back."""
    path = dev_file(args, "fear_access_dev_request.txt")
    until = time.monotonic() + wait
    while os.path.exists(path) and time.monotonic() < until:
        time.sleep(0.005)
    temporary = path + ".tmp"
    with open(temporary, "w") as f:
        f.write(request + "\n")
    os.replace(temporary, path)
    until = time.monotonic() + wait
    while time.monotonic() < until:
        if not os.path.exists(path):
            return True
        time.sleep(0.005)
    with contextlib.suppress(OSError):
        os.remove(path)
    return False


def hidden_release_stuck(args, hidden):
    """Lets go of keys that a stopped run left down in a hidden game."""
    try:
        with open(HIDDEN_HELD_FILE) as f:
            left = [[int(x) for x in part.split(",")] for part in f.read().split()]
    except (OSError, ValueError):
        return
    window = hidden_window(*hidden)
    for virtual_key, up in left:
        if window:
            unseen.post(hidden[1], window.hwnd, WM_KEYUP, virtual_key, up)
        print("Let go of a key an earlier run left down in the hidden game (virtual key 0x%02X)." % virtual_key)
    hidden_ask(args, "release")
    with contextlib.suppress(OSError):
        os.remove(HIDDEN_HELD_FILE)


def hidden_press(args, hidden, keys, hold_ms, repeats=False):
    """Presses keys together in a hidden game for hold_ms and lets them go again, whatever happens
    in between. Returns notes for the report, if anything was off."""
    pid, name = hidden
    window = hidden_window(pid, name)
    if not window:
        raise Stop("The hidden game has no window to post a key to. Nothing more was sent.")
    notes = []
    with contextlib.suppress(OSError):
        with open(HIDDEN_HELD_FILE, "w") as f:
            f.write(" ".join("%d,%d" % (key.virtual_key, key.up) for key in keys))
    posted = []
    clean = False
    try:
        for key in keys:
            # The device's state first, as a keyboard's is by the time its message is read. The mod lets go
            # by itself a second after the hold should have ended, whatever becomes of this tool.
            if not hidden_ask(args, "hold %d %d" % (key.direct_input, hold_ms + 1000)):
                notes.append("the mod's test keyboard didn't take %s (no frame of the mod's ran just then), so it "
                             "went as a key message only" % key.name)
            if not unseen.post(name, window.hwnd, WM_KEYDOWN, key.virtual_key, key.down):
                raise Stop("Windows didn't take the key message for %s. Nothing more was sent." % key.name)
            posted.append(key)
        began = time.monotonic()
        until = began + hold_ms / 1000.0
        again = began + 0.25
        while time.monotonic() < until:
            if repeats and time.monotonic() >= again:
                again += 0.033
                for key in keys:
                    unseen.post(name, window.hwnd, WM_KEYDOWN, key.virtual_key, key.repeat)
            time.sleep(0.005)
        clean = True
    finally:
        for key in reversed(posted):
            hidden_ask(args, "hold %d 0" % key.direct_input, wait=0.3)
            unseen.post(name, window.hwnd, WM_KEYUP, key.virtual_key, key.up)
        if not clean:
            hidden_ask(args, "release", wait=0.3)
        with contextlib.suppress(OSError):
            os.remove(HIDDEN_HELD_FILE)
    return notes


def run_keys_hidden(args, hidden):
    """The keys command in a hidden run: the same steps, as posted messages and holds in the mod's
    test keyboard. Nobody's desktop is touched, so nothing is asked about who is in front or at
    the keyboard."""
    log = Log(args.game)
    hidden_release_stuck(args, hidden)
    for step in args.keys:
        if step.startswith("wait:"):
            time.sleep(int(step[5:]) / 1000.0)
            show(log.new_entries(), args.all, args.width)
            continue
        if not game_pid():
            raise Stop("STOPPED before %s: F.E.A.R. is no longer running." % step)
        notes = []
        if step.startswith("text:"):
            window = hidden_window(*hidden)
            if not window:
                raise Stop("The hidden game has no window to post text to.")
            for letter in step[5:]:
                unseen.post(hidden[1], window.hwnd, WM_CHAR, ord(letter), 1)
                time.sleep(0.08)
        else:
            name, hold_ms, repeats = step, args.hold, False
            if "@" in step:
                name, ms = step.rsplit("@", 1)
                hold_ms = int(ms)
            elif "~" in step:
                name, ms = step.rsplit("~", 1)
                hold_ms = int(ms)
                repeats = True
            if hold_ms > 25000:
                raise Stop("A key is held 25 seconds at most in a hidden run (%s asks for more)." % step)
            notes = hidden_press(args, hidden, [HiddenKey(part) for part in name.split("+")], hold_ms, repeats)
        time.sleep(args.delay / 1000.0)
        print("> " + step)
        for note in notes:
            print("  (" + note + ")")
        show(log.new_entries(), args.all, args.width)


def send_key(vk, extended, up):
    never_in_a_hidden_run("sending a real key")
    scan = user32.MapVirtualKeyW(vk, 4)   # with the left or right hand side told apart
    event = INPUT()
    event.type = 1
    event.u.ki.wVk = vk
    event.u.ki.wScan = scan & 0xFF
    event.u.ki.dwFlags = (1 if (extended or (scan & 0xFF00) == 0xE000) else 0) | (2 if up else 0)
    if user32.SendInput(1, ctypes.byref(event), ctypes.sizeof(INPUT)) != 1:
        raise Stop("Windows rejected the key input.")


def note_sent():
    try:
        with open(SENT_FILE, "w") as f:
            f.write(str(tick()))
    except OSError:
        pass


def release_stuck():
    """Lets go of any key an earlier, stopped run noted as held."""
    try:
        with open(HELD_FILE) as f:
            held = [int(x) for x in f.read().split()]
    except (OSError, ValueError):
        return
    for vk in held:
        if user32.GetAsyncKeyState(vk) & 0x8000:
            send_key(vk, False, True)
            print("Released a key an earlier run left down (virtual key 0x%02X)." % vk)
    try:
        os.remove(HELD_FILE)
    except OSError:
        pass


def key_code(name):
    if len(name) == 1 and name.isalnum():
        return ord(name.upper())
    if name in VK:
        return VK[name]
    raise Stop("Unknown key name: %s. Nothing more was sent." % name)


def nudge_focus(hwnd):
    """Clears and sets the window's keyboard focus from inside its own input queue. That fires
    the focus event a screen reader follows; without it NVDA can stay on the last window's page
    and take letters and arrows as its own commands."""
    never_in_a_hidden_run("moving the keyboard focus")
    thread = user32.GetWindowThreadProcessId(hwnd, None)
    me = kernel32.GetCurrentThreadId()
    attached = thread and thread != me and user32.AttachThreadInput(me, thread, True)
    try:
        user32.SetFocus(None)
        time.sleep(0.2)
        user32.SetFocus(hwnd)
    finally:
        if attached:
            user32.AttachThreadInput(me, thread, False)


def focus(idle_seconds):
    never_in_a_hidden_run("bringing a window to the front")
    pid = game_pid()
    hwnd = game_window(pid) if pid else 0
    if not hwnd:
        raise Stop("F.E.A.R. has no window.")
    if user32.GetForegroundWindow() == hwnd:
        nudge_focus(hwnd)
        return "F.E.A.R. is already in front."
    if someone_at_the_pc(idle_seconds):
        raise Stop("Someone is using the PC: not switching to the game.")
    for _ in range(4):
        if user32.IsIconic(hwnd):
            user32.ShowWindow(hwnd, 9)
        front = user32.GetForegroundWindow()
        front_thread = user32.GetWindowThreadProcessId(front, None) if front else 0
        me = kernel32.GetCurrentThreadId()
        attached = front_thread and front_thread != me and user32.AttachThreadInput(me, front_thread, True)
        try:
            user32.BringWindowToTop(hwnd)
            user32.SetForegroundWindow(hwnd)
        finally:
            if attached:
                user32.AttachThreadInput(me, front_thread, False)
        time.sleep(0.3)
        if user32.GetForegroundWindow() == hwnd:
            nudge_focus(hwnd)
            return "F.E.A.R. is in front."
        user32.SwitchToThisWindow(hwnd, True)
        time.sleep(0.5)
        if user32.GetForegroundWindow() == hwnd:
            nudge_focus(hwnd)
            return "F.E.A.R. is in front."
    raise Stop("Windows didn't let the game come to the front; nothing was sent. In front: %s"
               % front_window_text())


class Log:
    """The mod's log, read from where it stood when this run began."""

    def __init__(self, game, from_start=False):
        self.path = os.path.join(game, "scripts", "fear_access.log")
        self.offset = 0
        if not from_start:
            try:
                self.offset = os.path.getsize(self.path)
            except OSError:
                self.offset = 0

    def new_entries(self):
        """New log entries since the last call. An entry is one timestamped line and any
        lines of text that follow it without a timestamp (a spoken text with line breaks)."""
        try:
            size = os.path.getsize(self.path)
            if size < self.offset:
                self.offset = 0    # a new launch began a new log
            with open(self.path, "rb") as f:
                f.seek(self.offset)
                data = f.read()
        except OSError:
            return []
        end = data.rfind(b"\n")
        if end < 0:
            return []
        self.offset += end + 1
        entries = []
        for line in data[:end].decode("utf-8", "replace").splitlines():
            if re.match(r"\[\d\d:\d\d:\d\d\.\d+\] ", line) or not entries:
                entries.append(line)
            else:
                entries[-1] += " / " + line.strip()
        return entries


def show(entries, everything, width):
    skipped = 0
    for entry in entries:
        if not everything and NOISE.search(entry):
            skipped += 1
            continue
        text = re.sub(r"( / )+", " / ", entry)
        if len(text) > width:
            text = text[:width] + " ... (%d characters)" % len(entry)
        print("  " + text)
    if skipped:
        print("  (%d frequent lines not shown; --all shows them)" % skipped)


def run_keys(args):
    hidden = hidden_run()
    if hidden:
        run_keys_hidden(args, hidden)
        return
    pid = game_pid()
    hwnd = game_window(pid) if pid else 0
    if not hwnd:
        raise Stop("F.E.A.R. is not running or has no window; no keys sent.")
    log = Log(args.game)
    first = True
    for step in args.keys:
        repeats = False
        if step.startswith("wait:"):
            time.sleep(int(step[5:]) / 1000.0)
            show(log.new_entries(), args.all, args.width)
            continue
        if user32.GetForegroundWindow() != hwnd:
            raise Stop("STOPPED before %s: the game is not the window in front (%s is)."
                       % (step, front_window_text()))
        if someone_at_the_pc(args.idle):
            raise Stop("STOPPED before %s: someone used the PC in the last %d s."
                       % (step, args.idle))
        if first:
            first = False
            release_stuck()
        if step.startswith("text:"):
            presses = [(ch, args.hold) for ch in step[5:]]
        else:
            name, hold = step, args.hold
            if "@" in step:
                name, ms = step.rsplit("@", 1)
                hold = int(ms)
            elif "~" in step:
                # Held as a real keyboard holds a key: after a quarter second the key-down is
                # sent again about thirty times a second (Windows' fastest settings), which
                # injected input doesn't do by itself.
                name, ms = step.rsplit("~", 1)
                hold = int(ms)
                repeats = True
            presses = [(name, hold)]
        for name, hold in presses:
            parts = name.split("+")
            codes = [(key_code(p), p in EXTENDED) for p in parts]
            lost = False
            try:
                with open(HELD_FILE, "w") as f:
                    f.write(" ".join(str(c) for c, _ in codes))
            except OSError:
                pass
            try:
                for code, ext in codes:
                    send_key(code, ext, False)
                began = time.monotonic()
                until = began + hold / 1000.0
                again = began + 0.25
                while time.monotonic() < until:
                    if user32.GetForegroundWindow() != hwnd:
                        lost = True
                        break
                    if repeats and time.monotonic() >= again:
                        again += 0.033
                        for code, ext in codes:
                            send_key(code, ext, False)
                    time.sleep(0.01)
            finally:
                for code, ext in reversed(codes):
                    send_key(code, ext, True)
                note_sent()
                try:
                    os.remove(HELD_FILE)
                except OSError:
                    pass
            if lost:
                raise Stop("STOPPED: the game lost the front while %s was held (%s is in front); "
                           "the key was let go." % (name, front_window_text()))
            if len(presses) > 1:
                time.sleep(0.08)
        time.sleep(args.delay / 1000.0)
        print("> " + step)
        show(log.new_entries(), args.all, args.width)


def run_wait(args):
    log = Log(args.game, from_start=args.from_start)
    pattern = re.compile(args.pattern)
    until = time.monotonic() + args.timeout
    while time.monotonic() < until:
        entries = log.new_entries()
        for i, entry in enumerate(entries):
            if pattern.search(entry):
                show(entries[:i + 1], args.all, args.width)
                return
        if not args.quiet:
            show(entries, args.all, args.width)
        if not game_pid():
            raise Stop("F.E.A.R. is no longer running.")
        time.sleep(0.2)
    raise Stop("Not seen within %d s: %s" % (args.timeout, args.pattern))


# The player's own profile, saves and tips are never played on. While a test runs, the game's
# documents folder (profiles, saves, settings) stands aside under another name and a copy for tests
# takes its place; the mod's own files in the game's scripts folder that remember things
# (tips said, settings) are swapped the same way.
DOCUMENTS = os.path.join(os.environ.get("PUBLIC", r"C:\Users\Public"), "Documents",
                         "Monolith Productions")
LIVE = os.path.join(DOCUMENTS, "FEAR")
OWN = os.path.join(DOCUMENTS, "FEAR.own-keep")
TESTS = os.path.join(DOCUMENTS, "FEAR.claude-test")
MARKER = "claude-test-folder.txt"
MOD_FILES = ("fear_access_tips.txt", "fear_access_settings.txt")


def test_folder_in_place():
    return os.path.exists(os.path.join(LIVE, MARKER))


def move_mod_files(scripts, save_to, restore_from):
    import shutil
    os.makedirs(save_to, exist_ok=True)
    for name in MOD_FILES:
        live = os.path.join(scripts, name)
        kept = os.path.join(save_to, name)
        if os.path.exists(kept):
            os.remove(kept)
        if os.path.exists(live):
            shutil.move(live, kept)
        other = os.path.join(restore_from, name)
        if os.path.exists(other):
            shutil.copy2(other, live)


def swap_in(args):
    """Puts the test copy of the documents folder in place of the player's own."""
    import shutil
    if game_pid():
        raise Stop("F.E.A.R. is running; close it before swapping folders.")
    if test_folder_in_place():
        print("The test folder is already in place.")
        return
    if os.path.exists(OWN):
        raise Stop("%s exists although the test folder isn't in place. Look before doing anything." % OWN)
    if not os.path.exists(TESTS):
        shutil.copytree(LIVE, TESTS)
        with open(os.path.join(TESTS, MARKER), "w") as f:
            f.write("A copy of the game's documents folder for automated tests of the mod.\n"
                    "The player's own folder is FEAR.own-keep next to this one while a test runs.\n")
        print("Made the test folder as a copy of the player's own.")
    os.rename(LIVE, OWN)
    os.rename(TESTS, LIVE)
    scripts = os.path.join(args.game, "scripts")
    move_mod_files(scripts, os.path.join(OWN, "_mod_files"), os.path.join(LIVE, "_mod_files"))
    print("Test folder in place; the player's own stands aside as FEAR.own-keep.")


def swap_out(args):
    """Puts the player's own documents folder back."""
    if game_pid():
        raise Stop("F.E.A.R. is running; close it before swapping folders.")
    if not test_folder_in_place():
        print("The player's own folder is in place.")
        return
    if not os.path.exists(OWN):
        raise Stop("The test folder is in place but %s is missing. Look before doing anything." % OWN)
    scripts = os.path.join(args.game, "scripts")
    move_mod_files(scripts, os.path.join(LIVE, "_mod_files"), os.path.join(OWN, "_mod_files"))
    os.rename(LIVE, TESTS)
    os.rename(OWN, LIVE)
    kept = os.path.join(LIVE, "_mod_files")
    if os.path.isdir(kept):
        for name in os.listdir(kept):
            os.remove(os.path.join(kept, name))
        os.rmdir(kept)
    print("The player's own folder is back in place.")


def guard_report(name):
    """Where the guard of the run on the named desktop writes. A desktop serves one run, but its name
    comes round again: it holds this tool's process number, and Windows gives those out anew."""
    return os.path.join(HIDDEN_FOLDER, "guard_%s.txt" % name)


def guard_ready_file(name):
    """The file by which the guard of the run on the named desktop says that it watches."""
    return guard_report(name) + ".ready"


def fresh_guard_files(name):
    """Removes what an earlier run on a desktop of the same name left. Its report would be read as
    this run's, and its ready file would let the game go before this run's guard watches. A file
    that can't be removed stops the start: the error goes up, and the game is never let go."""
    for stale in (guard_ready_file(name), guard_report(name)):
        try:
            os.remove(stale)
        except FileNotFoundError:
            pass


def guard_ready(name, pid):
    """Whether the guard of the run whose game is the process pid has said that it watches. The file
    names the process, so one that another run left is never taken for this run's."""
    try:
        with open(guard_ready_file(name)) as f:
            return f.read().strip() == "ready %d" % pid
    except OSError:
        return False


def report_lines(name):
    try:
        with open(guard_report(name), encoding="utf-8") as f:
            return f.read().splitlines()
    except OSError:
        return []


def hidden_settings(args):
    """Puts what a hidden run needs into the test copy's settings.cfg, the file the game's own
    setup tool keeps such switches in (the SDK's SaveSettings lists them): a window instead of
    the whole screen, no movies, and no sound unless the run asks for sound. Never the player's own file."""
    if not test_folder_in_place():
        raise Stop("The test folder isn't in place, and a hidden run's settings are never written "
                   "into the player's own.")
    size = args.size or HIDDEN_SIZE
    if size == "display":
        # The display's own size: if the game took the whole screen after all, no mode would change.
        mode = unseen.display_mode()
        if not mode:
            raise Stop("Windows didn't say what the display mode is.")
        width, height = str(mode[0]), str(mode[1])
    else:
        width, _, height = size.partition("x")
        if not (width.isdigit() and height.isdigit()):
            raise Stop("--size wants a width and a height, like 640x480, or \"display\" for the display's own.")
    wanted = {"Windowed": "1", "DisableMovies": "1", "DisableSound": "0" if args.sound else "1",
              "ScreenWidth": width, "ScreenHeight": height}
    path = os.path.join(LIVE, "settings.cfg")
    try:
        with open(path, "rb") as f:
            lines = f.read().decode("latin-1").splitlines()
    except OSError:
        lines = []
    plain = path + PLAIN_SETTINGS
    if not os.path.exists(plain):
        # The file as an in-front run wants it, kept the first time a hidden run changes it.
        with open(plain, "wb") as f:
            f.write(("\r\n".join(lines) + "\r\n").encode("latin-1"))
    kept = []
    for line in lines:
        match = re.match(r'\s*"([^"]+)"\s+"', line)
        if not (match and match.group(1) in wanted):
            kept.append(line)
    kept.extend('"%s" "%s"' % item for item in wanted.items())
    with open(path, "wb") as f:
        f.write(("\r\n".join(kept) + "\r\n").encode("latin-1"))
    return "%s by %s" % (width, height)


def plain_settings():
    """Before an in-front run on the test copy: takes a hidden run's switches out of its
    settings.cfg again (the game saves "no sound" and "no movies" back by itself, so they would
    stay), by putting back the file as it was before the first hidden run."""
    path = os.path.join(LIVE, "settings.cfg")
    plain = path + PLAIN_SETTINGS
    if test_folder_in_place() and os.path.exists(plain):
        os.replace(plain, path)
        print("The test copy's settings are as before the hidden runs (sound and movies on, the whole screen).")


def installed_mod(game):
    """Checks that the mod in the game knows hidden runs, and returns its build stamp
    ("version number commit date"). A build that doesn't would speak through the screen reader."""
    marker = HIDDEN_VARIABLE.encode("utf-16-le")
    stamp = None
    for folder in (game, os.path.join(game, "scripts"), os.path.join(game, "plugins")):
        try:
            names = [n for n in os.listdir(folder) if n.lower().endswith(".asi")]
        except OSError:
            continue
        for name in names:
            path = os.path.join(folder, name)
            with open(path, "rb") as f:
                data = f.read()
            if b"fear_access" not in data and b"F.E.A.R. Access" not in data:
                continue    # some other plugin
            if marker not in data:
                raise Stop("%s is a build of the mod that doesn't know hidden runs: it would speak aloud. "
                           "Install the current build first (tools/install.py)." % path)
            found = re.search(rb"fear_access_build ([0-9.]+ [0-9]+ [0-9a-f]+\+? [0-9-]+)", data)
            if not found:
                raise Stop("%s carries no build stamp." % path)
            if stamp and stamp != found.group(1).decode("ascii", "replace"):
                raise Stop("Two different builds of the mod are in the game's folders; the game could load either.")
            stamp = found.group(1).decode("ascii", "replace")
    if not stamp:
        raise Stop("No F.E.A.R. Access plugin is in %s." % game)
    return stamp


def hidden_window(pid, name):
    """The game's own window on its hidden desktop, or None. The DirectX wrapper GOG ships opens
    a window of its own in the game's process; the game's is the one named F.E.A.R."""
    windows = [w for w in unseen.desktop_windows(name, pid) if w.visible]
    for window in windows:
        if window.title == "F.E.A.R.":
            return window
    return None


def start_hidden(args):
    if args.own_profile:
        raise Stop("A hidden run never plays on the player's own profile.")
    # Never the installed game: its Direct3D makes no device on a desktop nobody sees, and its
    # files are the player's. The copy made for hidden runs is the only folder a hidden run takes.
    copy = hidden_game.folder()
    if args.game_given and not hidden_game.same_folder(args.game, copy):
        raise Stop("A hidden run only ever uses the copy of the game made for it (%s), not %s." % (copy, args.game))
    wrong = hidden_game.problems(args.installed_game, copy)
    if wrong:
        raise Stop("The copy of the game for hidden runs isn't as it must be:\n  " + "\n  ".join(wrong))
    args.game = copy
    print("The game that runs hidden is the copy at %s, with %s." % (copy, hidden_game.WRAPPER_RELEASE))
    stamp = installed_mod(args.game)
    if "+" in stamp and not args.uncommitted_build:
        raise Stop("The mod in the game (%s) was built from source that wasn't committed. Commit, build and "
                   "install, or say --uncommitted-build." % stamp)
    if any(name.lower() == SPEECH_HELPER for _, _, name in unseen.processes()):
        raise Stop("A speech helper (%s) is running, so something could be spoken. Find out why first." % SPEECH_HELPER)
    front_before = unseen.front_program()
    swap_in(args)
    guarded = False
    try:
        size = hidden_settings(args)
        print("The mod in the game: build %s. The game's window is to be %s." % (stamp, size))
        os.makedirs(HIDDEN_FOLDER, exist_ok=True)
        name = unseen.PREFIX + str(os.getpid())
        desktop = unseen.make_desktop(name)
        try:
            exe = os.path.join(args.game, "FEAR.exe")
            # The same switches again as the engine takes them on its command line.
            command = '"%s" +Windowed 1 +DisableMovies 1' % exe + ("" if args.sound else " +DisableSound 1")
            environment = {HIDDEN_VARIABLE: "1"}
            if args.fps:
                environment[FPS_VARIABLE] = str(args.fps)
            process, thread, pid = unseen.start_on_desktop(command, args.game, name, environment)
            try:
                with open(RUN_FILE, "w") as f:
                    f.write("%d %s\n%s\n" % (pid, name, args.game))
                fresh_guard_files(name)
                guard = [sys.executable, "-I", os.path.abspath(__file__), "--game", args.game, "guard", str(pid),
                         "--desktop", name, "--limit", str(args.limit), "--stamp", stamp] + (["--sound"] if args.sound else [])
                subprocess.Popen(guard, creationflags=0x00000008 | 0x00000200, stdin=subprocess.DEVNULL,
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, close_fds=True)
                for _ in range(150):
                    if guard_ready(name, pid):
                        break
                    time.sleep(0.1)
                else:
                    raise Stop("The guard didn't come up within 15 s, so the game was not let go.")
                guarded = True
                if not unseen.running(process):
                    raise Stop("The guard ended the game before it started: " + " | ".join(report_lines(name)[-2:]))
                unseen.resume(thread)
                thread = None
                window = None
                alive = [pid]
                for _ in range(int(args.window_wait * 5)):
                    alive = unseen.family(pid, PROCESS_NAME)
                    for member in alive:
                        window = window or hidden_window(member, name)
                    if window or not alive:
                        break
                    time.sleep(0.2)
                if not alive:
                    raise Stop("F.E.A.R. ended within moments of its hidden start. The guard wrote: "
                               + " | ".join(report_lines(name)[-6:]))
                if not window:
                    raise Stop("F.E.A.R. runs unseen (pid %s) but no window of its own appeared within %d s. "
                               "\"windows\" lists what is on its desktop; \"close\" ends it." % (alive, args.window_wait))
                print("F.E.A.R. started unseen, pid %d, on the desktop %s." % (window.pid, name))
                print("Its window: " + window.words())
            finally:
                if not guarded:
                    unseen.end_process(process)
                if thread:
                    unseen.kernel32.CloseHandle(thread)
                unseen.kernel32.CloseHandle(process)
        finally:
            unseen.close_desktop(desktop)
    finally:
        if not guarded:
            # No guard took over, so the folders go back here.
            time.sleep(1.0)
            swap_out(args)
    front_after = unseen.front_program()
    print("In front on the real desktop before and after: %s, %s." % (front_before[1] or "nothing", front_after[1] or "nothing"))


def run_guard(args):
    """The guard of one hidden run (started by start_hidden, not by hand): watches the game until
    it ends, then puts back what a run moves: the mod's test files and the player's documents folder."""
    os.makedirs(HIDDEN_FOLDER, exist_ok=True)
    path = guard_report(args.desktop)

    def note(text):
        stamp = time.strftime("%H:%M:%S") + ".%03d" % (time.time() * 1000 % 1000)
        with open(path, "a", encoding="utf-8") as f:
            f.write("[%s] %s\n" % (stamp, text))

    def ready():
        with open(guard_ready_file(args.desktop), "w") as f:
            f.write("ready %d\n" % args.pid)

    try:
        note("Guard of the hidden run with pid %d: sound %s, time limit %d s, the mod's build %s."
             % (args.pid, "allowed" if args.sound else "must stay off", args.limit, args.stamp or "not given"))
        try:
            unseen.guard(args.pid, PROCESS_NAME, args.limit, args.sound, note, ready, SilentModCheck(args, note))
        except Exception as error:
            # A guard that can't watch must not leave a game running unwatched.
            family = unseen.end_family(args.pid, PROCESS_NAME)
            note("THE GUARD ITSELF FAILED (%s: %s), so it ended the game (%d process(es))." % (type(error).__name__, error, len(family)))
            ready()
        for name in ("fear_access_dev_state.txt", "fear_access_dev_state.tmp", "fear_access_dev_request.txt"):
            with contextlib.suppress(OSError):
                os.remove(dev_file(args, name))

        # The folders go back once no F.E.A.R. runs. One that this run didn't start (someone began to
        # play) is left alone; the guard waits for it, since the test copy is what that game has open.
        waited = 0
        while game_pid() and waited < 3600:
            if waited == 0:
                note("ANOTHER F.E.A.R. IS RUNNING that this run didn't start. The folders go back when it has closed.")
            time.sleep(2)
            waited += 2
        said = io.StringIO()
        try:
            with contextlib.redirect_stdout(said):
                swap_out(args)
            note("Folders: " + said.getvalue().strip())
        except Stop as stop:
            note("FOLDERS NOT PUT BACK: %s" % stop)
        with contextlib.suppress(OSError):
            os.remove(RUN_FILE)
    except Exception as error:   # whatever happens, the report must say so
        note("THE GUARD'S CLEANING UP FAILED: %s: %s" % (type(error).__name__, error))
        raise
    finally:
        note("END")


class SilentModCheck:
    """Asked by the guard five times a second: has the mod said, in its own log, that this is a
    hidden run of the build that was installed? If the mod started and didn't say so at once, or
    if the speech helper shows up in any way, the guard ends the game: the mod's first spoken
    line comes seconds after its first log line, so this is in time."""

    def __init__(self, args, note):
        self.path = os.path.join(args.game, "scripts", "fear_access.log")
        self.stamp = args.stamp
        self.note = note
        self.old_first = self.first_line()
        self.fresh_since = None
        self.confirmed = False
        self.offset = 0

    def first_line(self):
        try:
            with open(self.path, "rb") as f:
                return f.readline(8192)
        except OSError:
            return b""

    def __call__(self):
        if any(name.lower() == SPEECH_HELPER for _, _, name in unseen.processes()):
            unseen.end_named(SPEECH_HELPER)
            return "the speech helper was running, so something could have been spoken (it was ended too)"
        first = self.first_line()
        if not first.endswith(b"\n") or first == self.old_first:
            return None    # the mod hasn't started its new log yet
        if self.fresh_since is None:
            self.fresh_since = time.monotonic()
        try:
            with open(self.path, "rb") as f:
                f.seek(self.offset)
                data = f.read()
        except OSError:
            return None
        whole = data[:data.rfind(b"\n") + 1]
        text = whole.decode("utf-8", "replace")
        if not self.confirmed:
            lines = text.splitlines()
            wanted = ["F.E.A.R. Access", "fear_access_build " + (self.stamp or ""), "hidden test run:",
                      "speech: this is a hidden test run"]
            for index, part in enumerate(wanted):
                if index < len(lines) and part not in lines[index]:
                    return ("the mod's log doesn't begin as a hidden run of build %s does (line %d reads: %s)"
                            % (self.stamp, index + 1, lines[index][:160]))
            if len(lines) < len(wanted):
                if time.monotonic() - self.fresh_since > 1.0:
                    return "the mod started but didn't say within a second that this is a hidden run"
                return None
            self.confirmed = True
            self.note("The mod's log begins as it should: build %s, a hidden test run, nothing spoken." % self.stamp)
        for forbidden in ("started the speech helper", "connected to the speech helper"):
            if forbidden in text:
                return "the mod's log says \"%s\"" % forbidden
        # Next time, read on from here, less a little so a line cut in two is seen whole.
        self.offset += max(0, len(whole) - 200)
        return None


def run_windows(args):
    hidden = hidden_run()
    if not hidden:
        raise Stop("No hidden run is on.")
    pid, name = hidden
    for window in unseen.desktop_windows(name):
        mine = window.pid == pid
        print("%s %s" % ("game " if mine else "other", window.words()))
        for text in window.says:
            print("        says: " + text)


def run_start(args):
    if args.hidden == args.in_front:
        raise Stop("Say how the game is to run: --hidden (on a desktop nobody sees; the person at the "
                   "computer isn't disturbed) or --in-front (it takes the screen, the keyboard and the "
                   "screen reader's voice: only when whoever uses the computer has said it is free).")
    if game_pid():
        print("F.E.A.R. is already running%s." % (" as a hidden run" if hidden_run() else ""))
        return
    if args.hidden:
        start_hidden(args)
        return
    if not args.own_profile:
        swap_in(args)
        plain_settings()
    exe = os.path.join(args.game, "FEAR.exe")
    subprocess.Popen([exe], cwd=args.game, creationflags=0x00000008 | 0x00000200,
                     stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                     stderr=subprocess.DEVNULL, close_fds=True)
    for _ in range(100):
        pid = game_pid()
        if pid and game_window(pid):
            print("F.E.A.R. started, pid %d." % pid)
            return
        time.sleep(0.2)
    raise Stop("F.E.A.R. was started but no window appeared within 20 s.")


def close_hidden(args, pid, name):
    """Asks a hidden game to close as Alt+F4 would, ends it if it doesn't, and prints what its
    guard wrote. The guard puts the folders back, so this only waits for it."""
    window = hidden_window(pid, name)
    process = unseen.open_process(pid)
    if window and unseen.post(name, window.hwnd, 0x0010):
        print("Asked the hidden game to close.")
    else:
        print("The hidden game has no window to ask, so it will be ended.")
    asked = time.monotonic()
    while process and unseen.running(process) and (window and time.monotonic() - asked < args.timeout):
        time.sleep(0.2)
    if process and unseen.running(process):
        unseen.end_process(process)
        print("It didn't close within %d s of being asked, so it was ended." % args.timeout)
    else:
        print("F.E.A.R. closed.")
    if process:
        unseen.kernel32.CloseHandle(process)
    for _ in range(100):
        lines = report_lines(name)
        if lines and lines[-1].endswith("] END"):
            break
        time.sleep(0.2)
    else:
        print("THE GUARD HAS NOT FINISHED after 20 s; look at %s and at the folders." % guard_report(name))
    print("What the guard wrote:")
    for line in report_lines(name):
        print("  " + line)
    if test_folder_in_place() or os.path.exists(OWN):
        print("THE PLAYER'S OWN DOCUMENTS FOLDER IS NOT BACK IN PLACE. Run \"swap-out\" once no F.E.A.R. runs.")
    else:
        print("The player's own documents folder is in place.")
    print("In front on the real desktop now: %s." % (unseen.front_program()[1] or "nothing"))


def run_close(args):
    pid = game_pid()
    if not pid:
        print("F.E.A.R. is not running.")
        return
    hidden = hidden_run()
    if hidden:
        close_hidden(args, *hidden)
        return
    hwnd = game_window(pid)
    if hwnd:
        user32.PostMessageW(hwnd, 0x0010, 0, 0)   # WM_CLOSE, as Alt+F4 sends
    for _ in range(int(args.timeout * 5)):
        if not game_pid():
            print("F.E.A.R. closed.")
            time.sleep(1.0)
            swap_out(args)
            return
        time.sleep(0.2)
    raise Stop("F.E.A.R. didn't close within %d s of being asked." % args.timeout)


def run_state(args):
    pid = game_pid()
    hidden = hidden_run()
    if not pid:
        print("F.E.A.R. is not running.")
    elif hidden:
        window = hidden_window(*hidden)
        print("F.E.A.R. runs UNSEEN, pid %d, on the desktop %s; its window: %s." % (pid, hidden[1], window.words() if window else "none"))
        print("In front on the real desktop: %s." % (unseen.front_program()[1] or "nothing"))
        for line in report_lines(hidden[1])[-4:]:
            print("  guard: " + line)
    else:
        hwnd = game_window(pid)
        front = user32.GetForegroundWindow()
        print("F.E.A.R. runs, pid %d, window %s, %s." % (
            pid, "0x%X \"%s\"" % (hwnd, window_title(hwnd)) if hwnd else "none",
            "in front" if hwnd and front == hwnd else "not in front (in front: %s)" % front_window_text()))
    print("Documents folder in place: %s." % ("the test copy" if test_folder_in_place() else "the player's own"))
    print("Input watcher: %s." % ("running" if watcher_running() else "not running"))
    print("Someone at the PC in the last %d s: %s." % (args.idle, "yes" if someone_at_the_pc(args.idle) else "no"))
    path = os.path.join(args.game, "scripts", "fear_access.log")
    try:
        with open(path, "rb") as f:
            f.seek(max(0, os.path.getsize(path) - 600))
            tail = f.read().decode("utf-8", "replace").splitlines()
        print("Last log line: " + (tail[-1] if tail else "(empty)"))
    except OSError:
        print("No log at " + path)


def run_shot(args):
    from PIL import ImageGrab
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(2)
    except (AttributeError, OSError):
        user32.SetProcessDPIAware()
    pid = game_pid()
    hwnd = game_window(pid) if pid else 0
    if not hwnd:
        raise Stop("F.E.A.R. has no window to take a picture of.")
    if user32.GetForegroundWindow() != hwnd:
        raise Stop("The game is not in front (%s is); a picture would show something else."
                   % front_window_text())
    rect = wintypes.RECT()
    user32.GetClientRect(hwnd, ctypes.byref(rect))
    corner = wintypes.POINT(0, 0)
    user32.ClientToScreen(hwnd, ctypes.byref(corner))
    box = (corner.x, corner.y, corner.x + rect.right, corner.y + rect.bottom)
    picture = ImageGrab.grab(bbox=box, all_screens=True)
    if args.scale and args.scale != 1.0:
        picture = picture.resize((int(picture.width * args.scale), int(picture.height * args.scale)))
    picture.save(args.path)
    print("Saved %s (%d by %d)." % (args.path, picture.width, picture.height))


def dev_file(args, name):
    return os.path.join(args.game, "scripts", name)


def read_where(args, newer_than=None, wait=1.5):
    """The mod's latest state line as a dictionary (numbers as floats, places as tuples)."""
    until = time.monotonic() + wait
    while True:
        try:
            with open(dev_file(args, "fear_access_dev_state.txt")) as f:
                line = f.read().strip()
        except OSError:
            line = ""
        if line.endswith(" ok"):
            state = {}
            for part in line[:-3].split():
                key, _, value = part.partition("=")
                state[key] = value
            if newer_than is None or state.get("t") != newer_than:
                for key in ("pos", "eye"):
                    state[key] = tuple(float(v) for v in state[key].split(","))
                for key in ("yaw", "pitch", "hit", "aimerr", "aimmiss"):
                    state[key] = float(state[key])
                return state
        if time.monotonic() > until:
            raise Stop("The mod's test channel gave no fresh state (is dev on, and the game in play?).")
        time.sleep(0.03)


def ask(args, request):
    """Hands the mod one request and waits until it has taken it."""
    path = dev_file(args, "fear_access_dev_request.txt")
    for _ in range(100):
        if not os.path.exists(path):
            break
        time.sleep(0.02)
    temporary = path + ".tmp"
    with open(temporary, "w") as f:
        f.write(request + "\n")
    os.replace(temporary, path)
    for _ in range(150):
        if not os.path.exists(path):
            return
        time.sleep(0.02)
    raise Stop("The mod didn't take the request (%s). Is the game in play and in front?" % request)


def angle_between(a, b):
    return (a - b + 180.0) % 360.0 - 180.0


def face(args, yaw, pitch=0.0):
    ask(args, "face %.2f %.2f" % (yaw, pitch))
    state = None
    for _ in range(40):
        state = read_where(args)
        if abs(angle_between(state["yaw"], yaw)) < 1.0 and abs(state["pitch"] - pitch) < 1.0:
            return state
        time.sleep(0.03)
    raise Stop("The view didn't turn to %.0f, %.0f (it's at %.0f, %.0f)." % (yaw, pitch, state["yaw"], state["pitch"]))


def hold(hwnd, name, ms, args):
    """Holds one key for ms, checking the game stays in front; always lets go. In a hidden run the
    key is posted to the game and held in the mod's test keyboard instead."""
    hidden = hidden_run()
    if hidden:
        hidden_press(args, hidden, [HiddenKey(name)], ms)
        return
    if user32.GetForegroundWindow() != hwnd:
        raise Stop("STOPPED: the game is not the window in front (%s is)." % front_window_text())
    if someone_at_the_pc(args.idle):
        raise Stop("STOPPED: someone used the PC in the last %d s." % args.idle)
    code, ext = key_code(name), name in EXTENDED
    try:
        with open(HELD_FILE, "w") as f:
            f.write(str(code))
    except OSError:
        pass
    lost = False
    try:
        send_key(code, ext, False)
        until = time.monotonic() + ms / 1000.0
        while time.monotonic() < until:
            if user32.GetForegroundWindow() != hwnd:
                lost = True
                break
            time.sleep(0.005)
    finally:
        send_key(code, ext, True)
        note_sent()
        try:
            os.remove(HELD_FILE)
        except OSError:
            pass
    if lost:
        raise Stop("STOPPED: the game lost the front while %s was held; the key was let go." % name)


def run_goto(args):
    """Walks to a point: turns the view to it through the test channel, holds Forward, and
    looks again, until it's within reach or no longer getting nearer."""
    import math
    pid = game_pid()
    hidden = hidden_run()
    hwnd = game_window(pid) if pid and not hidden else 0
    if not hwnd and not hidden:
        raise Stop("F.E.A.R. is not running.")
    if hidden:
        hidden_release_stuck(args, hidden)
    else:
        release_stuck()
    speed = 430.0    # centimetres a second at a run, measured on Dec 28
    stuck = 0
    start = time.monotonic()
    while True:
        state = read_where(args)
        dx = args.x - state["pos"][0]
        dz = args.z - state["pos"][2]
        distance = math.hypot(dx, dz)
        if distance <= args.within:
            print("There: at %.0f %.0f %.0f, %.0f cm from the point." % (state["pos"] + (distance,)))
            return
        if time.monotonic() - start > args.timeout:
            raise Stop("Not there within %d s: at %.0f %.0f %.0f, %.0f cm short." % ((args.timeout,) + state["pos"] + (distance,)))
        face(args, math.degrees(math.atan2(dx, dz)), 0.0)
        ms = max(40.0, min(1200.0, (distance - args.within * 0.5) / speed * 1000.0))
        hold(hwnd, args.forward, ms, args)
        time.sleep(0.15)
        after = read_where(args, newer_than=state["t"])
        moved = math.hypot(after["pos"][0] - state["pos"][0], after["pos"][2] - state["pos"][2])
        if moved < 3.0:
            stuck += 1
            if stuck >= 3:
                raise Stop("Stuck at %.0f %.0f %.0f, %.0f cm short; the view is on %s at %.0f cm."
                           % (after["pos"] + (distance, after["what"], after["hit"])))
        else:
            stuck = 0


def run_boot(args):
    """Starts the game on the test profile and loads its quick save: the alley at the start
    of the first level, after the opening scenes."""
    if args.hidden == args.in_front:
        raise Stop("Say how the game is to run: --hidden (unseen, with posted keys; the person at the computer "
                   "isn't disturbed) or --in-front (real keys: only when whoever uses the computer has said it is free).")
    if args.hidden:
        boot_hidden(args)
        return
    run_start(args)
    pid = game_pid()
    hwnd = game_window(pid)
    log = Log(args.game, from_start=True)
    seen = []

    def wait_for(pattern, seconds, tap=None):
        until = time.monotonic() + seconds
        while time.monotonic() < until:
            new = log.new_entries()
            seen.extend(new)
            for entry in new:
                if re.search(pattern, entry):
                    return entry
            if not game_pid():
                raise Stop("F.E.A.R. stopped running. Last log lines: " + " | ".join(seen[-4:]))
            if tap and user32.GetForegroundWindow() == hwnd and not someone_at_the_pc(args.idle):
                hold(hwnd, tap, 60, args)
            time.sleep(0.5)
        raise Stop("Not seen within %d s: %s. Last log lines: %s" % (seconds, pattern, " | ".join(seen[-4:])))

    def press(name, expect, seconds=8):
        if user32.GetForegroundWindow() != hwnd:
            print(focus(args.idle))
        hold(hwnd, name, 60, args)
        return wait_for(expect, seconds)

    # Each key press skips one of the opening logos; Control does nothing in the menus.
    time.sleep(3.0)
    if user32.GetForegroundWindow() != hwnd:
        print(focus(args.idle))
    wait_for(r"screen opened: CScreenMain", 90, tap="lctrl")
    time.sleep(1.0)
    press("enter", r"screen opened: CScreenSingle")
    time.sleep(0.4)
    press("down", r"say: Load game")
    press("enter", r"screen opened: CScreenLoad")
    time.sleep(0.4)
    for _ in range(4):
        entry = press("down", r"say: ")
        if "Quick save" in entry:
            break
    else:
        raise Stop("No quick save in the Load game list.")
    press("enter", r"play started|play: the HUD update runs", 40)
    time.sleep(1.5)
    print("In play, from the quick save.")
    show([e for e in seen if re.search(r"F\.E\.A\.R\. Access|dev: on|level:|error|couldn't|can't", e)], True, args.width)


def boot_hidden(args):
    """Starts the game unseen on the test profile and loads its quick save, with posted keys only."""
    if game_pid():
        raise Stop("F.E.A.R. is already running%s; close it first." % (" as a hidden run" if hidden_run() else ""))
    start_hidden(args)
    hidden = hidden_run()
    if not hidden:
        raise Stop("The hidden game didn't stay up.")
    log = Log(args.game, from_start=True)
    seen = []

    def wait_for(pattern, seconds):
        until = time.monotonic() + seconds
        while time.monotonic() < until:
            new = log.new_entries()
            seen.extend(new)
            for entry in new:
                if re.search(pattern, entry):
                    return entry
            if not game_pid():
                raise Stop("F.E.A.R. stopped running. Last log lines: " + " | ".join(seen[-4:])
                           + " The guard wrote: " + " | ".join(report_lines(hidden[1])[-3:]))
            time.sleep(0.2)
        raise Stop("Not seen within %d s: %s. Last log lines: %s" % (seconds, pattern, " | ".join(seen[-4:])))

    def press(name, expect, seconds=8):
        hidden_press(args, hidden, [HiddenKey(name)], 70)
        return wait_for(expect, seconds)

    # No logos to skip: a hidden run has the game's movies off.
    wait_for(r"screen opened: CScreenMain", 90)
    time.sleep(1.0)
    press("enter", r"screen opened: CScreenSingle")
    time.sleep(0.4)
    press("down", r"say: Load game")
    press("enter", r"screen opened: CScreenLoad")
    time.sleep(0.4)
    for _ in range(4):
        entry = press("down", r"say: ")
        if "Quick save" in entry:
            break
    else:
        raise Stop("No quick save in the Load game list.")
    press("enter", r"play started|play: the HUD update runs", 60)
    time.sleep(1.5)
    print("In play, unseen, from the quick save.")
    seen.extend(log.new_entries())
    show([e for e in seen if re.search(r"F\.E\.A\.R\. Access|dev: on|level:|hidden:|error|couldn't|can't", e)], True, args.width)


SPOKEN = re.compile(r"\] say(?: \(queued\))?: (.*)")


def run_menu(args):
    """In a hidden run: goes down the menu that is up to each named item in turn, by what the mod
    says as the selection moves, and chooses it with Enter. With --stay the last one is only
    moved to. An item is named by how a line spoken for it begins ("Steady aim" for "Steady aim,
    On"; an item may be said in two lines, as the quick save is, and either will do)."""
    hidden = hidden_run()
    if not hidden:
        raise Stop("menu works on a hidden run only; none is on.")
    log = Log(args.game, from_start=True)
    said = [found.group(1) for found in map(SPOKEN.search, log.new_entries()) if found]
    current = said[-1:]    # what was said for the item the selection is on

    def on(name):
        return any(line.lower().startswith(name.lower()) for line in current)

    def new_lines(seconds):
        """What the mod says next, waiting until it has said something and then been quiet a moment."""
        lines = []
        until = time.monotonic() + seconds
        quiet_since = None
        while time.monotonic() < until:
            entries = log.new_entries()
            lines.extend(entries)
            if any(SPOKEN.search(entry) for entry in entries):
                quiet_since = time.monotonic()
            elif quiet_since is not None and time.monotonic() - quiet_since > 0.35:
                break
            if not game_pid():
                raise Stop("F.E.A.R. stopped running.")
            time.sleep(0.05)
        return lines

    for index, name in enumerate(args.items):
        passed = []
        for _ in range(args.most):
            if on(name):
                break
            hidden_press(args, hidden, [HiddenKey("down")], 70)
            spoken = [found.group(1) for found in map(SPOKEN.search, new_lines(2.5)) if found]
            if not spoken:
                raise Stop("Nothing was said after Down, looking for \"%s\". Last said: %s" % (name, " / ".join(current)))
            current = spoken
            passed.append(" / ".join(current))
        else:
            raise Stop("No item \"%s\" in %d steps down. Passed: %s" % (name, args.most, " | ".join(passed)))
        print("On: " + " / ".join(current))
        if args.stay and index == len(args.items) - 1:
            return
        hidden_press(args, hidden, [HiddenKey("enter")], 70)
        lines = new_lines(4.0)
        show(lines, args.all, args.width)
        spoken = [found.group(1) for found in map(SPOKEN.search, lines) if found]
        if spoken:
            current = spoken[-1:]    # a screen says its name and then its first item


def run_dev(args):
    flag = dev_file(args, "fear_access_dev.txt")
    if args.switch == "on":
        with open(flag, "w") as f:
            f.write("The mod's test channel is on while this file is here (src/plugin/dev.c).\n")
        print("Test channel on from the next start of the game.")
    else:
        for name in ("fear_access_dev.txt", "fear_access_dev_state.txt", "fear_access_dev_state.tmp",
                     "fear_access_dev_request.txt"):
            try:
                os.remove(dev_file(args, name))
            except OSError:
                pass
        print("Test channel off from the next start of the game.")


def main():
    parser = argparse.ArgumentParser(description="Drive F.E.A.R. for testing the mod.")
    parser.add_argument("--game", default=None,
                        help="the game's folder; \"hidden\" for the copy that hidden runs use")
    parser.add_argument("--idle", type=int, default=8,
                        help="seconds without real keyboard or mouse use before keys are sent")
    parser.add_argument("--all", action="store_true", help="show every log line")
    parser.add_argument("--width", type=int, default=220, help="cut log lines to this length")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("state")
    def how_to_start(command):
        command.add_argument("--hidden", action="store_true", help="on a desktop nobody sees, silent, with a guard")
        command.add_argument("--in-front", action="store_true", help="on the real desktop, taking screen and keyboard")
        command.add_argument("--own-profile", action="store_true",
                             help="play on the player's own profile and saves (never for automated tests)")
        command.add_argument("--size", default="", help="hidden: the size of the game's window, %s unless given; "
                             "\"display\" for the display's own size" % HIDDEN_SIZE)
        command.add_argument("--fps", type=int, default=0, help="hidden: frames a second the game is held to "
                             "(30 unless given; more is more work for the computer)")
        command.add_argument("--uncommitted-build", action="store_true",
                             help="hidden: accept a mod built from source that wasn't committed")
        command.add_argument("--sound", action="store_true", help="hidden: let the game open its sound (it is audible)")
        command.add_argument("--limit", type=int, default=1200, help="hidden: seconds after which the guard ends the game")
        command.add_argument("--window-wait", type=float, default=40, help="hidden: seconds to wait for the game's window")

    how_to_start(commands.add_parser("start"))
    guard = commands.add_parser("guard")
    guard.add_argument("pid", type=int)
    guard.add_argument("--desktop", required=True)
    guard.add_argument("--limit", type=int, default=1200)
    guard.add_argument("--stamp", default="")
    guard.add_argument("--sound", action="store_true")
    commands.add_parser("windows")
    commands.add_parser("swap-in")
    commands.add_parser("swap-out")
    commands.add_parser("focus")
    keys = commands.add_parser("keys")
    keys.add_argument("keys", nargs="+")
    keys.add_argument("--delay", type=int, default=500, help="ms to wait after each key")
    keys.add_argument("--hold", type=int, default=70, help="ms a tapped key stays down")
    wait = commands.add_parser("wait")
    wait.add_argument("pattern")
    wait.add_argument("--timeout", type=float, default=30)
    wait.add_argument("--from-start", action="store_true", help="search the whole log")
    wait.add_argument("--quiet", action="store_true", help="show only up to the match")
    shot = commands.add_parser("shot")
    shot.add_argument("path")
    shot.add_argument("--scale", type=float, default=1.0)
    close = commands.add_parser("close")
    close.add_argument("--timeout", type=float, default=20)
    dev = commands.add_parser("dev")
    dev.add_argument("switch", choices=("on", "off"))
    how_to_start(commands.add_parser("boot"))
    commands.add_parser("where")
    turn = commands.add_parser("face")
    turn.add_argument("yaw", type=float)
    turn.add_argument("pitch", type=float, nargs="?", default=0.0)
    goto = commands.add_parser("goto")
    goto.add_argument("x", type=float)
    goto.add_argument("z", type=float)
    goto.add_argument("--within", type=float, default=30.0, help="centimetres that count as there")
    goto.add_argument("--timeout", type=float, default=40.0)
    goto.add_argument("--forward", default="w", help="the Forward key")
    menu = commands.add_parser("menu")
    menu.add_argument("items", nargs="+", help="how each item's spoken line begins, in the order to choose them")
    menu.add_argument("--stay", action="store_true", help="only move to the last item, without choosing it")
    menu.add_argument("--most", type=int, default=24, help="how many steps down to look for an item")
    request = commands.add_parser("ask")
    request.add_argument("request")
    args = parser.parse_args()
    args.installed_game = os.environ.get("FEAR_ACCESS_GAME", DEFAULT_GAME)
    args.game_given = args.game is not None
    if args.game == "hidden":
        args.game = hidden_game.folder()
    elif args.game is None:
        args.game = args.installed_game
        # While a hidden run is on, the game every command means is the one that runs.
        if args.command not in ("start", "guard", "boot") and hidden_run():
            args.game = hidden_run_game()
    try:
        if args.command == "state":
            run_state(args)
        elif args.command == "start":
            run_start(args)
        elif args.command == "guard":
            run_guard(args)
        elif args.command == "windows":
            run_windows(args)
        elif args.command == "swap-in":
            swap_in(args)
        elif args.command == "swap-out":
            swap_out(args)
        elif args.command == "focus":
            print(focus(args.idle))
        elif args.command == "keys":
            run_keys(args)
        elif args.command == "wait":
            run_wait(args)
        elif args.command == "shot":
            run_shot(args)
        elif args.command == "close":
            run_close(args)
        elif args.command == "dev":
            run_dev(args)
        elif args.command == "boot":
            run_boot(args)
        elif args.command == "menu":
            run_menu(args)
        elif args.command == "where":
            state = read_where(args)
            print("at %.0f %.0f %.0f, eye %.0f %.0f %.0f, yaw %.1f, pitch %.1f; the view is on %s at %.0f cm (object %s); "
                  "picked %s, aim off by %.1f degrees (%.0f cm); ammo %s/%s; free %s, carried along %s"
                  % (state["pos"] + state["eye"] + (state["yaw"], state["pitch"], state["what"], state["hit"],
                     state["obj"], state["picked"], state["aimerr"], state["aimmiss"], state["ammo"],
                     state["reserve"], state["free"], state.get("ride", "?"))))
        elif args.command == "face":
            face(args, args.yaw, args.pitch)
            print("Facing %.1f, %.1f down." % (args.yaw, args.pitch))
        elif args.command == "goto":
            run_goto(args)
        elif args.command == "ask":
            log = Log(args.game)
            ask(args, args.request)
            time.sleep(0.3)
            show(log.new_entries(), True, args.width)
    except (Stop, unseen.Problem) as stop:
        print(str(stop))
        sys.exit(2)


if __name__ == "__main__":
    main()
