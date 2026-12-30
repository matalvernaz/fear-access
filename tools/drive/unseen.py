"""What a hidden test run needs from Windows (tools/drive/drive.py uses it; nothing here sends a key).

A hidden run is the game started on a desktop of its own that nobody sees, so the person at the
computer keeps their window, their keyboard and their screen reader. This file has:
- the desktop: making one, starting a program on it, finding and reaching the windows there;
- a look at what a game could change for the person at the computer: the display mode, the cage
  around the mouse pointer, the keyboard helpers (Sticky Keys and the like), which program is in
  front;
- a look at the game's sound, through the interfaces Windows' own volume mixer uses;
- the guard: a loop that runs beside the game for as long as it lives and ends it at once if it
  does something a hidden run must never do.

Tried on Dec 29 2026 with a harmless window (not the game): a window on such a desktop is given
that desktop's focus and is told it is active, but GetForegroundWindow gives nothing there and
GetAsyncKeyState no keys; from the real desktop EnumWindows doesn't list it, EnumDesktopWindows
with the desktop's handle does, and a posted message arrives.
"""

import ctypes
import os
import threading
import time
from ctypes import wintypes

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
ole32 = ctypes.WinDLL("ole32", use_last_error=True)

PREFIX = "fear-access-hidden-"
ALL_ACCESS = 0x10000000

ENUM_WINDOWS = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
ENUM_DESKTOPS = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.LPWSTR, wintypes.LPARAM)


class STARTUPINFOW(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("lpReserved", wintypes.LPWSTR), ("lpDesktop", wintypes.LPWSTR),
                ("lpTitle", wintypes.LPWSTR), ("dwX", wintypes.DWORD), ("dwY", wintypes.DWORD),
                ("dwXSize", wintypes.DWORD), ("dwYSize", wintypes.DWORD), ("dwXCountChars", wintypes.DWORD),
                ("dwYCountChars", wintypes.DWORD), ("dwFillAttribute", wintypes.DWORD), ("dwFlags", wintypes.DWORD),
                ("wShowWindow", wintypes.WORD), ("cbReserved2", wintypes.WORD), ("lpReserved2", ctypes.c_void_p),
                ("hStdInput", wintypes.HANDLE), ("hStdOutput", wintypes.HANDLE), ("hStdError", wintypes.HANDLE)]


class PROCESS_INFORMATION(ctypes.Structure):
    _fields_ = [("hProcess", wintypes.HANDLE), ("hThread", wintypes.HANDLE), ("dwProcessId", wintypes.DWORD),
                ("dwThreadId", wintypes.DWORD)]


class DEVMODEW(ctypes.Structure):
    _fields_ = [("dmDeviceName", wintypes.WCHAR * 32), ("dmSpecVersion", wintypes.WORD),
                ("dmDriverVersion", wintypes.WORD), ("dmSize", wintypes.WORD), ("dmDriverExtra", wintypes.WORD),
                ("dmFields", wintypes.DWORD), ("dmPositionX", wintypes.LONG), ("dmPositionY", wintypes.LONG),
                ("dmDisplayOrientation", wintypes.DWORD), ("dmDisplayFixedOutput", wintypes.DWORD),
                ("dmColor", wintypes.SHORT), ("dmDuplex", wintypes.SHORT), ("dmYResolution", wintypes.SHORT),
                ("dmTTOption", wintypes.SHORT), ("dmCollate", wintypes.SHORT), ("dmFormName", wintypes.WCHAR * 32),
                ("dmLogPixels", wintypes.WORD), ("dmBitsPerPel", wintypes.DWORD), ("dmPelsWidth", wintypes.DWORD),
                ("dmPelsHeight", wintypes.DWORD), ("dmDisplayFlags", wintypes.DWORD),
                ("dmDisplayFrequency", wintypes.DWORD), ("dmICMMethod", wintypes.DWORD),
                ("dmICMIntent", wintypes.DWORD), ("dmMediaType", wintypes.DWORD), ("dmDitherType", wintypes.DWORD),
                ("dmReserved1", wintypes.DWORD), ("dmReserved2", wintypes.DWORD),
                ("dmPanningWidth", wintypes.DWORD), ("dmPanningHeight", wintypes.DWORD)]


