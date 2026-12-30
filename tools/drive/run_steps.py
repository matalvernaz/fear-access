"""Runs a list of drive.py commands against a hidden game and writes everything into a report: each command's output,
the game's processor use between commands, who is in front on the real desktop, and when the session last had real
input. It always ends by closing the game and saying what state things are left in.

Usage: run_steps.py <report file> [--list <file>] [--profile <folder>] [--uncommitted-build] [<step> ...]
       run_steps.py <report file> --judge <a kept log of the mod> --list <file>

A step is one drive.py command line in one argument ("keys down enter", "boot --hidden --limit 200"), or one of:
  sleep:<seconds>     wait, then say the game's processor use over that time
  gpu                 the game's share of the graphics processor, from Windows' own counters (takes a few seconds)
  log:<pattern>       the lines of the mod's log (this run's) that match
  mark                remember the view as it is now (asks "where")
  off:<yaw>,<pitch>   turn the view to the remembered one plus so many degrees (yaw to the right, pitch down)
  until:<most>:<pattern>:<step>;<step>...   do those drive.py commands, again and again, <most> times at most, until
                      the mod's log has a new line that matches; it fails if none ever does
                      (the pattern can hold no colon: write a dot where the line has one)
  expect:<pattern>    this run's log must have a line that matches
  absent:<pattern>    this run's log must have no line that matches
  count:<n>:<pattern> this run's log must have exactly n lines that match
  order:<first>::<then>   this run's log must have a line that matches <first>, and no line that matches <then>
                      before the first such line
  moved:<degrees>     the view must now be at least so many degrees from the remembered one, round or up and down
  still:<degrees>     the view must now be within so many degrees of the remembered one
A step that fails ends the run: the steps after it are left out and the game is closed. A step that may fail without
ending the run begins with a question mark ("?wait \"some line\" --timeout 5"). The checks (expect, absent, count
and order on the log, moved and still on the view) never end the run: each says whether it held, the report ends with
how many held, and the exit code is 1 if any didn't or a step failed.

--list reads the steps from a file, one for each line; empty lines and lines that begin with # are left out. The lists
of the checks run so far are in tools/drive/checks.
--profile puts a copy of the given folder in the place of the test copy of the documents folder before the first step
and again after the game is closed, so every list starts from the same profile, quick save, settings and said tips,
and leaves them so. The folder must be a kept copy of the test folder (it has the test folder's marker file).
--uncommitted-build lets a list's start or boot step take a build made from source with uncommitted changes.
--judge runs no game: only the list's expect, absent, count and order lines are tried, on the kept log given. It is how a
list's checks are tried on the log of a run that went well before they are trusted.

The patterns are Python's regular expressions, looked for anywhere in a line. Nothing here sends a key by itself:
drive.py does, and only into a hidden run.
"""
import ctypes
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
from ctypes import wintypes

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hidden_game
import unseen

DRIVE = [sys.executable, "-I", os.path.join(HERE, "drive.py")]
GAME = hidden_game.folder()
DOCUMENTS = os.path.join(os.environ.get("PUBLIC", r"C:\Users\Public"), "Documents", "Monolith Productions")
TESTS = os.path.join(DOCUMENTS, "FEAR.claude-test")
MARKER = "claude-test-folder.txt"
CHECKS = ("expect:", "absent:", "count:", "order:")

arguments = sys.argv[1:]
if not arguments or arguments[0].startswith("--"):
    raise SystemExit(__doc__)
report_path = arguments.pop(0)
steps = []
profile = None
judged = None
uncommitted = False
while arguments:
    argument = arguments.pop(0)
    if argument == "--list":
        with open(arguments.pop(0), encoding="utf-8") as list_file:
            steps += [line.strip() for line in list_file if line.strip() and not line.lstrip().startswith("#")]
    elif argument == "--profile":
        profile = os.path.abspath(arguments.pop(0))
    elif argument == "--judge":
        judged = arguments.pop(0)
    elif argument == "--uncommitted-build":
        uncommitted = True
    else:
        steps.append(argument)

