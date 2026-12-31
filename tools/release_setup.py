# release_setup.py makes a release: it builds the setup of the latest commit, checks it, and publishes it on GitHub, where every setup already out there looks for it (tools/newest.py, installer/fear_access.iss). There is one release at a time: the older ones are removed once the new one is up and has been fetched back.
#
# What it does, stopping at the first thing that is wrong:
#   1. Refuses unless nothing in the checkout is uncommitted, its commit is the one on GitHub (origin/main), the signing key fits the public one in the repository, and the build number is larger than the newest release's.
#   2. Builds everything (build.cmd), makes the sound cues and the level tables afresh, and checks the plugin says it was built from this commit.
#   3. Sets the build aside in dist\builds\<version>_<build number>_<commit> with a SHA256SUMS.txt, its symbols in a folder of their own there, and checks that no file to be published names the folders of whoever built it.
#   4. Builds the setup and its test twin from that folder (tools/make_installer.py).
#   5. Runs the helper's tests (tools/test_setup_helper.py) and the setup's tests (tools/test_installer.py) on the setup and on its twin: at the same time where they don't get in each other's way, then one after another those that run a program named FEAR.exe.
#   6. Goes through the twin's wizard page by page through UI Automation (tools/walk_wizard.py), if there is a Python with comtypes to do it with.
#   7. Has Windows Defender look at the programs, the setup and its twin.
#   8. Writes into the text file beside the setup how it was checked, signs the description of the build, publishes all of it as a GitHub release, fetches it back from the public address and compares, and removes the older releases.
#   9. Has a setup that carries an older build look for a newer one: it must find the release, fetch it and hand over to it.
#  10. If a folder is given for it, puts the setup there too, in place of the one that is there, and asks the copy, from where it now is, what it sees.
# Everything that could put a window on the screen runs on a desktop of its own that nobody sees. Nothing here runs the game, installs into the real game, or runs GOG's setup.
#
# Usage: python -I tools/release_setup.py [--signing-key <file>] [--worlds <Worlds/Release folder>] [--folder <folder>] [--gog-setup <GOG's setup exe>] [--game <game folder>] [--walk-python <python.exe that has comtypes>] [--work <folder>] [--no-publish] [--skip-build]
#        python -I tools/release_setup.py --status
#        python -I tools/release_setup.py --copy
# What is the same for every release from one computer can stand in private\release.json instead, a folder that is never part of this repository: {"signing_key": "...", "worlds": "...", "folder": "...", "gog_setup": "...", "game": "...", "walk_python": "..."}. What is given on the command line comes first.
#   signing key: the private half of installer\setup_update.ispublickey, made with Inno Setup's ISSigTool. Setups fetch nothing that isn't signed with it.
#   worlds: the game's level files (*.World00p, taken out of FEAR.Arch00 with tools/arch.py), for the scanner's name tables.
#   folder: a folder that gets the newest setup too, for example the one GOG's setup files are kept in. None if not given.
#   gog-setup: GOG's setup of the game, which is only looked at. The one setup_f.e.a.r*.exe in the folder above, if not given.
#   game: an installed game the tests may read two small text files from. The one GOG's setup recorded in the registry, if not given.
#   walk-python: a Python that has comtypes, for the wizard walk; this Python if it has it. Without one the walk is left out and the text file says so.
# --no-publish does everything but steps 8 to 10. --skip-build takes build\ as it is, which must still say it was built from this commit.
# --status changes nothing: it says whether the newest release carries the latest commit, and if not, whether anything a setup is made from has changed since the commit it does carry (a commit that only changes notes or tests needs no new release). It ends with 0 if the release is as good as the latest, 1 if it is behind or there is none, 2 if that can't be told. --copy only puts the newest release into the folder, for when that was left out.
# Needs Windows, the rights to install (the setups ask Windows for an administrator's rights by themselves), Zig, Inno Setup 6, and the GitHub CLI, logged in.

import argparse
import concurrent.futures
import ctypes
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request
import winreg
from ctypes import wintypes

TOOLS = os.path.dirname(os.path.abspath(__file__))
CHECKOUT = os.path.dirname(TOOLS)
# This tool is run with -I, which leaves its own folder out of where Python looks; its neighbours are wanted.
sys.path.insert(0, TOOLS)
import build_stamp  # noqa: E402
import make_installer  # noqa: E402
import newest  # noqa: E402
import test_installer  # noqa: E402

DESKTOP = "fear-access-release"
OWN_SETTINGS = os.path.join(CHECKOUT, "private", "release.json")
GOG_KEY = "SOFTWARE\\GOG.com\\Games\\1423058413"
# What a setup is made from. A commit that changes none of these gives the same setup again, but for the commit it names.
CARRIED = ["src", "installer", "sounds", "LICENSE", "NOTICE.md", "build.cmd", "tools/build_stamp.py", "tools/make_installer.py", "tools/make_level_names.py", "tools/make_sounds.py", "tools/newest.py", "tools/strip_debug_info.py", "tools/world.py"]
SYMBOLS = ["fear_access.pdb", "fear_access_speech.pdb", "fear_access_wizard_helper.pdb"]
RELEASED = [newest.SETUP, newest.SETUP_TEXT, newest.DESCRIPTION, newest.SIGNATURE]


def say(text):
	print(text, flush=True)


def stop(text):
	raise SystemExit("STOPPED: " + text)


def git(*arguments):
	result = subprocess.run(["git", "-C", CHECKOUT] + list(arguments), capture_output=True, text=True)
	return result.returncode, result.stdout.rstrip()