class GUID(ctypes.Structure):
    _fields_ = [("Data1", wintypes.DWORD), ("Data2", wintypes.WORD), ("Data3", wintypes.WORD),
                ("Data4", ctypes.c_ubyte * 8)]


user32.CreateDesktopW.restype = wintypes.HANDLE
user32.CreateDesktopW.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR, ctypes.c_void_p, wintypes.DWORD,
                                  wintypes.DWORD, ctypes.c_void_p]
user32.OpenDesktopW.restype = wintypes.HANDLE
user32.OpenDesktopW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
user32.CloseDesktop.argtypes = [wintypes.HANDLE]
user32.SetThreadDesktop.argtypes = [wintypes.HANDLE]
user32.GetProcessWindowStation.restype = wintypes.HANDLE
user32.EnumDesktopsW.argtypes = [wintypes.HANDLE, ENUM_DESKTOPS, wintypes.LPARAM]
user32.EnumDesktopWindows.argtypes = [wintypes.HANDLE, ENUM_WINDOWS, wintypes.LPARAM]
user32.EnumWindows.argtypes = [ENUM_WINDOWS, wintypes.LPARAM]
user32.EnumChildWindows.argtypes = [wintypes.HWND, ENUM_WINDOWS, wintypes.LPARAM]
user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user32.GetWindowThreadProcessId.restype = wintypes.DWORD
user32.GetWindowRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
user32.GetWindowLongW.argtypes = [wintypes.HWND, ctypes.c_int]
user32.GetWindowLongW.restype = wintypes.LONG
user32.IsWindowVisible.argtypes = [wintypes.HWND]
user32.IsHungAppWindow.argtypes = [wintypes.HWND]
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.GetForegroundWindow.restype = wintypes.HWND
user32.EnumDisplaySettingsW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, ctypes.POINTER(DEVMODEW)]
user32.ChangeDisplaySettingsW.argtypes = [ctypes.c_void_p, wintypes.DWORD]
user32.ChangeDisplaySettingsW.restype = wintypes.LONG
user32.GetClipCursor.argtypes = [ctypes.POINTER(wintypes.RECT)]
user32.ClipCursor.argtypes = [ctypes.c_void_p]
user32.SystemParametersInfoW.argtypes = [wintypes.UINT, wintypes.UINT, ctypes.c_void_p, wintypes.UINT]
kernel32.CreateProcessW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, ctypes.c_void_p, ctypes.c_void_p,
                                    wintypes.BOOL, wintypes.DWORD, ctypes.c_void_p, wintypes.LPCWSTR,
                                    ctypes.POINTER(STARTUPINFOW), ctypes.POINTER(PROCESS_INFORMATION)]
kernel32.OpenProcess.restype = wintypes.HANDLE
kernel32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
kernel32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
kernel32.WaitForSingleObject.restype = wintypes.DWORD
kernel32.TerminateProcess.argtypes = [wintypes.HANDLE, wintypes.UINT]
kernel32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
kernel32.ResumeThread.argtypes = [wintypes.HANDLE]
kernel32.ResumeThread.restype = wintypes.DWORD
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
kernel32.SetErrorMode.argtypes = [wintypes.UINT]
kernel32.SetErrorMode.restype = wintypes.UINT
kernel32.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR,
                                                ctypes.POINTER(wintypes.DWORD)]
ole32.CoInitializeEx.argtypes = [ctypes.c_void_p, wintypes.DWORD]
ole32.CoInitializeEx.restype = ctypes.c_long
ole32.CoCreateInstance.argtypes = [ctypes.POINTER(GUID), ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(GUID),
                                   ctypes.POINTER(ctypes.c_void_p)]