began = time.monotonic()
out = open(report_path, "w", encoding="utf-8", errors="replace")

kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.GetProcessTimes.argtypes = [wintypes.HANDLE] + [ctypes.POINTER(wintypes.FILETIME)] * 4
kernel32.GetTickCount.restype = wintypes.DWORD
user32 = ctypes.WinDLL("user32", use_last_error=True)


class LASTINPUTINFO(ctypes.Structure):
    _fields_ = [("cbSize", wintypes.UINT), ("dwTime", wintypes.DWORD)]


def say(text=""):
    out.write("%6.1f  %s\n" % (time.monotonic() - began, text))
    out.flush()


def real_input_age():
    """Seconds since the session last had real keyboard or mouse input."""
    info = LASTINPUTINFO()
    info.cbSize = ctypes.sizeof(LASTINPUTINFO)
    user32.GetLastInputInfo(ctypes.byref(info))
    return ((kernel32.GetTickCount() - info.dwTime) & 0xFFFFFFFF) / 1000.0


def game_pids():
    return [pid for pid, _, name in unseen.processes() if name.lower() == "fear.exe"]


def cpu_seconds(pid):
    process = unseen.open_process(pid)
    if not process:
        return None
    try:
        times = [wintypes.FILETIME() for _ in range(4)]
        if not kernel32.GetProcessTimes(process, *[ctypes.byref(t) for t in times]):
            return None
        return sum((t.dwHighDateTime << 32 | t.dwLowDateTime) for t in times[2:]) / 1e7
    finally:
        kernel32.CloseHandle(process)


last_cpu = None    # (pid, processor seconds, when)


def processor_note():
    """The game's processor use since the last time this was asked."""
    global last_cpu
    pids = game_pids()
    if not pids:
        last_cpu = None
        return "no F.E.A.R. process"
    now = (pids[0], cpu_seconds(pids[0]), time.monotonic())
    note = "F.E.A.R. runs (pid %d)" % pids[0]
    if last_cpu and last_cpu[0] == now[0] and last_cpu[1] is not None and now[1] is not None and now[2] > last_cpu[2] + 0.2:
        note += ", %.0f%% of one processor core over the last %.1f s" % ((now[1] - last_cpu[1]) / (now[2] - last_cpu[2]) * 100.0, now[2] - last_cpu[2])
    last_cpu = now
    return note


def around():
    say("    [%s; in front on the real desktop: %s; last real input %.0f s ago]"
        % (processor_note(), unseen.front_program()[1] or "nothing", real_input_age()))


last_output = ""


def run(command, timeout=300):
    global last_output
    result = subprocess.run(DRIVE + command, capture_output=True, text=True, errors="replace", timeout=timeout,
                            creationflags=0x08000000)
    last_output = result.stdout + result.stderr
    say("$ drive.py " + " ".join(command) + "   (exit %d)" % result.returncode)
    for line in last_output.splitlines():
        say("    " + line)
    return result.returncode


marked = None    # (yaw, pitch) of the view when "mark" was asked


def mark():
    global marked
    if run(["where"]) != 0:
        return 1
    found = re.search(r"yaw (-?[\d.]+), pitch (-?[\d.]+)", last_output)
    if not found:
        say("mark: no view in that answer")
        return 1
    marked = (float(found.group(1)), float(found.group(2)))
    say("marked the view: yaw %.1f, pitch %.1f" % marked)
    return 0


def off(text):
    if marked is None:
        say("off: nothing is marked")
        return 1
    yaw, pitch = (float(part) for part in text.split(","))
    return run(["face", "--", "%.2f" % (marked[0] + yaw), "%.2f" % (marked[1] + pitch)])


