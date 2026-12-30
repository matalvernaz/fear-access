"""Runs the kept check lists (tools/drive/checks) one after another against a hidden game, each from a fresh copy of
the kept test folder, and says for each how many of its checks held.

Usage: run_checks.py <folder for the reports> --profile <kept copy of the test folder> [--uncommitted-build] [name ...]

With no names, every list in tools/drive/checks is run, in the order of their names. Each list gets a report
(<name>.txt) and the mod's log of its run (<name>_mod_log.txt) in the folder given; summary.txt there has one line for
each list. The exit code is 0 only if every check of every list held.

A list is a run of the game nobody sees or hears: run_steps.py's header says what a list may hold, drive.py's what a
hidden run is. What a list proves is what the mod's log says the mod did: nothing is heard, and the copy of the game
that runs is not the player's own.
"""
import ctypes
import glob
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))

arguments = sys.argv[1:]
if not arguments or arguments[0].startswith("--"):
    raise SystemExit(__doc__)
folder = os.path.abspath(arguments.pop(0))
profile = None
passed_on = []
names = []
while arguments:
    argument = arguments.pop(0)
    if argument == "--profile":
        profile = arguments.pop(0)
    elif argument == "--uncommitted-build":
        passed_on.append(argument)
    else:
        names.append(argument)
if not profile:
    raise SystemExit("Give --profile, the kept copy of the test folder that every list starts from.")
if not names:
    names = sorted(os.path.splitext(os.path.basename(path))[0] for path in glob.glob(os.path.join(HERE, "checks", "*.txt")))
os.makedirs(folder, exist_ok=True)


def on_battery():
    """Whether the PC runs on its battery now."""
    class Status(ctypes.Structure):
        _fields_ = [("line", ctypes.c_ubyte), ("flag", ctypes.c_ubyte), ("percent", ctypes.c_ubyte), ("saver", ctypes.c_ubyte),
                    ("seconds_left", ctypes.c_ulong), ("seconds_full", ctypes.c_ulong)]
    status = Status()
    return bool(ctypes.windll.kernel32.GetSystemPowerStatus(ctypes.byref(status))) and status.line == 0


every_one_held = True
summary = []
if on_battery():
    # Seen on Dec 29: lists a fifth slower, one wait missed by a moment, and a game that took over 15 s to close.
    summary.append("The PC is on battery: runs are slower, and a step can run out of time when Windows begins its screen-off "
                   "standby (System log, Kernel-Power 506 and 507). Look there before blaming the mod.")
    print(summary[-1], flush=True)
for name in names:
    report = os.path.join(folder, name + ".txt")
    began = time.monotonic()
    code = subprocess.run([sys.executable, "-I", os.path.join(HERE, "run_steps.py"), report, "--list", os.path.join(HERE, "checks", name + ".txt"),
                           "--profile", profile] + passed_on, creationflags=0x08000000).returncode
    result = "no result line in its report"
    try:
        with open(report, encoding="utf-8", errors="replace") as report_file:
            for line in report_file:
                found = re.search(r"CHECKS: (.*)", line)
                if found:
                    result = found.group(1)
    except OSError as error:
        result = "its report can't be read: %s" % error
    every_one_held = every_one_held and code == 0
    summary.append("%s: %s (%.0f s)" % (name, result, time.monotonic() - began))
    print(summary[-1], flush=True)
    with open(os.path.join(folder, "summary.txt"), "w", encoding="utf-8") as summary_file:
        summary_file.write("\n".join(summary) + "\n")
    time.sleep(3)
summary.append("EVERY CHECK HELD" if every_one_held else "NOT EVERY CHECK HELD")
print(summary[-1], flush=True)
with open(os.path.join(folder, "summary.txt"), "w", encoding="utf-8") as summary_file:
    summary_file.write("\n".join(summary) + "\n")
sys.exit(0 if every_one_held else 1)