ole32.CoCreateInstance.restype = ctypes.c_long
ole32.IIDFromString.argtypes = [wintypes.LPCWSTR, ctypes.POINTER(GUID)]
ole32.IIDFromString.restype = ctypes.c_long
ole32.CoTaskMemFree.argtypes = [ctypes.c_void_p]


class Problem(Exception):
    """Something a hidden run needs from Windows didn't work; the message says what."""


# ---------------------------------------------------------------------------------------------
# The desktop

def make_desktop(name):
    """A new desktop nobody sees. Keep the handle open until a program has its window there:
    Windows removes a desktop once nothing holds or uses it."""
    desktop = user32.CreateDesktopW(name, None, None, 0, ALL_ACCESS, None)
    if not desktop:
        raise Problem("Windows made no desktop (error %d)." % ctypes.get_last_error())
    return desktop


def close_desktop(desktop):
    user32.CloseDesktop(desktop)


def desktop_names():
    """The names of the desktops of this session's window station."""
    names = []

    @ENUM_DESKTOPS
    def each(name, _):
        names.append(name)
        return True

    user32.EnumDesktopsW(user32.GetProcessWindowStation(), each, 0)
    return names


class Window:
    def __init__(self, hwnd, pid):
        self.hwnd = hwnd
        self.pid = pid
        text = ctypes.create_unicode_buffer(256)
        user32.GetWindowTextW(hwnd, text, 256)
        self.title = text.value
        user32.GetClassNameW(hwnd, text, 256)
        self.kind = text.value
        rect = wintypes.RECT()
        user32.GetWindowRect(hwnd, ctypes.byref(rect))
        self.place = (rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top)
        self.style = user32.GetWindowLongW(hwnd, -16) & 0xFFFFFFFF
        self.extended_style = user32.GetWindowLongW(hwnd, -20) & 0xFFFFFFFF
        self.visible = bool(user32.IsWindowVisible(hwnd))
        self.hung = bool(user32.IsHungAppWindow(hwnd))
        # A message box's words and buttons, for a report.
        self.says = child_texts(hwnd) if self.kind == "#32770" else []

    def words(self):
        frame = "with a title bar" if self.style & 0x00C00000 == 0x00C00000 else "no title bar"
        return "0x%X \"%s\" (%s), %d by %d at %d,%d, %s, %s%s%s" % (
            self.hwnd, self.title, self.kind, self.place[2], self.place[3], self.place[0], self.place[1],
            "shown" if self.visible else "not shown", frame,
            ", always on top" if self.extended_style & 0x8 else "", ", NOT ANSWERING" if self.hung else "")


def child_texts(hwnd):
    texts = []

    @ENUM_WINDOWS
    def each(child, _):
        text = ctypes.create_unicode_buffer(512)
        user32.GetWindowTextW(child, text, 512)
        if text.value:
            texts.append(text.value)
        return True

    user32.EnumChildWindows(hwnd, each, 0)
    return texts