def gpu():
    pids = game_pids()
    if not pids:
        say("gpu: no F.E.A.R. process")
        return
    script = ("$s = (Get-Counter '\\GPU Engine(pid_%d_*)\\Utilization Percentage' -SampleInterval 2 -MaxSamples 1 -ErrorAction Stop).CounterSamples; "
              "$t = ($s | Measure-Object CookedValue -Sum).Sum; "
              "'{0:N1} percent in total over {1} engines; the busiest: {2}' -f $t, $s.Count, (($s | Sort-Object CookedValue -Descending | Select-Object -First 2 | "
              "ForEach-Object { '{0:N1} {1}' -f $_.CookedValue, ($_.InstanceName -replace '.*engtype_', '') }) -join ', ')") % pids[0]
    try:
        result = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", script], capture_output=True, text=True,
                                errors="replace", timeout=40, creationflags=0x08000000)
        say("gpu: the game's share of the graphics processor: " + (result.stdout.strip() or result.stderr.strip()[:300]))
    except subprocess.TimeoutExpired:
        say("gpu: Windows' counters didn't answer in time")


log_path = judged or os.path.join(GAME, "scripts", "fear_access.log")


def read_log():
    try:
        with open(log_path, encoding="utf-8", errors="replace") as f:
            return f.read().splitlines()
    except OSError as error:
        say("log: can't be read: %s" % error)
        return []


def log_lines(pattern):
    lines = read_log()
    found = [line for line in lines if re.search(pattern, line)]
    say("log: %d of %d lines match %s" % (len(found), len(lines), pattern))
    for line in found[-80:]:
        say("    " + line[:700])


def until(text):
    most, pattern, commands = text.split(":", 2)
    had = len(read_log())
    for round_number in range(1, int(most) + 1):
        for command in commands.split(";"):
            if run(shlex.split(command)) != 0:
                return 1
        time.sleep(0.6)
        found = [line for line in read_log()[had:] if re.search(pattern, line)]
        if found:
            say("until: after %d round(s) the log has: %s" % (round_number, found[0][:300]))
            return 0
        say("until: round %d, and no new line matches %s yet" % (round_number, pattern))
    say("until: no line matched %s in %s rounds" % (pattern, most))
    return 1


held = 0
failed = []    # the checks that didn't hold, and any step that ended the run


def check(step):
    """One of the four checks on the log. Says whether it held; never ends the run."""
    global held
    kind, rest = step.split(":", 1)
    wanted = None
    if kind == "count":
        wanted, rest = rest.split(":", 1)
    lines = read_log()
    if kind == "order":
        first, then = rest.split("::", 1)
        where = next((index for index, line in enumerate(lines) if re.search(first, line)), None)
        early = [] if where is None else [line for line in lines[:where] if re.search(then, line)]
        good = where is not None and not early
        say("%s order: %s, and before it no %s%s" % ("held  " if good else "NOT SO", first, then, "" if where is not None else " (no line matches the first)"))
        for line in early[:3]:
            say("    " + line[:400])
        if good:
            held += 1
        else:
            failed.append(step)
        return
    found = [line for line in lines if re.search(rest, line)]
    if kind == "expect":
        good = bool(found)
        shown = found[:1]
    elif kind == "absent":
        good = not found
        shown = found[:3]
    else:
        good = len(found) == int(wanted)
        shown = [] if good else found[:6]
    if good:
        held += 1
    else:
        failed.append(step)
    say("%s %s: %s%s" % ("held  " if good else "NOT SO", kind, rest, "" if wanted is None else " (wanted %s, found %d)" % (wanted, len(found))))
    for line in shown:
        say("    " + line[:400])


def view_check(step):
    """Whether the view has moved from the remembered one (moved) or stayed with it (still). Never ends the run."""
    global held
    kind, amount = step.split(":", 1)
    found = None
    if marked is not None and run(["where"]) == 0:
        found = re.search(r"yaw (-?[\d.]+), pitch (-?[\d.]+)", last_output)
    if not found:
        say("NOT SO %s: %s (no view to compare: nothing is marked, or \"where\" gave none)" % (kind, amount))
        failed.append(step)
        return
    round_about = abs((float(found.group(1)) - marked[0] + 180.0) % 360.0 - 180.0)
    up_and_down = abs(float(found.group(2)) - marked[1])
    change = max(round_about, up_and_down)
    good = change >= float(amount) if kind == "moved" else change <= float(amount)
    say("%s %s: %s degrees; the view is %.2f degrees round and %.2f up or down from the remembered one"
        % ("held  " if good else "NOT SO", kind, amount, round_about, up_and_down))
    if good:
        held += 1
    else:
        failed.append(step)