def github(*arguments):
	# The GitHub CLI, on this project's repository.
	try:
		result = subprocess.run(["gh"] + list(arguments) + ["--repo", newest.REPOSITORY], capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL, timeout=600)
	except (OSError, subprocess.TimeoutExpired) as problem:
		return 1, str(problem)
	return result.returncode, (result.stdout if result.returncode == 0 else result.stdout + " " + result.stderr).strip()


def tail(path, lines=15):
	try:
		with open(path, "r", encoding="utf-8", errors="replace") as source:
			return "".join(source.readlines()[-lines:]).rstrip()
	except OSError:
		return "(no output was written)"


def logged(command, log, timeout=3600):
	# Runs a command with everything it prints in a file. Returns its exit code.
	with open(log, "w", encoding="utf-8", errors="replace") as target:
		return subprocess.run(command, cwd=CHECKOUT, stdout=target, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, timeout=timeout).returncode


class STARTUPINFOW(ctypes.Structure):
	_fields_ = [
		("cb", wintypes.DWORD), ("lpReserved", wintypes.LPWSTR), ("lpDesktop", wintypes.LPWSTR), ("lpTitle", wintypes.LPWSTR),
		("dwX", wintypes.DWORD), ("dwY", wintypes.DWORD), ("dwXSize", wintypes.DWORD), ("dwYSize", wintypes.DWORD),
		("dwXCountChars", wintypes.DWORD), ("dwYCountChars", wintypes.DWORD), ("dwFillAttribute", wintypes.DWORD), ("dwFlags", wintypes.DWORD),
		("wShowWindow", wintypes.WORD), ("cbReserved2", wintypes.WORD), ("lpReserved2", ctypes.c_void_p),
		("hStdInput", wintypes.HANDLE), ("hStdOutput", wintypes.HANDLE), ("hStdError", wintypes.HANDLE),
	]


class PROCESS_INFORMATION(ctypes.Structure):
	_fields_ = [("hProcess", wintypes.HANDLE), ("hThread", wintypes.HANDLE), ("dwProcessId", wintypes.DWORD), ("dwThreadId", wintypes.DWORD)]


class SHELLEXECUTEINFOW(ctypes.Structure):
	_fields_ = [
		("cbSize", wintypes.DWORD), ("fMask", wintypes.ULONG), ("hwnd", wintypes.HWND), ("lpVerb", wintypes.LPCWSTR), ("lpFile", wintypes.LPCWSTR),
		("lpParameters", wintypes.LPCWSTR), ("lpDirectory", wintypes.LPCWSTR), ("nShow", ctypes.c_int), ("hInstApp", wintypes.HINSTANCE),
		("lpIDList", ctypes.c_void_p), ("lpClass", wintypes.LPCWSTR), ("hkeyClass", wintypes.HKEY), ("dwHotKey", wintypes.DWORD),
		("hIconOrMonitor", wintypes.HANDLE), ("hProcess", wintypes.HANDLE),
	]


def wait_for_process(kernel32, process, timeout):
	# The exit code of the process once it has ended, or None if it had to be ended after the timeout.
	kernel32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
	kernel32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
	kernel32.TerminateProcess.argtypes = [wintypes.HANDLE, wintypes.UINT]
	kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
	try:
		wait_timeout = 0x102
		if kernel32.WaitForSingleObject(process, int(timeout * 1000)) == wait_timeout:
			kernel32.TerminateProcess(process, 99)
			return None
		code = wintypes.DWORD()
		kernel32.GetExitCodeProcess(process, ctypes.byref(code))
		return code.value
	finally:
		kernel32.CloseHandle(process)


def unseen(command, timeout):
	# Runs the command on a desktop of its own that nobody sees, and waits for it. No window that it or anything it starts makes can come up in front of whoever is at the computer, and a screen reader says nothing of them. The command gets no output of its own there, so it has to write what it has to say into a file.
	user32 = ctypes.WinDLL("user32", use_last_error=True)
	kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
	user32.CreateDesktopW.restype = wintypes.HANDLE
	user32.CreateDesktopW.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
	user32.CloseDesktop.argtypes = [wintypes.HANDLE]
	kernel32.CreateProcessW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.BOOL, wintypes.DWORD, ctypes.c_void_p, wintypes.LPCWSTR, ctypes.POINTER(STARTUPINFOW), ctypes.POINTER(PROCESS_INFORMATION)]
	# Below the usual priority, which what it starts takes over: somebody may be using the computer.
	generic_all, create_no_window, below_normal = 0x10000000, 0x08000000, 0x00004000
	# A new desktop for every run: one that a run with an administrator's rights made might not open for a run without them.
	name = f"{DESKTOP}-{os.getpid()}-{time.monotonic_ns()}"
	desktop = user32.CreateDesktopW(name, None, None, 0, generic_all, None)
	if not desktop:
		raise ctypes.WinError(ctypes.get_last_error())
	try:
		info = STARTUPINFOW()
		info.cb = ctypes.sizeof(info)
		info.lpDesktop = "WinSta0\\" + name
		started = PROCESS_INFORMATION()
		buffer = ctypes.create_unicode_buffer(subprocess.list2cmdline(command))
		if not kernel32.CreateProcessW(None, buffer, None, None, False, create_no_window | below_normal, None, CHECKOUT, ctypes.byref(info), ctypes.byref(started)):
			raise ctypes.WinError(ctypes.get_last_error())
		kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
		kernel32.CloseHandle(started.hThread)
		return wait_for_process(kernel32, started.hProcess, timeout)
	finally:
		user32.CloseDesktop(desktop)