def desktop_windows(name, pid=None):
    """The top-level windows on the named desktop (of one process, if given), as Window objects.
    A window there can only be asked about while this process holds the desktop open (tried on
    Dec 29: with the handle closed, every window reads as nameless and of no size), so the
    Window objects are made before the handle is let go."""
    desktop = user32.OpenDesktopW(name, 0, False, ALL_ACCESS)
    if not desktop:
        raise Problem("The desktop %s can't be opened (error %d)." % (name, ctypes.get_last_error()))
    found = []

    @ENUM_WINDOWS
    def each(hwnd, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if pid is None or owner.value == pid:
            found.append((hwnd, owner.value))
        return True

    try:
        user32.EnumDesktopWindows(desktop, each, 0)
        return [Window(hwnd, owner) for hwnd, owner in found]
    finally:
        user32.CloseDesktop(desktop)


def on_desktop(name, function):
    """Runs function() on a thread moved onto the named desktop and returns what it returns."""
    box = {}

    def work():
        desktop = user32.OpenDesktopW(name, 0, False, ALL_ACCESS)
        if not desktop:
            box["problem"] = "The desktop %s can't be opened (error %d)." % (name, ctypes.get_last_error())
            return
        try:
            if not user32.SetThreadDesktop(desktop):
                box["problem"] = "This thread couldn't move to the desktop %s (error %d)." % (name, ctypes.get_last_error())
                return
            box["value"] = function()
        except Exception as error:   # the caller gets it as a Problem
            box["problem"] = "%s: %s" % (type(error).__name__, error)
        finally:
            user32.CloseDesktop(desktop)

    thread = threading.Thread(target=work)
    thread.start()
    thread.join(30)
    if thread.is_alive():
        raise Problem("Work on the desktop %s didn't finish within 30 s." % name)
    if "problem" in box:
        raise Problem(box["problem"])
    return box.get("value")


def post(name, hwnd, message, wparam=0, lparam=0):
    """Posts one message to a window on the named desktop. True if Windows took it."""
    return bool(on_desktop(name, lambda: user32.PostMessageW(hwnd, message, wparam, lparam)))


def start_on_desktop(command_line, folder, name, environment=None):
    """Starts a program on the named desktop with its first thread not yet running, so that a
    guard can be put beside it first; resume() lets it go. Returns (process, thread, pid).

    The program gets this process's environment plus the names given, and this process's error
    mode, set here so that Windows shows no box for a crash or a missing file: such a box could
    come up on the real desktop."""
    kernel32.SetErrorMode(0x0001 | 0x0002 | 0x8000)
    kept = {}
    for key, value in (environment or {}).items():
        kept[key] = os.environ.get(key)
        os.environ[key] = value
    try:
        info = STARTUPINFOW()
        info.cb = ctypes.sizeof(info)
        info.lpDesktop = "WinSta0\\" + name
        started = PROCESS_INFORMATION()
        buffer = ctypes.create_unicode_buffer(command_line)
        # Below normal priority: a hidden game must never make the screen reader of the person at the computer stutter.
        suspended, detached, own_group, below_normal = 0x00000004, 0x00000008, 0x00000200, 0x00004000
        if not kernel32.CreateProcessW(None, buffer, None, None, False, suspended | detached | own_group | below_normal, None,
                                       folder, ctypes.byref(info), ctypes.byref(started)):
            raise Problem("Windows didn't start %s (error %d)." % (command_line, ctypes.get_last_error()))
    finally:
        for key, value in kept.items():
            if value is None:
                os.environ.pop(key, None)
            else:
                os.environ[key] = value
    return started.hProcess, started.hThread, started.dwProcessId


class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wintypes.DWORD), ("cntUsage", wintypes.DWORD), ("th32ProcessID", wintypes.DWORD),
                ("th32DefaultHeapID", ctypes.c_size_t), ("th32ModuleID", wintypes.DWORD),
                ("cntThreads", wintypes.DWORD), ("th32ParentProcessID", wintypes.DWORD),
                ("pcPriClassBase", wintypes.LONG), ("dwFlags", wintypes.DWORD), ("szExeFile", wintypes.WCHAR * 260)]


kernel32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
kernel32.CreateToolhelp32Snapshot.argtypes = [wintypes.DWORD, wintypes.DWORD]
kernel32.Process32FirstW.argtypes = [wintypes.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]
kernel32.Process32NextW.argtypes = [wintypes.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]


def processes():
    """Every process as (pid, its parent's pid, program file name)."""
    found = []
    snapshot = kernel32.CreateToolhelp32Snapshot(2, 0)
    entry = PROCESSENTRY32W()
    entry.dwSize = ctypes.sizeof(PROCESSENTRY32W)
    try:
        more = kernel32.Process32FirstW(snapshot, ctypes.byref(entry))
        while more:
            found.append((entry.th32ProcessID, entry.th32ParentProcessID, entry.szExeFile))
            more = kernel32.Process32NextW(snapshot, ctypes.byref(entry))
    finally:
        kernel32.CloseHandle(snapshot)
    return found


