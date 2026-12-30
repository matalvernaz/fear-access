# test_setup_helper.py proves the setup wizard's helper (src/setup_helper/setup_helper.c, built as build\fear_access_wizard_helper.exe) on its own, with small made-up programs standing in for GOG's setup. GOG's setup itself is never run: if its path is given, the helper only reads it (whose signature it carries, which data files lie beside it).
#
# What it shows: the helper tells a signed file from an unsigned or a changed one; it counts the data files beside a setup and notices cloud files that aren't on the computer yet; it reads files through and reports how far it is; it runs a program unseen, measures the folder the program fills, reports a window the program puts up and what the window says, and hands back the program's exit code; and when it is told to stop, or the program that started it is gone, it ends everything the program started and removes the temporary folders left behind.
#
# What it can't show: how GOG's real setup behaves when it is run this way. That needs a computer without the game.
#
# Usage: python -I tools/test_setup_helper.py <helper exe> [GOG's setup exe] [work folder]
# Needs Windows and Zig (pip install ziglang==0.13.0) for the made-up programs. The window test runs on a desktop of its own that nobody sees, so no window appears on the screen.

import ctypes
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import time
from ctypes import wintypes

checks = 0
failures = []

CHILD_SOURCE = r"""
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static void note(const wchar_t* path, const wchar_t* format, ...)
{
	FILE* file = _wfopen(path, L"a, ccs=UTF-8");
	va_list arguments;
	if (!file)
		return;
	va_start(arguments, format);
	vfwprintf(file, format, arguments);
	va_end(arguments);
	fclose(file);
}

static DWORD start(const wchar_t* program, const wchar_t* arguments)
{
	wchar_t command[2048];
	STARTUPINFOW startup;
	PROCESS_INFORMATION started;
	memset(&startup, 0, sizeof startup);
	startup.cb = sizeof startup;
	_snwprintf(command, 2048, L"\"%ls\" %ls", program, arguments);
	if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &startup, &started))
		return 0;
	CloseHandle(started.hThread);
	CloseHandle(started.hProcess);
	return started.dwProcessId;
}

int wmain(int count, wchar_t** arguments)
{
	wchar_t self[1024], path[1024], temporary[1024];
	GetModuleFileNameW(NULL, self, 1024);
	if (count >= 7 && wcscmp(arguments[1], L"write") == 0) {
		// write <folder> <files> <bytes each> <pause> <exit code>: fills a folder slowly, in pieces, with the files left open while they grow.
		static char block[65536];
		int files = _wtoi(arguments[3]), pause = _wtoi(arguments[5]);
		long bytes = _wtol(arguments[4]);
		memset(block, 'x', sizeof block);
		CreateDirectoryW(arguments[2], NULL);
		for (int index = 0; index < files; index++) {
			_snwprintf(path, 1024, L"%ls\\file%d.bin", arguments[2], index);
			HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
			for (long done = 0; done < bytes; ) {
				DWORD piece = (DWORD)(bytes - done < (long)sizeof block ? bytes - done : (long)sizeof block), written = 0;
				WriteFile(file, block, piece, &written, NULL);
				done += piece;
				Sleep(pause);
			}
			CloseHandle(file);
		}
		return _wtoi(arguments[6]);
	}
	if (count >= 3 && wcscmp(arguments[1], L"sleep") == 0) {
		Sleep(_wtoi(arguments[2]));
		return 0;
	}
	if (count >= 4 && wcscmp(arguments[1], L"tree") == 0) {
		// tree <note file> <milliseconds>: a process that starts another, as a setup starts its tools.
		_snwprintf(path, 1024, L"sleep %ls", arguments[3]);
		DWORD other = start(self, path);
		note(arguments[2], L"self=%lu\nother=%lu\n", GetCurrentProcessId(), other);
		Sleep(_wtoi(arguments[3]));
		return 0;
	}
	if (count >= 3 && wcscmp(arguments[1], L"window") == 0) {
		MessageBoxW(NULL, L"A question nobody was meant to see.", L"Stand-in setup", MB_YESNO);
		return 0;
	}
	if (count >= 5 && wcscmp(arguments[1], L"inno") == 0) {
		// inno <log file> <note file> <milliseconds>: what GOG's setup leaves in the temporary folder. One folder is named in the log, as Inno Setup does; another holds a copy of this program, which is started from there.
		GetTempPathW(1024, temporary);
		_snwprintf(path, 1024, L"%lsis-FEARTEST%lu.tmp", temporary, GetCurrentProcessId());
		CreateDirectoryW(path, NULL);
		note(arguments[2], L"2026-12-29 00:00:00.000   Created temporary directory: %ls\n", path);
		note(arguments[3], L"named=%ls\n", path);
		wcscat(path, L"\\inside");
		CreateDirectoryW(path, NULL);
		wcscat(path, L"\\chunk.bin");
		note(path, L"some bytes\n");

		_snwprintf(path, 1024, L"%lsis-FEARCOPY%lu.tmp", temporary, GetCurrentProcessId());
		CreateDirectoryW(path, NULL);
		note(arguments[3], L"copy=%ls\n", path);
		wcscat(path, L"\\stand-in.tmp");
		CopyFileW(self, path, FALSE);
		wchar_t rest[64];
		_snwprintf(rest, 64, L"sleep %ls", arguments[4]);
		DWORD other = start(path, rest);
		note(arguments[3], L"self=%lu\nother=%lu\n", GetCurrentProcessId(), other);
		Sleep(_wtoi(arguments[4]));
		return 0;
	}
	return 99;
}
"""