def unseen_as_administrator(command, timeout):
	# The same with an administrator's rights, which a program needs before it may read and work the windows of a setup that has them. This tool starts itself again with those rights (Windows may ask for leave), and that copy does the running. Returns the exit code, None after the timeout, or "refused" if Windows didn't give the rights.
	shell32 = ctypes.WinDLL("shell32", use_last_error=True)
	kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
	shell32.ShellExecuteExW.argtypes = [ctypes.POINTER(SHELLEXECUTEINFOW)]
	shell32.ShellExecuteExW.restype = wintypes.BOOL
	keep_process, no_wait_needed, no_windows, hidden = 0x40, 0x100, 0x400, 0
	info = SHELLEXECUTEINFOW()
	info.cbSize = ctypes.sizeof(info)
	info.fMask = keep_process | no_wait_needed | no_windows
	info.lpVerb = "runas"
	info.lpFile = sys.executable
	info.lpParameters = subprocess.list2cmdline(["-I", os.path.abspath(__file__), "--unseen", str(timeout), "--"] + command)
	info.lpDirectory = CHECKOUT
	info.nShow = hidden
	if not shell32.ShellExecuteExW(ctypes.byref(info)) or not info.hProcess:
		return "refused"
	code = wait_for_process(kernel32, info.hProcess, timeout + 60)
	return None if code == 99 else code


def defender(path):
	# What Windows Defender makes of a file: "clean", "threat", or "not looked at" with the reason.
	scanner = os.path.join(os.environ.get("ProgramFiles", "C:\\Program Files"), "Windows Defender", "MpCmdRun.exe")
	if not os.path.isfile(scanner):
		return "not looked at", "Windows Defender's command line tool isn't on this computer"
	result = subprocess.run([scanner, "-Scan", "-ScanType", "3", "-File", path, "-DisableRemediation"], capture_output=True, text=True, errors="replace", timeout=900)
	words = " ".join((result.stdout + " " + result.stderr).split())
	if result.returncode == 0 and "found no threats" in words:
		return "clean", words
	if result.returncode == 2 and "found" in words and "threats" in words and "no threats" not in words:
		return "threat", words
	return "not looked at", words or f"its exit code was {result.returncode}"


def network_name(path):
	# A path on a network drive as its network name (\\server\share\...). A program with an administrator's rights doesn't see the drive letters of network drives, and the setups under test are such programs. Any other path comes back as it was given.
	path = os.path.abspath(path)
	drive = os.path.splitdrive(path)[0]
	if len(drive) != 2 or drive[1] != ":":
		return path
	mpr = ctypes.WinDLL("mpr", use_last_error=True)
	mpr.WNetGetConnectionW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
	mpr.WNetGetConnectionW.restype = wintypes.DWORD
	size = wintypes.DWORD(2048)
	buffer = ctypes.create_unicode_buffer(size.value)
	if mpr.WNetGetConnectionW(drive, buffer, ctypes.byref(size)) != 0 or not buffer.value.startswith("\\\\"):
		return path
	return buffer.value.rstrip("\\") + path[2:]


def recorded_game():
	try:
		with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, GOG_KEY, 0, winreg.KEY_READ | winreg.KEY_WOW64_32KEY) as key:
			return winreg.QueryValueEx(key, "path")[0].rstrip("\\")
	except OSError:
		return None


def has_comtypes(python):
	try:
		return subprocess.run([python, "-c", "import comtypes.client"], capture_output=True, timeout=120).returncode == 0
	except (OSError, subprocess.TimeoutExpired):
		return False


def test_result(report):
	# What a test tool's report ends in: whether its count line says none failed, that line's words ("<n> checks, none failed"), and the whole text.
	try:
		with open(report, "r", encoding="utf-8", errors="replace") as source:
			text = source.read()
	except OSError:
		return False, "it wrote no report", ""
	found = re.search(r"^(\d+) checks, (\d+) failed\.", text, re.MULTILINE)
	if not found:
		return False, "it didn't get to its count", text
	if found.group(2) != "0":
		return False, f"{found.group(1)} checks, {found.group(2)} failed", text
	return True, f"{found.group(1)} checks, none failed", text


def remove_tree(folder):
	def writable_then_again(function, path, _error):
		os.chmod(path, 0o666)
		function(path)
	shutil.rmtree(folder, onerror=writable_then_again)


def read_check(path):
	with open(path, "r", encoding="utf-8-sig", errors="replace") as source:
		lines = [line.rstrip("\r\n") for line in source]
	return lines, dict(line.split("=", 1) for line in lines[2:] if "=" in line)


def names_builder(path):
	# Whether a file names the folder of whoever is building, or this checkout's, in any of the ways a compiler writes a path. Such a file must not be published.
	with open(path, "rb") as source:
		data = source.read().lower()
	for folder in (os.path.expanduser("~"), CHECKOUT):
		for spelled in (folder, folder.replace("\\", "/"), folder.replace("\\", "\\\\")):
			if spelled.lower().encode("utf-8") in data or spelled.lower().encode("utf-16-le") in data:
				return True
	return False


def fetched(name):
	# A file of the newest release, from the public address and with no credentials, as every setup asks for it. None if there is no such file.
	try:
		with urllib.request.urlopen(newest.ADDRESS + name, timeout=60) as answer:
			return answer.read()
	except urllib.error.HTTPError as problem:
		if problem.code == 404:
			return None
		raise


def newest_release(work):
	# What the newest release says of itself, as name -> value: its description, checked against its signature. None if there is no release.
	description, signature = fetched(newest.DESCRIPTION), fetched(newest.SIGNATURE)
	if description is None or signature is None:
		return None
	os.makedirs(work, exist_ok=True)
	path = os.path.join(work, newest.DESCRIPTION)
	for name, data in ((newest.DESCRIPTION, description), (newest.SIGNATURE, signature)):
		with open(os.path.join(work, name), "wb") as target:
			target.write(data)
	if not newest.signed_with(path, newest.PUBLIC_KEY):
		stop(f"the newest release's description isn't signed with this project's key ({newest.ADDRESS}{newest.DESCRIPTION}).")
	return dict(line.split("=", 1) for line in description.decode("ascii").splitlines() if "=" in line)