def end_named(program):
    """Ends every process of that program name. Returns how many."""
    ended = 0
    for pid, _, name in processes():
        if name.lower() == program.lower():
            process = open_process(pid)
            if process:
                end_process(process, 2000)
                kernel32.CloseHandle(process)
                ended += 1
    return ended


def family(first_pid, program):
    """The pids, among those running now, of a process and of every copy of the same program
    that it, or a copy, started (a game may start itself again and leave)."""
    listed = processes()
    members = {first_pid}
    grew = True
    while grew:
        grew = False
        for pid, parent, name in listed:
            if name.lower() == program.lower() and parent in members and pid not in members:
                members.add(pid)
                grew = True
    return [pid for pid, _, name in listed if pid in members and name.lower() == program.lower()]


def end_family(first_pid, program):
    """Ends a process and every copy of the same program that it, or a copy, started."""
    members = family(first_pid, program)
    for pid in members:
        process = open_process(pid)
        if process:
            end_process(process, 2000)
            kernel32.CloseHandle(process)
    return members


def resume(thread):
    kernel32.ResumeThread(thread)
    kernel32.CloseHandle(thread)


def open_process(pid):
    """A handle to wait on, ask about and end a process, or None if it is gone."""
    synchronize, terminate, query_limited = 0x00100000, 0x0001, 0x1000
    return kernel32.OpenProcess(synchronize | terminate | query_limited, False, pid) or None


def running(process):
    return kernel32.WaitForSingleObject(process, 0) == 0x102


def end_process(process, wait_ms=5000):
    kernel32.TerminateProcess(process, 1)
    kernel32.WaitForSingleObject(process, wait_ms)


def exit_code(process):
    code = wintypes.DWORD()
    kernel32.GetExitCodeProcess(process, ctypes.byref(code))
    return code.value


def program_of(pid):
    """The file name of a process's program, or "" if it can't be asked."""
    process = kernel32.OpenProcess(0x1000, False, pid)
    if not process:
        return ""
    try:
        text = ctypes.create_unicode_buffer(1024)
        size = wintypes.DWORD(1024)
        if not kernel32.QueryFullProcessImageNameW(process, 0, text, ctypes.byref(size)):
            return ""
        return os.path.basename(text.value)
    finally:
        kernel32.CloseHandle(process)


# ---------------------------------------------------------------------------------------------
# What a game could change for the person at the computer

def display_mode():
    mode = DEVMODEW()
    mode.dmSize = ctypes.sizeof(DEVMODEW)
    if not user32.EnumDisplaySettingsW(None, 0xFFFFFFFF, ctypes.byref(mode)):
        return None
    return (mode.dmPelsWidth, mode.dmPelsHeight, mode.dmBitsPerPel, mode.dmDisplayFrequency)


def restore_display_mode():
    """Back to the mode Windows itself keeps for the display. True if Windows did it."""
    return user32.ChangeDisplaySettingsW(None, 0) == 0


def pointer_cage():
    rect = wintypes.RECT()
    if not user32.GetClipCursor(ctypes.byref(rect)):
        return None
    return (rect.left, rect.top, rect.right, rect.bottom)


def free_pointer():
    user32.ClipCursor(None)