def check(passed, what):
	global checks
	checks += 1
	if not passed:
		failures.append(what)
		print(f"  FAILED: {what}")
	return bool(passed)


def status_of(path):
	# The status file as a dictionary; empty while it isn't there or is being replaced.
	try:
		with open(path, "rb") as source:
			text = source.read().decode("utf-8-sig")
	except OSError:
		return {}
	found = {}
	for line in text.splitlines():
		key, equals, value = line.partition("=")
		if equals:
			found[key] = value
	return found


def wait_for(test, seconds=30.0):
	deadline = time.time() + seconds
	while time.time() < deadline:
		value = test()
		if value:
			return value
		time.sleep(0.1)
	return None


def alive(process_id):
	synchronize, still_active = 0x00100000, 0x102
	handle = ctypes.windll.kernel32.OpenProcess(synchronize, False, int(process_id))
	if not handle:
		return False
	try:
		return ctypes.windll.kernel32.WaitForSingleObject(handle, 0) == still_active
	finally:
		ctypes.windll.kernel32.CloseHandle(handle)


def notes_of(path):
	try:
		with open(path, "r", encoding="utf-8-sig") as source:
			return dict(line.rstrip("\n").split("=", 1) for line in source if "=" in line)
	except OSError:
		return {}


def inspect(helper, target, work, name):
	report = os.path.join(work, name + ".txt")
	code = subprocess.run([helper, "inspect", target, report], timeout=120).returncode
	return code, status_of(report)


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


def start_on_desktop(desktop_name, command):
	# subprocess can't name a desktop, so this goes to CreateProcess itself. Returns the process handle.
	kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
	kernel32.CreateProcessW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.BOOL, wintypes.DWORD, ctypes.c_void_p, wintypes.LPCWSTR, ctypes.POINTER(STARTUPINFOW), ctypes.POINTER(PROCESS_INFORMATION)]
	info = STARTUPINFOW()
	info.cb = ctypes.sizeof(info)
	info.lpDesktop = "WinSta0\\" + desktop_name
	started = PROCESS_INFORMATION()
	buffer = ctypes.create_unicode_buffer(subprocess.list2cmdline(command))
	if not kernel32.CreateProcessW(None, buffer, None, None, False, 0x08000000, None, None, ctypes.byref(info), ctypes.byref(started)):
		raise ctypes.WinError(ctypes.get_last_error())
	kernel32.CloseHandle(started.hThread)
	return started.hProcess