def status(folder):
	# Whether the newest release carries the latest commit. Changes nothing. Returns 0 if it is as good as the latest, 1 if it is behind or there is none, 2 if that can't be told.
	code, head = git("rev-parse", "HEAD")
	if code != 0:
		say("This isn't a git checkout, or git isn't there.")
		return 2
	try:
		release = newest_release(os.path.join(CHECKOUT, "dist", "newest"))
	except OSError as problem:
		say(f"GitHub couldn't be asked: {problem}")
		return 2
	if not release:
		say("BEHIND: there is no release. Run this tool without --status to make one.")
		return 1
	called = f"The newest release is {release['version']}, build {release['build']}, commit {release['commit']} of {release['date']}"
	code, full = git("rev-parse", "--verify", "--quiet", release["commit"] + "^{commit}")
	if code != 0:
		say(f"{called}, a commit this checkout doesn't have, so it can't be compared. Is the checkout behind GitHub?")
		result = 2
	elif full == head:
		say(f"{called}, the latest.")
		result = 0
	elif git("merge-base", "--is-ancestor", full, "HEAD")[0] != 0:
		say(f"BEHIND: {called}, which this checkout's history doesn't lead up from. Run this tool without --status.")
		result = 1
	else:
		later = git("rev-list", "--count", f"{full}..HEAD")[1]
		code, changed = git("diff", "--name-only", full, "HEAD", "--", *CARRIED)
		names = changed.splitlines()
		if code != 0:
			say(f"{called}, and what has changed since couldn't be read.")
			result = 2
		elif names:
			say(f"BEHIND: {called}. {later} commits came after it, and they changed {len(names)} of the files a setup is made from ({', '.join(names[:6])}{' and more' if len(names) > 6 else ''}). Run this tool without --status.")
			result = 1
		else:
			say(f"{called}. {later} commits came after it and none changed anything a setup is made from, so it is as good as the latest.")
			result = 0
	if folder:
		there = os.path.join(folder, newest.SETUP)
		if not os.path.isfile(there):
			say(f"There is no {newest.SETUP} in {folder}. --copy puts the newest release there.")
			result = max(result, 1)
		elif make_installer.sha256(there) != release["sha256"]:
			say(f"The {newest.SETUP} in {folder} isn't the newest release (it fetches that one by itself when it is started). --copy puts it there.")
			result = max(result, 1)
		else:
			say(f"The {newest.SETUP} in {folder} is that release.")
	if git("status", "--porcelain")[1]:
		say("Note: the checkout has changes that aren't committed. They are in no release.")
	if git("fetch", "--quiet", "origin")[0] != 0:
		say("Note: GitHub couldn't be reached, so its main is taken as last known.")
	remote = git("rev-parse", "origin/main")[1]
	if remote != head:
		say(f"Note: this checkout is at {head[:7]} and GitHub's main is at {remote[:7]}. A release needs them to be the same.")
	return result


def publish(files, version, version_text, number, head, date):
	# Puts the release on GitHub in one step (a draft first, which nobody sees), fetches every file back from the public address, and removes the releases before it.
	tag = f"build-{number}"
	code, _words = github("release", "view", tag)
	if code == 0:
		code, words = github("release", "view", tag, "--json", "isDraft", "--jq", ".isDraft")
		if words != "true":
			stop(f"{tag} is already released. A release carries a commit once; commit something new, or remove that release first.")
		github("release", "delete", tag, "--yes")
	notes = os.path.join(os.path.dirname(files[0]), "notes.md")
	with open(notes, "w", encoding="utf-8", newline="\n") as target:
		target.write("\n\n".join([
			f"What this build says about itself: {version_text}",
			f"To install it: close the game, download {newest.SETUP} below and start it. It needs the GOG release of F.E.A.R. (F.E.A.R. Platinum Collection); if the game isn't installed, it can install it from GOG's own setup files, without GOG's wizard. If the mod is already in the game, it is updated.",
			"The setup isn't signed with a certificate Windows knows, so Windows may stop it with a blue window that says it protected your PC. More info in that window, then Run anyway, starts it.",
			f"A setup you already have does as well: each time it starts, it looks here for the newest build, and fetches that one if it is newer than its own. That is what {newest.DESCRIPTION} and its signature are for. {newest.SETUP_TEXT} says what is in the setup, how it was checked, and how to run it without questions.",
		]) + "\n")
	code, words = github("release", "create", tag, "--draft", "--target", head, "--title", f"F.E.A.R. Access {version}, build {number} ({date})", "--notes-file", notes, *files)
	if code != 0:
		stop(f"the release couldn't be made on GitHub: {words}")
	code, words = github("release", "edit", tag, "--draft=false", "--latest")
	if code != 0:
		stop(f"the release is on GitHub as a draft and couldn't be published: {words}")

	# GitHub may take a moment before the address of the newest release leads to this one.
	wrong = list(files)
	deadline = time.time() + 120
	while wrong and time.time() < deadline:
		try:
			wrong = [path for path in wrong if hashed(fetched(os.path.basename(path))) != make_installer.sha256(path)]
		except OSError:
			pass
		if wrong:
			time.sleep(3)
	if wrong:
		stop(f"{tag} IS PUBLISHED, but the public address doesn't give {', '.join(os.path.basename(path) for path in wrong)} as it was sent.")
	code, words = github("release", "list", "--limit", "100", "--json", "tagName", "--jq", ".[].tagName")
	removed = []
	for older in words.split() if code == 0 else []:
		if older != tag and re.fullmatch(r"build-\d+", older):
			code, words = github("release", "delete", older, "--yes", "--cleanup-tag")
			if code != 0:
				stop(f"{tag} IS PUBLISHED, but the older release {older} couldn't be removed: {words}")
			removed.append(older)
	return tag, removed