def fresh_profile(when):
    """Puts a copy of the kept test folder in the place of the test copy of the documents folder."""
    if not os.path.isfile(os.path.join(profile, MARKER)):
        raise SystemExit("%s has no %s, so it is no kept copy of the test folder." % (profile, MARKER))
    if game_pids():
        raise SystemExit("F.E.A.R. runs, so the test folder is left alone.")
    there = sorted(os.listdir(DOCUMENTS))
    if "FEAR.own-keep" in there or "FEAR" not in there:
        raise SystemExit("The documents folder isn't at rest (%s): a test run was cut short. Run drive.py swap-out first." % ", ".join(there))
    if os.path.isdir(TESTS):
        if not os.path.isfile(os.path.join(TESTS, MARKER)):
            raise SystemExit("%s has no %s; it is left alone." % (TESTS, MARKER))
        shutil.rmtree(TESTS)
    shutil.copytree(profile, TESTS)
    say("the test folder is a fresh copy of %s (%s)" % (profile, when))


def started(step):
    """A start or boot step, with --uncommitted-build added if this run was told so."""
    words = shlex.split(step)
    if uncommitted and words and words[0] in ("start", "boot") and "--uncommitted-build" not in words:
        words.append("--uncommitted-build")
    return words


if judged:
    say("judging the kept log %s by the checks of the list; no game is run" % judged)
    for step in steps:
        if step.startswith(CHECKS):
            check(step)
    say("CHECKS: %d held, %d did not" % (held, len(failed)))
    out.close()
    raise SystemExit(1 if failed else 0)

say("in front before: %s; display %s; last real input %.0f s ago" % (unseen.front_program()[1] or "nothing", unseen.display_mode(), real_input_age()))
try:
    if profile:
        fresh_profile("before the run")
    for step in steps:
        if step.startswith("sleep:"):
            processor_note()
            time.sleep(float(step[6:]))
            say("slept %s s" % step[6:])
        elif step == "gpu":
            gpu()
        elif step.startswith("log:"):
            log_lines(step[4:])
        elif step.startswith(CHECKS):
            check(step)
            continue
        elif step.startswith(("moved:", "still:")):
            view_check(step)
        elif step == "mark" or step.startswith("off:") or step.startswith("until:"):
            if (mark() if step == "mark" else until(step[6:]) if step.startswith("until:") else off(step[4:])) != 0:
                say("THAT STEP FAILED; the rest are left out")
                failed.append(step)
                around()
                break
        else:
            may_fail = step.startswith("?")
            code = run(started(step[1:] if may_fail else step))
            if code != 0 and not may_fail:
                say("THAT STEP FAILED; the rest are left out")
                failed.append(step)
                around()
                break
        around()
finally:
    if game_pids():
        run(["state"])
        run(["close", "--timeout", "15"])
    say("in front after: %s; display %s" % (unseen.front_program()[1] or "nothing", unseen.display_mode()))
    say("documents: %s" % sorted(os.listdir(DOCUMENTS)))
    say("F.E.A.R. processes left: %s; speech helpers: %s" % (game_pids(), [p for p, _, n in unseen.processes() if n.lower() == "fear_access_speech.exe"]))
    try:
        kept = os.path.splitext(report_path)[0] + "_mod_log.txt"
        shutil.copy2(log_path, kept)
        say("the mod's log of this run is kept as %s" % kept)
    except OSError as error:
        say("the mod's log couldn't be kept: %s" % error)
    if profile:
        try:
            fresh_profile("after the run")
        except SystemExit as stop:
            say("the test folder was NOT made fresh again: %s" % stop)
            failed.append("the test folder afterwards")
    say("CHECKS: %d held, %d did not%s" % (held, len(failed), "" if not failed else ": " + "; ".join(failed)))
    say("DONE")
    out.close()
sys.exit(1 if failed else 0)