def main(arguments):
	if len(arguments) not in (1, 2, 3):
		print("Usage: test_setup_helper.py <helper exe> [GOG's setup exe] [work folder]")
		return 2
	helper = os.path.abspath(arguments[0])
	gog_setup = os.path.abspath(arguments[1]) if len(arguments) >= 2 and arguments[1] else None
	parent = os.path.abspath(arguments[2]) if len(arguments) == 3 else tempfile.gettempdir()

	# A name with a space and letters outside plain ASCII in it: every path the helper is given goes through it.
	work = os.path.join(parent, "fear_access_helper_test_" + time.strftime("%Y%m%d_%H%M%S"), "wörk földer")
	os.makedirs(work)
	print(f"Testing {os.path.basename(helper)} in {work}.")

	source = os.path.join(work, "child.c")
	with open(source, "w", encoding="utf-8") as code:
		code.write(CHILD_SOURCE)
	child = os.path.join(work, "child.exe")
	built = subprocess.run([sys.executable, "-m", "ziglang", "cc", "-target", "x86-windows-gnu", "-O2", "-municode", "-o", child, source], capture_output=True)
	if built.returncode != 0 or not os.path.isfile(child):
		raise SystemExit("The made-up programs couldn't be built (pip install ziglang==0.13.0): " + built.stderr.decode("utf-8", "replace")[-600:])

	# 1. What a file is.
	print("inspect:")
	code, found = inspect(helper, child, work, "inspect_unsigned")
	check(code == 0 and found.get("exists") == "1" and found.get("signature") == "none", f"an unsigned program was reported as {found.get('signature')} (exit code {code})")
	check(found.get("parts") == "0" and found.get("virtual") == "0", "an unsigned program with nothing beside it was given data files or called a cloud file")
	check(found.get("file", "").lower() == child.lower(), f"the path came back as {found.get('file')}")
	code, found = inspect(helper, os.path.join(work, "nothing here.exe"), work, "inspect_missing")
	check(code == 0 and found.get("exists") == "0" and found.get("done") == "1", "a file that isn't there wasn't reported as missing")

	fake = os.path.join(work, "setup_made_up.exe")
	shutil.copyfile(child, fake)
	sizes = [300000, 200001, 7]
	for number, size in enumerate(sizes, start=1):
		with open(os.path.join(work, f"setup_made_up-{number}.bin"), "wb") as part:
			part.write(b"p" * size)
	with open(os.path.join(work, "setup_made_up-5.bin"), "wb") as part:
		part.write(b"not counted: number 4 is missing")
	code, found = inspect(helper, fake, work, "inspect_parts")
	check(found.get("parts") == "3" and [found.get(f"part{number}") for number in (1, 2, 3)] == [str(size) for size in sizes], f"three data files were reported as {found.get('parts')}: {[found.get(f'part{number}') for number in (1, 2, 3)]}")
	check(found.get("part_bytes") == str(sum(sizes)) and found.get("virtual") == "0", "the data files' total or their cloud state is wrong")
	subprocess.run(["attrib", "+O", os.path.join(work, "setup_made_up-2.bin")], capture_output=True)
	code, found = inspect(helper, fake, work, "inspect_cloud")
	check(found.get("virtual") == "1" and found.get("virtual_bytes") == str(sizes[1]), f"a data file marked as not on this computer was reported as virtual={found.get('virtual')}, {found.get('virtual_bytes')} bytes")
	check(found.get("virtual2") == "1" and not any(key in found for key in ("virtual0", "virtual1", "virtual3")), f"the report didn't say which file is the cloud file: {sorted(key for key in found if key.startswith('virtual'))}")
	subprocess.run(["attrib", "-O", os.path.join(work, "setup_made_up-2.bin")], capture_output=True)
	subprocess.run(["attrib", "+O", fake], capture_output=True)
	code, found = inspect(helper, fake, work, "inspect_cloud_exe")
	check(found.get("virtual0") == "1" and found.get("virtual_bytes") == str(os.path.getsize(fake)) and "virtual2" not in found, f"the setup file marked as not on this computer was reported as {sorted((key, value) for key, value in found.items() if key.startswith('virtual'))}")
	subprocess.run(["attrib", "-O", fake], capture_output=True)

	if gog_setup and os.path.isfile(gog_setup):
		code, found = inspect(helper, gog_setup, work, "inspect_gog")
		check(found.get("signature") == "valid", f"GOG's setup: the signature was reported as {found.get('signature')}")
		check(" ".join(found.get("signer", "").lower().split()).startswith("gog sp. z o.o"), f"GOG's setup: the signer was reported as {found.get('signer')!r}")
		check(found.get("product") == "F.E.A.R. Platinum" and found.get("company") == "GOG.com", f"GOG's setup: the product and company were reported as {found.get('product')!r} and {found.get('company')!r}")
		print(f"  GOG's setup: signature {found.get('signature')}, signed by {found.get('signer')!r}, product {found.get('product')!r}, company {found.get('company')!r}, {found.get('parts')} data files, {found.get('part_bytes')} bytes, virtual {found.get('virtual')}")

		# The same file with one byte changed must not pass.
		changed = os.path.join(work, "changed.exe")
		with open(gog_setup, "rb") as original:
			data = bytearray(original.read())
		data[len(data) // 2] ^= 0x01
		with open(changed, "wb") as target:
			target.write(data)
		code, found = inspect(helper, changed, work, "inspect_changed")
		check(found.get("signature", "").startswith("invalid:"), f"GOG's setup with one byte changed was reported as {found.get('signature')}")
		print(f"  the same file with one byte changed: {found.get('signature')}")
	else:
		print("  GOG's setup wasn't given, so no signed file was looked at.")

	# 2. Reading files through.
	print("fetch:")
	first, second = os.path.join(work, "first.bin"), os.path.join(work, "second.bin")
	with open(first, "wb") as target:
		target.write(os.urandom(5 << 20))
	with open(second, "wb") as target:
		target.write(os.urandom(3 << 20))
	status = os.path.join(work, "fetch_status.txt")
	code = subprocess.run([helper, "fetch", f"/STATUS={status}", f"/STOP={os.path.join(work, 'no_stop')}", first, second], timeout=120).returncode
	found = status_of(status)
	check(code == 0 and found.get("state") == "done" and found.get("bytes") == found.get("total") == str(8 << 20), f"reading two files through ended with {code}: {found}")
	check("sha256_1" not in found, "a SHA-256 was worked out though none was asked for")
	code = subprocess.run([helper, "fetch", f"/STATUS={status}", "/HASH=1", first, second], timeout=120).returncode
	found = status_of(status)
	expected = []
	for path in (first, second):
		with open(path, "rb") as source:
			expected.append(hashlib.sha256(source.read()).hexdigest())
	check(code == 0 and [found.get("sha256_1"), found.get("sha256_2")] == expected, f"the SHA-256 of two files read through came back as {found.get('sha256_1')} and {found.get('sha256_2')}")

	# The tests' own slow reading: a tenth of a second after each of the eight megabytes, and the same answer.
	started = time.time()
	code = subprocess.run([helper, "fetch", f"/STATUS={status}", "/HASH=1", "/PACE=100", first, second], timeout=120).returncode
	took = time.time() - started
	found = status_of(status)
	check(code == 0 and [found.get("sha256_1"), found.get("sha256_2")] == expected and took >= 0.75, f"with /PACE=100, eight megabytes took {took:.2f} s and ended with {code}: {found}")
	code = subprocess.run([helper, "fetch", f"/STATUS={status}", first, os.path.join(work, "missing.bin")], timeout=120).returncode
	found = status_of(status)
	check(code == 3 and found.get("state") == "failed", f"a missing file ended with {code}: {found}")

	# A large empty file that takes no room on the disk, so that there is time to say stop.
	large = os.path.join(work, "large.bin")
	open(large, "wb").close()
	subprocess.run(["fsutil", "sparse", "setflag", large], capture_output=True)
	with open(large, "r+b") as target:
		target.truncate(6 << 30)
	stop = os.path.join(work, "fetch_stop")
	started = time.time()
	process = subprocess.Popen([helper, "fetch", f"/STATUS={status}", f"/STOP={stop}", large])
	seen = wait_for(lambda: status_of(status).get("state") == "running" and int(status_of(status).get("bytes", "0") or 0) > 0, 20)
	check(seen, "no progress was reported while a large file was read")
	open(stop, "w").close()
	try:
		code = process.wait(timeout=30)
	except subprocess.TimeoutExpired:
		process.kill()
		code = None
	found = status_of(status)
	check(code == 4 and found.get("state") == "stopped" and 0 < int(found.get("bytes", "0")) < (6 << 30), f"told to stop while reading, the helper ended with {code}: {found}")
	print(f"  stopped after {time.time() - started:.1f} s at {int(found.get('bytes', '0')) >> 20} MB of {int(found.get('total', '0')) >> 20} MB")
	os.remove(stop)
	os.remove(large)

	# 3. Running a program unseen.
	print("run:")
	target_folder = os.path.join(work, "filled folder")
	status = os.path.join(work, "run_status.txt")
	process = subprocess.Popen([helper, "run", f"/STATUS={status}", f"/STOP={os.path.join(work, 'no_stop')}", f"/WATCH={target_folder}", "/EXPECT=4194304", "--", child, "write", target_folder, "4", "1048576", "60", "7"])
	growing = []
	while process.poll() is None:
		found = status_of(status)
		if found.get("state") == "running" and found.get("bytes", "").isdigit():
			if not growing or growing[-1] != int(found["bytes"]):
				growing.append(int(found["bytes"]))
		time.sleep(0.1)
	found = status_of(status)
	check(process.returncode == 0 and found.get("state") == "done" and found.get("exit") == "7", f"a program that ends with 7 was reported as {found.get('state')} with exit code {found.get('exit')} (the helper ended with {process.returncode})")
	check(found.get("bytes") == str(4 << 20), f"a folder filled with 4 MB was measured as {found.get('bytes')} bytes")
	check(found.get("job") == "1", "the program wasn't put in a job")
	check(len(growing) >= 3 and growing == sorted(growing) and any(0 < value < (4 << 20) and value % (1 << 20) for value in growing), f"the folder wasn't seen growing while its files were open: {growing}")
	print(f"  a program filling a folder: seen growing through {len(growing)} sizes, exit code {found.get('exit')}")

	code = subprocess.run([helper, "run", f"/STATUS={status}", "--", os.path.join(work, "no such program.exe")], timeout=60).returncode
	found = status_of(status)
	check(code == 3 and found.get("state") == "failed_to_start" and "2" in found.get("error", ""), f"a program that isn't there ended with {code}: {found}")

	# Told to stop: the program, the program it started, and the temporary folders they made all go.
	notes = os.path.join(work, "inno_notes.txt")
	log = os.path.join(work, "inno.log")
	stop = os.path.join(work, "run_stop")
	os.remove(status)
	process = subprocess.Popen([helper, "run", f"/STATUS={status}", f"/STOP={stop}", f"/LOG={log}", "--", child, "inno", log, notes, "60000"])
	# Windows gives each of the two a console host of its own, which is in the job too, so the count is 2 or more.
	seen = wait_for(lambda: "other" in notes_of(notes) and int(status_of(status).get("processes", "0") or 0) >= 2, 20)
	made = notes_of(notes)
	check(seen, f"the program and the one it started weren't both seen in the job: {status_of(status)}")
	check(os.path.isdir(made.get("named", "?")) and os.path.isdir(made.get("copy", "?")), "the stand-in didn't make its temporary folders")
	time.sleep(1.5)
	open(stop, "w").close()
	try:
		code = process.wait(timeout=40)
	except subprocess.TimeoutExpired:
		process.kill()
		code = None
	found = status_of(status)
	check(code == 4 and found.get("state") == "stopped", f"told to stop, the helper ended with {code}: {found}")
	check(not alive(made.get("self", 0)) and not alive(made.get("other", 0)), "a process was still running after the stop")
	check(not os.path.exists(made.get("named", "?")), "the temporary folder named in the log was left behind")
	check(not os.path.exists(made.get("copy", "?")), "the temporary folder the copy ran from was left behind")
	check(found.get("temporary_removed") == "2" and found.get("temporary_left") == "0", f"the helper counted {found.get('temporary_removed')} folders removed and {found.get('temporary_left')} left")
	check(found.get("past_install") == "0", f"a log with no word of the install being over was read as past_install={found.get('past_install')}")
	print(f"  told to stop: both processes ended, {found.get('temporary_removed')} temporary folders removed")
	for path in (made.get("named"), made.get("copy")):
		if path and os.path.isdir(path):
			shutil.rmtree(path, ignore_errors=True)
	os.remove(stop)

	# A folder that only looks like one of those, somewhere else, is never removed.
	decoy = os.path.join(work, "is-DECOY.tmp")
	os.makedirs(decoy)
	with open(log, "w", encoding="utf-8") as target:
		target.write(f"2026-12-29 00:00:00.000   Created temporary directory: {decoy}\n")
		target.write("2026-12-29 00:00:01.000   Installation process succeeded.\n")
	os.remove(status)
	process = subprocess.Popen([helper, "run", f"/STATUS={status}", f"/STOP={stop}", f"/LOG={log}", "--", child, "sleep", "60000"])
	wait_for(lambda: status_of(status).get("state") == "running", 20)
	time.sleep(2.5)
	open(stop, "w").close()
	try:
		code = process.wait(timeout=40)
	except subprocess.TimeoutExpired:
		process.kill()
		code = None
	found = status_of(status)
	check(code == 4 and os.path.isdir(decoy) and found.get("temporary_removed") == "0", f"a folder outside the temporary folder was touched or counted: exit code {code}, {found}")
	check(found.get("past_install") == "1", f"the log's line that the install is over was read as past_install={found.get('past_install')}")
	os.remove(stop)

	# The program that started the helper goes away: everything ends.
	notes = os.path.join(work, "tree_notes.txt")
	os.remove(status)
	starter = subprocess.Popen([child, "sleep", "3000"])
	process = subprocess.Popen([helper, "run", f"/STATUS={status}", f"/PARENT={starter.pid}", "--", child, "tree", notes, "60000"])
	wait_for(lambda: "other" in notes_of(notes), 20)
	made = notes_of(notes)
	try:
		code = process.wait(timeout=40)
	except subprocess.TimeoutExpired:
		process.kill()
		code = None
	found = status_of(status)
	check(code == 5 and found.get("state") == "parent_gone", f"with its starter gone, the helper ended with {code}: {found}")
	check(made.get("self") and not alive(made.get("self", 0)) and not alive(made.get("other", 0)), "a process was still running after the starter went away")
	print(f"  starter gone: the helper ended everything (exit code {code})")

	# A window the program puts up is reported, with what it says. On a desktop of its own, so nobody sees it.
	user32 = ctypes.WinDLL("user32", use_last_error=True)
	user32.CreateDesktopW.restype = wintypes.HANDLE
	user32.CreateDesktopW.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
	user32.CloseDesktop.argtypes = [wintypes.HANDLE]
	desktop_name = f"fear-access-helper-test-{os.getpid()}"
	desktop = user32.CreateDesktopW(desktop_name, None, None, 0, 0x10000000, None)
	if not desktop:
		check(False, "the unseen desktop couldn't be made, so the window report wasn't tested")
	else:
		try:
			os.remove(status)
			handle = start_on_desktop(desktop_name, [helper, "run", f"/STATUS={status}", f"/STOP={stop}", "--", child, "window", "0"])
			seen = wait_for(lambda: "Stand-in setup" in status_of(status).get("window", "") and status_of(status).get("window"), 30)
			check(seen and "A question nobody was meant to see." in seen, f"the window wasn't reported with its title and text: {status_of(status).get('window')!r}")
			check(seen and seen.startswith("Stand-in setup: ") and seen.endswith("Buttons: Yes, No"), f"the window's words aren't its title, its text, then its buttons without their access key marks: {seen!r}")
			print(f"  a window the program put up was reported as: {seen}")
			if status_of(status).get("blank_windows"):
				print(f"  windows with nothing to read in them, which are only counted: {status_of(status).get('blank_windows')}")
			open(stop, "w").close()
			ctypes.windll.kernel32.WaitForSingleObject(wintypes.HANDLE(handle), 40000)
			found = status_of(status)
			check(found.get("state") == "stopped", f"after the window test the helper said {found.get('state')}")
			ctypes.windll.kernel32.CloseHandle(wintypes.HANDLE(handle))
			os.remove(stop)
		finally:
			user32.CloseDesktop(desktop)

	check(subprocess.run([helper, "run", "/NONSENSE=1", "--", child, "sleep", "1"], timeout=30).returncode == 2, "an option the helper doesn't know wasn't refused")
	check(subprocess.run([helper, "nonsense"], timeout=30).returncode == 2, "a command the helper doesn't know wasn't refused")

	print(f"{checks} checks, {len(failures)} failed.")
	for failure in failures:
		print(f"FAILED: {failure}")
	return 1 if failures else 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