def hashed(data):
	return None if data is None else newest.hashlib.sha256(data).hexdigest()


def put_in_folder(folder, files, work, version, number, commit, gog_setup):
	# Puts the setup and its text file into the folder, in place of what is there under those names, and asks the copy what it sees. It installs nothing.
	for source in files:
		target = os.path.join(folder, os.path.basename(source))
		shutil.copyfile(source, target + ".part")
		os.replace(target + ".part", target)
		if make_installer.sha256(target) != make_installer.sha256(source):
			stop(f"{target} isn't the same as {source} after the copy.")
	there = f"the setup IS in {folder}, but "
	check = os.path.join(work, "folder_check.txt")
	code = unseen([os.path.join(folder, newest.SETUP), "/VERYSILENT", "/SUPPRESSMSGBOXES", f"/CHECK={check}"], 300)
	try:
		lines, values = read_check(check)
	except OSError:
		stop(there + f"asked what it sees, it wrote nothing (exit code {code}).")
	if len(lines) < 2 or not values.get("setup", "").startswith(f"{version} build {number} commit {commit}"):
		stop(there + f"it says of itself: {values.get('setup')!r}.")
	say(f"   Asked from there, it finds the game in {lines[0] or 'no folder'} ({lines[1]}), and would: {values.get('would')}.")
	say(f"   Of newer builds it says: {values.get('update')}")
	if values.get("mod_plan"):
		say(f"   Of the mod there: {values.get('mod_plan')}")
	if gog_setup and os.path.dirname(os.path.abspath(gog_setup)).lower() == folder.lower():
		if os.path.basename(values.get("gog_setup", "")).lower() != os.path.basename(gog_setup).lower() or values.get("gog_setup_state") != "ok":
			stop(there + f"it didn't find GOG's setup beside itself: it found {values.get('gog_setup')!r} and said {values.get('gog_setup_state')!r}.")
		say(f"   It found GOG's setup beside itself: {values.get('gog_setup')} ({values.get('gog_setup_is')}).")
	others = sorted(name for name in os.listdir(folder) if name.lower().startswith("fear_access_setup") and name not in [os.path.basename(source) for source in files])
	if others:
		say(f"   Note: other setups of the mod are in that folder too, and this tool leaves them alone: {', '.join(others)}.")


def older_setup_finds_it(work, frozen, version, number):
	# The proof of the whole way: a real setup whose build is one older asks GitHub, fetches the release and hands over to it, and it is the release that writes down what it sees. Nothing is installed.
	folder = os.path.join(work, "live")
	older = os.path.join(folder, "older build")
	shutil.copytree(frozen, older)
	os.remove(os.path.join(older, "SHA256SUMS.txt"))
	plugin = os.path.join(older, "fear_access.asi")
	with open(plugin, "rb") as source:
		data = source.read()
	# Nothing runs this plugin, so it does no harm if the number gets a digit shorter.
	with open(plugin, "wb") as target:
		target.write(data.replace(f"fear_access_build {version} {number} ".encode("ascii"), f"fear_access_build {version} {number - 1} ".encode("ascii")))
	if logged([sys.executable, "-I", os.path.join(TOOLS, "make_installer.py"), older, "--output", folder], os.path.join(work, "live_setup.txt")) != 0:
		return "the older setup for this check couldn't be built: " + tail(os.path.join(work, "live_setup.txt"))
	setup = glob.glob(os.path.join(folder, "fear_access_setup_*.exe"))[0]
	check = os.path.join(work, "live_check.txt")
	code = unseen([setup, "/VERYSILENT", "/SUPPRESSMSGBOXES", f"/CHECK={check}", f"/LOG={os.path.join(work, 'live_log.txt')}"], 600)
	try:
		_lines, values = read_check(check)
	except OSError:
		return f"it wrote nothing (exit code {code})."
	if not values.get("setup", "").startswith(f"{version} build {number} ") or "Setup fetched it from GitHub just now" not in values.get("update", ""):
		return f"the report was written by {values.get('setup')!r}, which says: {values.get('update')!r}."
	return ""


def own_settings():
	try:
		with open(OWN_SETTINGS, "r", encoding="utf-8") as source:
			return json.load(source)
	except OSError:
		return {}