def keyboard_helpers():
    """The flags of Sticky Keys, Filter Keys and Toggle Keys (a game may switch their hotkeys off)."""
    flags = []
    for action, size in ((0x003A, 8), (0x0032, 24), (0x0034, 8)):
        block = (wintypes.DWORD * (size // 4))()
        block[0] = size
        flags.append(block[1] if user32.SystemParametersInfoW(action, size, block, 0) else None)
    return tuple(flags)


def restore_keyboard_helpers(before):
    """Puts the flags of Sticky Keys, Filter Keys and Toggle Keys back to what keyboard_helpers()
    gave earlier. The game switches their hotkeys off while it runs and on again as it closes; a
    game that crashed or was ended leaves them off for the whole session. Only the flags are
    written, for this session (nothing is saved to the user's settings); the times that Filter
    Keys carries stay as they are. Returns the flags as they are afterwards."""
    for (action, size), flags in zip(((0x003A, 8), (0x0032, 24), (0x0034, 8)), before):
        if flags is None:
            continue
        block = (wintypes.DWORD * (size // 4))()
        block[0] = size
        if user32.SystemParametersInfoW(action, size, block, 0) and block[1] != flags:
            block[1] = flags
            user32.SystemParametersInfoW(action + 1, size, block, 0)
    return keyboard_helpers()


def front_program():
    """(pid, program file name) of the window in front on this desktop; (0, "") if there is none."""
    hwnd = user32.GetForegroundWindow()
    if not hwnd:
        return (0, "")
    owner = wintypes.DWORD()
    user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
    return (owner.value, program_of(owner.value))


def windows_here(pid):
    """Top-level windows of a process on the desktop this thread is on (the real one, for the guard)."""
    found = []

    @ENUM_WINDOWS
    def each(hwnd, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid:
            found.append(hwnd)
        return True

    user32.EnumWindows(each, 0)
    return found


# ---------------------------------------------------------------------------------------------
# The game's sound, as Windows' volume mixer sees it

def _guid(text):
    value = GUID()
    if ole32.IIDFromString(text, ctypes.byref(value)) != 0:
        raise Problem("Not an interface id: %s" % text)
    return value


def _call(pointer, slot, argtypes, *arguments):
    """Calls the method in the given slot of a COM object's table. Returns its HRESULT."""
    table = ctypes.cast(pointer, ctypes.POINTER(ctypes.c_void_p))[0]
    function = ctypes.cast(table, ctypes.POINTER(ctypes.c_void_p))[slot]
    return ctypes.WINFUNCTYPE(ctypes.c_long, ctypes.c_void_p, *argtypes)(function)(pointer, *arguments)


def _release(pointer):
    if pointer:
        _call(pointer, 2, ())


def _ask(pointer, interface):
    other = ctypes.c_void_p()
    if _call(pointer, 0, (ctypes.POINTER(GUID), ctypes.POINTER(ctypes.c_void_p)), ctypes.byref(interface),
             ctypes.byref(other)) != 0:
        return None
    return other


class Sound:
    """Finds a process's audio sessions on every output device in use, and reads their meters."""

    def __init__(self):
        ole32.CoInitializeEx(None, 0)
        self.enumerator = ctypes.c_void_p()
        class_id = _guid("{BCDE0395-E52F-467C-8E3D-C4579291692E}")
        result = ole32.CoCreateInstance(ctypes.byref(class_id), None, 23,
                                        ctypes.byref(_guid("{A95664D2-9614-4F35-A746-DE8DB63617E6}")),
                                        ctypes.byref(self.enumerator))
        if result != 0 or not self.enumerator:
            raise Problem("Windows' audio device list can't be opened (0x%08X)." % (result & 0xFFFFFFFF))
        self.manager_id = _guid("{77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F}")
        self.control2_id = _guid("{BFB7FF88-7239-4FC9-8FA2-07C950BE9C6D}")
        self.meter_id = _guid("{C02216F6-8C67-4B5B-9D00-D008E73E0064}")
        self.meters = {}     # session instance name -> meter, kept from when the session was first seen

    def sessions(self, pid):
        """The names of the process's audio sessions right now (one per device it plays on)."""
        names = []
        devices = ctypes.c_void_p()
        if _call(self.enumerator, 3, (ctypes.c_int, wintypes.DWORD, ctypes.POINTER(ctypes.c_void_p)), 0, 1,
                 ctypes.byref(devices)) != 0:
            return names
        try:
            count = ctypes.c_uint()
            _call(devices, 3, (ctypes.POINTER(ctypes.c_uint),), ctypes.byref(count))
            for index in range(count.value):
                device = ctypes.c_void_p()
                if _call(devices, 4, (ctypes.c_uint, ctypes.POINTER(ctypes.c_void_p)), index, ctypes.byref(device)) != 0:
                    continue
                try:
                    names.extend(self._device_sessions(device, pid))
                finally:
                    _release(device)
        finally:
            _release(devices)
        return names

    def _device_sessions(self, device, pid):
        names = []
        manager = ctypes.c_void_p()
        if _call(device, 3, (ctypes.POINTER(GUID), wintypes.DWORD, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)),
                 ctypes.byref(self.manager_id), 23, None, ctypes.byref(manager)) != 0:
            return names
        try:
            listing = ctypes.c_void_p()
            if _call(manager, 5, (ctypes.POINTER(ctypes.c_void_p),), ctypes.byref(listing)) != 0:
                return names
            try:
                count = ctypes.c_int()
                _call(listing, 3, (ctypes.POINTER(ctypes.c_int),), ctypes.byref(count))
                for index in range(count.value):
                    control = ctypes.c_void_p()
                    if _call(listing, 4, (ctypes.c_int, ctypes.POINTER(ctypes.c_void_p)), index, ctypes.byref(control)) != 0:
                        continue
                    try:
                        name = self._session_of(control, pid)
                        if name:
                            names.append(name)
                    finally:
                        _release(control)
            finally:
                _release(listing)
        finally:
            _release(manager)
        return names

    def _session_of(self, control, pid):
        control2 = _ask(control, self.control2_id)
        if not control2:
            return None
        try:
            owner = wintypes.DWORD()
            if _call(control2, 14, (ctypes.POINTER(wintypes.DWORD),), ctypes.byref(owner)) != 0 or owner.value != pid:
                return None
            text = ctypes.c_void_p()
            name = "a session"
            if _call(control2, 13, (ctypes.POINTER(ctypes.c_void_p),), ctypes.byref(text)) == 0 and text:
                name = ctypes.wstring_at(text)
                ole32.CoTaskMemFree(text)
            if name not in self.meters:
                self.meters[name] = _ask(control2, self.meter_id)
            return name
        finally:
            _release(control2)

    def loudest(self):
        """The loudest peak just now over every session seen so far, 0.0 (silent) to 1.0."""
        loudest = 0.0
        for meter in self.meters.values():
            peak = ctypes.c_float()
            if meter and _call(meter, 3, (ctypes.POINTER(ctypes.c_float),), ctypes.byref(peak)) == 0:
                loudest = max(loudest, peak.value)
        return loudest


# ---------------------------------------------------------------------------------------------
# The guard

def guard(pid, program, limit_seconds, sound_allowed, note, ready, check=None):
    """Stays beside a hidden game until it ends, and ends it at once if it does what a hidden run
    must never do: play sound when the run was to be silent, change the display mode, put a
    window on the real desktop, or outlive its time limit. A copy of itself that the game starts
    is watched as the game. note(text) takes each thing worth writing down; ready() is called
    once the guard watches, which is when the game may be let go; check(), if given, is asked
    five times a second for a further reason to end the game (a sentence part, or None).

    Returns a short reason if the guard ended the game, or None if the game closed or was
    closed by someone else."""
    process = open_process(pid)
    if not process:
        note("The game (pid %d) was already gone when the guard came to it." % pid)
        ready()
        return None
    try:
        sound = Sound()
    except Problem as problem:
        # Without a look at the sound a silent run can't be vouched for, so there is no run.
        note("The guard can't watch the sound: %s The game is ended before it starts." % problem)
        end_process(process)
        ready()
        return "the sound couldn't be watched"
    mode_before = display_mode()
    cage_before = pointer_cage()
    helpers_before = keyboard_helpers()
    note("Before the game runs: display %s, pointer cage %s, keyboard helpers %s, in front: %s."
         % (mode_before, cage_before, helpers_before, front_program()[1] or "nothing"))
    ready()

    began = time.monotonic()
    reason = None
    watched = {pid: process}
    sessions_seen = set()
    loudest = 0.0
    last_slow = 0.0
    while True:
        now = time.monotonic()
        slow = now - last_slow >= 0.2
        alive = [one for one, handle in watched.items() if running(handle)]
        if slow or not alive:
            # A copy of itself that the game started belongs to the run.
            for other, parent, name in processes():
                if name.lower() == program.lower() and parent in watched and other not in watched:
                    handle = open_process(other)
                    if handle:
                        watched[other] = handle
                        alive.append(other)
                        note("%.1f s: the game started another copy of itself (pid %d); the guard watches it too." % (now - began, other))
        if not alive:
            break
        for one in alive:
            for name in sound.sessions(one):
                if name not in sessions_seen:
                    sessions_seen.add(name)
                    note("%.1f s: the game opened an audio session (%s)." % (now - began, name))
        peak = sound.loudest()
        if peak > loudest:
            loudest = peak
        if sessions_seen and not sound_allowed:
            reason = "it opened a sound device in a run that was to be silent"
            break
        if slow:
            last_slow = now
            mode = display_mode()
            if mode != mode_before:
                reason = "the display mode changed from %s to %s" % (mode_before, mode)
                break
            if any(windows_here(one) for one in alive):
                reason = "it has a window on the real desktop"
                break
            if front_program()[0] in alive:
                reason = "it is the program in front on the real desktop"
                break
            if now - began > limit_seconds:
                reason = "its time limit of %d s ran out" % limit_seconds
                break
            if check:
                reason = check()
                if reason:
                    break
        time.sleep(0.02)

    if reason:
        note("%.1f s: THE GUARD ENDS THE GAME: %s." % (time.monotonic() - began, reason))
        for handle in watched.values():
            if running(handle):
                end_process(handle)
    else:
        note("%.1f s: the game is gone, not ended by the guard (exit code %d)." % (time.monotonic() - began, exit_code(process)))
    for handle in watched.values():
        kernel32.CloseHandle(handle)
    time.sleep(0.5)

    # What is left behind, and putting right what can be.
    note("The game's sound: %s; loudest peak the mixer saw: %.4f of full scale."
         % ("%d audio session(s)" % len(sessions_seen) if sessions_seen else "no audio session at any time", loudest))
    mode_after = display_mode()
    if mode_after != mode_before:
        fixed = restore_display_mode()
        note("DISPLAY MODE LEFT CHANGED: %s, was %s. Asked Windows for its own mode back: %s; now %s."
             % (mode_after, mode_before, "done" if fixed else "refused", display_mode()))
    else:
        note("Display mode as before: %s." % (mode_after,))
    cage_after = pointer_cage()
    if cage_after != cage_before:
        free_pointer()
        note("POINTER CAGE LEFT CHANGED: %s, was %s. Freed; now %s." % (cage_after, cage_before, pointer_cage()))
    else:
        note("Pointer cage as before.")
    helpers_after = keyboard_helpers()
    if helpers_after != helpers_before:
        # The game takes the hotkeys of Sticky Keys, Filter Keys and Toggle Keys away while it runs
        # and gives them back as it closes; one that crashed or was ended never does.
        helpers_now = restore_keyboard_helpers(helpers_before)
        if helpers_now == helpers_before:
            note("Keyboard helpers (Sticky Keys, Filter Keys, Toggle Keys) were left changed by the game, %s, and are put back: %s."
                 % (helpers_after, helpers_now))
        else:
            note("KEYBOARD HELPERS LEFT CHANGED AND NOT PUT BACK: %s now, were %s. Look at it." % (helpers_now, helpers_before))
    else:
        note("Keyboard helpers (Sticky Keys, Filter Keys, Toggle Keys) as before.")
    return reason