def main(arguments):
	# What a report said may hold letters this output can't show; they must never stop the run.
	if hasattr(sys.stdout, "reconfigure"):
		sys.stdout.reconfigure(errors="backslashreplace")
	if arguments[:1] == ["--unseen"]:
		# This tool started again with an administrator's rights: run what follows "--" unseen, and pass its exit code back.
		code = unseen(arguments[3:], float(arguments[1]))
		return 99 if code is None else code

	parser = argparse.ArgumentParser(prog="release_setup.py", description="Builds the setup of the latest commit, checks it, and publishes it on GitHub.")
	parser.add_argument("--signing-key", help="the private key that newer builds are signed with")
	parser.add_argument("--worlds", help="the game's level files, for the scanner's name tables")
	parser.add_argument("--folder", help="a folder that gets the newest setup too")
	parser.add_argument("--gog-setup", help="GOG's setup of the game, which is only looked at (the one in the folder if not given)")
	parser.add_argument("--game", help="an installed game the tests may read two text files from (the one GOG's setup recorded if not given)")
	parser.add_argument("--walk-python", help="a python.exe that has comtypes, for the wizard walk")
	parser.add_argument("--work", help="a new folder for what the checks leave behind (one in dist\\release_work if not given)")
	parser.add_argument("--no-publish", action="store_true", help="build and check, and publish nothing")
	parser.add_argument("--skip-build", action="store_true", help="take build\\ as it is; it must still say it was built from this commit")
	parser.add_argument("--status", action="store_true", help="only say whether the newest release carries the latest commit")
	parser.add_argument("--copy", action="store_true", help="only put the newest release into the folder")
	parser.set_defaults(**{name: value for name, value in own_settings().items() if name in ("signing_key", "worlds", "folder", "gog_setup", "game", "walk_python")})
	options = parser.parse_args(arguments)
	folder = network_name(options.folder) if options.folder else None
	if options.status:
		return status(folder)
	started = time.time()
	if folder and not options.no_publish and not os.path.isdir(folder):
		stop(f"the folder {folder} isn't there. Is its drive connected? (--folder \"\" leaves it out; --copy fills it later.)")
	gog_setup = options.gog_setup
	if not gog_setup and folder and os.path.isdir(folder):
		found = sorted(glob.glob(os.path.join(folder, "setup_f.e.a.r*.exe")))
		if len(found) == 1:
			gog_setup = found[0]
	if gog_setup:
		gog_setup = network_name(gog_setup)
		if not os.path.isfile(gog_setup):
			stop(f"GOG's setup isn't at {gog_setup}.")
	work = os.path.abspath(options.work) if options.work else os.path.join(CHECKOUT, "dist", "release_work", time.strftime("%Y%m%d_%H%M%S"))
	if os.path.exists(work):
		stop(f"the work folder {work} is already there. Give a new one.")
	os.makedirs(work)

	if options.copy:
		if not folder:
			stop("give the folder with --folder.")
		release = newest_release(work)
		if not release:
			stop("there is no release to copy.")
		for name in (newest.SETUP, newest.SETUP_TEXT):
			with open(os.path.join(work, name), "wb") as target:
				target.write(fetched(name) or b"")
		if make_installer.sha256(os.path.join(work, newest.SETUP)) != release["sha256"]:
			stop("the setup that was fetched isn't the one its description names.")
		put_in_folder(folder, [os.path.join(work, newest.SETUP), os.path.join(work, newest.SETUP_TEXT)], work, release["version"], release["build"], release["commit"], gog_setup)
		say(f"The newest release, build {release['build']}, is in {folder}.")
		return 0

	# 1. Only a commit that is on GitHub is released, and only as a build newer than the last.
	code, changes = git("status", "--porcelain")
	if code != 0:
		stop("this isn't a git checkout, or git isn't there.")
	if changes:
		stop("there are changes that aren't committed:\n" + changes + "\nCommit and push them first: the setup carries a commit, nothing else.")
	if git("rev-parse", "--abbrev-ref", "HEAD")[1] != "main":
		stop("the checkout isn't on main.")
	if git("fetch", "--quiet", "origin")[0] != 0:
		say("Note: GitHub couldn't be reached, so the commit is compared with what was last known of it.")
	head, remote = git("rev-parse", "HEAD")[1], git("rev-parse", "origin/main")[1]
	if head != remote:
		stop(f"this checkout is at {head[:7]} and GitHub's main is at {remote[:7]}. Push (or pull) first.")
	count = build_stamp.number(CHECKOUT)
	if not options.no_publish:
		if not options.signing_key or not os.path.isfile(options.signing_key):
			stop("publishing needs the private signing key: give it with --signing-key, or in private\\release.json.")
		trial = os.path.join(work, "signing_trial.txt")
		with open(trial, "w", encoding="ascii") as target:
			target.write("a trial of the signing key\n")
		newest.sign(trial, options.signing_key)
		if not newest.signed_with(trial, newest.PUBLIC_KEY):
			stop(f"{options.signing_key} isn't the private half of {newest.PUBLIC_KEY}, so no setup out there would take what it signs.")
		release = newest_release(work)
		if release and int(release["build"]) >= int(count):
			stop(f"the newest release is build {release['build']}, and this would be build {count}. Setups only take a build with a larger number.")
	say(f"1. The checkout is clean and at {head[:7]}, the commit on GitHub (build {count}).")

	game = options.game or recorded_game()
	if not game or not os.path.isfile(os.path.join(game, "FEAR.exe")):
		stop("the tests need an installed game to read two small text files from, and none was found. Give one with --game.")
	walk_python = options.walk_python or (sys.executable if has_comtypes(sys.executable) else None)
	walk_python = os.path.abspath(walk_python) if walk_python else None
	if walk_python and not has_comtypes(walk_python):
		stop(f"{walk_python} has no comtypes, which the wizard walk needs (pip install comtypes).")
	build = os.path.join(CHECKOUT, "build")
	python = [sys.executable, "-I"]

	# 2. The build.
	if options.skip_build:
		say("2. Taking build\\ as it is.")
	else:
		say("2. Building everything. This takes a few minutes.")
		if not options.worlds or not os.path.isdir(options.worlds):
			stop("the level tables are made from the game's level files: give their folder with --worlds.")
		# By its whole path: a command shell may be set not to look for a program in the folder it is in.
		if logged(["cmd", "/c", os.path.join(CHECKOUT, "build.cmd")], os.path.join(work, "build.txt")) != 0:
			stop("the build failed:\n" + tail(os.path.join(work, "build.txt")))
		for stale in glob.glob(os.path.join(build, make_installer.CUES, "*.wav")) + glob.glob(os.path.join(build, make_installer.TABLES, "*.txt")):
			os.remove(stale)
		if logged(python + [os.path.join(TOOLS, "make_sounds.py")], os.path.join(work, "cues.txt")) != 0:
			stop("the sound cues couldn't be made:\n" + tail(os.path.join(work, "cues.txt")))
		if logged(python + [os.path.join(TOOLS, "make_level_names.py"), options.worlds, os.path.join(build, make_installer.TABLES)], os.path.join(work, "tables.txt")) != 0:
			stop("the level tables couldn't be made:\n" + tail(os.path.join(work, "tables.txt")))
	version, version_text, number, commit, date = make_installer.built_version(os.path.join(build, "fear_access.asi"))
	if commit != head[:7] or str(number) != count:
		stop(f"the plugin in build\\ says it was built from commit {commit} (build {number}), not from {head[:7]} (build {count}). Build again.")
	files = make_installer.payload_files(build) + [os.path.join(build, make_installer.HELPER)]
	say(f"   Built {version}, build {number}, commit {commit} of {date}: {len(files)} files.")

	# 3. Set aside, so that what is packed and tested can't change underfoot.
	frozen = os.path.join(CHECKOUT, "dist", "builds", f"{version}_{number}_{commit}")
	if os.path.isdir(frozen):
		remove_tree(frozen)
	sums = []
	for path in files:
		name = os.path.relpath(path, build)
		os.makedirs(os.path.dirname(os.path.join(frozen, name)), exist_ok=True)
		shutil.copyfile(path, os.path.join(frozen, name))
		sums.append(f"{make_installer.sha256(os.path.join(frozen, name))}  {name.replace(os.sep, '/')}")
	with open(os.path.join(frozen, "SHA256SUMS.txt"), "w", encoding="ascii", newline="\n") as target:
		target.write("\n".join(sums) + "\n")
	os.makedirs(os.path.join(frozen, "symbols"))
	for name in SYMBOLS:
		if os.path.isfile(os.path.join(build, name)):
			shutil.copyfile(os.path.join(build, name), os.path.join(frozen, "symbols", name))
	telling = [os.path.relpath(path, build) for path in files if names_builder(path)]
	if telling:
		stop(f"{', '.join(telling)} would tell everybody the folders this was built in. tools\\strip_debug_info.py should have seen to that.")
	say(f"3. The build is set aside in {frozen}.")

	# 4. The setup and its twin.
	dist = os.path.join(CHECKOUT, "dist")
	name = f"fear_access_setup_{version}_{date}_{commit}"
	make = python + [os.path.join(TOOLS, "make_installer.py"), frozen, "--output"]
	with concurrent.futures.ThreadPoolExecutor() as pool:
		made = [pool.submit(logged, make + [dist], os.path.join(work, "setup.txt")), pool.submit(logged, make + [work, "--test"], os.path.join(work, "twin.txt"))]
		for job, log in zip(made, ("setup.txt", "twin.txt")):
			if job.result() != 0:
				stop("the setup or its test twin couldn't be built:\n" + tail(os.path.join(work, log)))
	setup, manifest, twin = os.path.join(dist, name + ".exe"), os.path.join(dist, name + ".txt"), os.path.join(work, name + "_TEST.exe")
	if not os.path.isfile(setup) or not os.path.isfile(manifest) or not os.path.isfile(twin):
		stop("the setup, its text file or its twin isn't where it should have been built.")
	say(f"4. Built {name}.exe ({os.path.getsize(setup)} bytes) and its test twin.")

	# 5. The tests.
	checked = []
	say("5. Testing. This takes about five minutes, and nothing is shown.")

	def helper_tests():
		report = os.path.join(work, "test_helper.txt")
		os.makedirs(os.path.join(work, "helper"))
		code = logged(python + [os.path.join(TOOLS, "test_setup_helper.py"), os.path.join(frozen, make_installer.HELPER)] + ([gog_setup] if gog_setup else []) + [os.path.join(work, "helper")], report)
		return ("The helper's own tests", code, report)

	def setup_tests(target, part):
		which = "twin" if target == twin else "setup"
		report = os.path.join(work, f"test_{which}_{part}.txt")
		code = unseen(python + [os.path.join(TOOLS, "test_installer.py"), target, frozen, game, work, "--part", part] + (["--gog-setup", gog_setup] if gog_setup else []) + ["--report", report], 2400)
		return (f"The setup's tests on {'its test twin' if target == twin else 'this file'}, the part that runs {part}", code, report)

	def result_of(done):
		called, code, report = done
		passed, counted, text = test_result(report)
		if code != 0 or not passed:
			stop(f"{called} failed ({counted}, exit code {code}):\n" + tail(report))
		say(f"   {called}: {counted}.")
		return counted, text

	# The tests install under a setup's own entry in Windows' list of apps and then remove it, which would take a real install's entry with it.
	itself = not test_installer.registered(test_installer.REAL_ID)
	with concurrent.futures.ThreadPoolExecutor() as pool:
		jobs = [pool.submit(helper_tests), pool.submit(setup_tests, twin, "together")] + ([pool.submit(setup_tests, setup, "together")] if itself else [])
		done = [result_of(answer) for answer in [job.result() for job in jobs]]
	checked.append(f"The helper's own tests (tools/test_setup_helper.py): {done[0][0]}.")
	where = re.search(r"^Testing \S+ in (.+)\.$", done[1][1], re.MULTILINE)
	twin_folder = where.group(1) if where else ""
	alone = result_of(setup_tests(twin, "alone"))
	checked.append(f"The setup's tests (tools/test_installer.py) on a test twin of this file, which also installs a made-up game through a stand-in for GOG's setup, and fetches newer builds from a stand-in for GitHub: {done[1][0]}; and the part with a game that runs: {alone[0]}.")
	if itself:
		alone = result_of(setup_tests(setup, "alone"))
		checked.append(f"The same tests on this file, which must refuse the stand-ins: {done[2][0]}; and the part with a game that runs: {alone[0]}.")
	else:
		say("   The setup's tests on this file are left out: the mod is installed on this computer through a setup, and the tests would take over its entry in Windows' list of apps.")
		checked.append("The same tests were NOT run on this file itself: the mod is installed through a setup on the computer that built it, and the tests would have taken over that install's entry in Windows' list of apps. The twin differs from this file only in its name, in that entry, and in the stand-ins it takes.")

	# 6. The wizard's pages.
	if not walk_python:
		say("6. The wizard walk is left out: there is no Python with comtypes (give one with --walk-python).")
		checked.append("The wizard's pages were NOT gone through for this build: there was no Python with comtypes to do it with.")
	else:
		say("6. Going through the wizard's pages. This takes about five minutes, and nothing is shown.")
		pristine, master, updates = (os.path.join(twin_folder, *path) for path in (("fresh", "pristine"), ("standin",), ("update",)))
		if not twin_folder or not all(os.path.isdir(path) for path in (pristine, master, updates)):
			stop("the twin's tests didn't leave the stand-ins that the walk needs.")
		walk_report = os.path.join(work, "walk.txt")
		code = unseen_as_administrator([walk_python, os.path.join(TOOLS, "walk_wizard.py"), walk_report, twin, pristine, master, os.path.join(work, "walk"), updates], 1800)
		if code == "refused":
			stop("Windows didn't give the wizard walk an administrator's rights, so it wasn't run.")
		try:
			with open(walk_report, "r", encoding="utf-8", errors="replace") as source:
				walk_text = source.read()
		except OSError:
			walk_text = ""
		if code != 0 or "DONE. 0 things were not as expected." not in walk_text or "STOPPED" in walk_text:
			stop(f"the wizard walk found something (exit code {code}):\n" + "\n".join(line for line in walk_text.splitlines() if "NOT AS EXPECTED" in line or "STOPPED" in line or "Error" in line)[:3000] + f"\nIts report is {walk_report}.")
		say("   Every page was as expected.")
		checked.append("The test twin's wizard was gone through page by page through UI Automation, the way a screen reader reads it (tools/walk_wizard.py): the mod alone, the game from the stand-in and then the mod, Stop during the check of GOG's files, Stop half way, Stop at the last steps, a question from the stand-in, a newer build fetched and handed over to, that fetching stopped, and that fetching broken off. Nothing was not as expected.")

	# 7. Windows Defender.
	verdicts = []
	for path in [os.path.join(frozen, name) for name in sorted(os.listdir(frozen)) if name.endswith((".asi", ".exe", ".dll"))] + [twin, setup]:
		verdict, words = defender(path)
		if verdict == "threat":
			stop(f"Windows Defender found a threat in {path}: {words}\nNothing was published. Don't add an exception without looking at why.")
		verdicts.append(verdict)
	if all(verdict == "clean" for verdict in verdicts):
		say("7. Windows Defender found no threats in the programs, the twin or the setup.")
		checked.append("Windows Defender found no threats in this file, its test twin or the programs in it.")
	else:
		say("7. Windows Defender didn't look at every file: " + ", ".join(verdicts) + ".")
		checked.append("Windows Defender did not look at every file (the programs, the twin, this file: " + ", ".join(verdicts) + ").")

	# 8. The text file says how the setup was checked, and all of it goes out.
	with open(manifest, "a", encoding="utf-8", newline="\r\n") as target:
		target.write("\n".join(["", f"How this file was checked, by tools/release_setup.py on {time.strftime('%Y-%m-%d')}:"] + checked + ["None of that runs GOG's own setup, a screen reader, or the game."]) + "\n")
	if names_builder(manifest):
		stop(f"{manifest} names the folders this was built in.")
	if options.no_publish:
		say(f"8. Not published, as asked. The setup is {setup}.")
	else:
		out = os.path.join(work, "release")
		os.makedirs(out)
		shutil.copyfile(setup, os.path.join(out, newest.SETUP))
		shutil.copyfile(manifest, os.path.join(out, newest.SETUP_TEXT))
		description = newest.describe(os.path.join(out, newest.SETUP), version, number, commit, date, out)
		newest.sign(description, options.signing_key)
		if not newest.signed_with(description, newest.PUBLIC_KEY):
			stop("the description's signature isn't right for the public key.")
		tag, removed = publish([os.path.join(out, name) for name in RELEASED], version, version_text, number, head, date)
		say(f"8. Published as {tag}, and fetched back from {newest.ADDRESS} the same." + (f" Removed the releases before it: {', '.join(removed)}." if removed else ""))
		fault = older_setup_finds_it(work, frozen, version, number)
		if fault:
			stop(f"{tag} IS PUBLISHED, but a setup with an older build didn't fetch it: {fault}")
		say("9. A setup with an older build found the release by itself, fetched it and handed over to it.")
		if folder:
			say(f"10. Putting the setup into {folder}.")
			put_in_folder(folder, [os.path.join(out, newest.SETUP), os.path.join(out, newest.SETUP_TEXT)], work, version, number, commit, gog_setup)
		else:
			say("10. There is no folder to put the setup into.")

	# What the checks left behind is large and no longer needed; their reports stay.
	for left in glob.glob(os.path.join(work, "fear_access_setup_test_*")) + [os.path.join(work, "walk"), os.path.join(work, "helper"), os.path.join(work, "live")]:
		if os.path.isdir(left):
			try:
				remove_tree(left)
			except OSError as problem:
				say(f"Note: {left} couldn't be removed ({problem}).")
	say(f"Done in {(time.time() - started) / 60:.0f} minutes. The reports are in {work}.")
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
