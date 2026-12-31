# test_installer.py proves the setup wizard (installer/fear_access.iss, built by tools/make_installer.py) without running the game and without touching the installed game: it makes small stand-in game folders in a work folder, installs into each one twice, once with tools/install.py and once with the setup run silently, and compares what the two left behind byte for byte. Then it runs the setup's own uninstaller and checks what that leaves. It also checks that the setup refuses what it should (a folder that isn't the game, a game that is running, files it can't write) and changes nothing when it does.
#
# It also proves the part that installs the game first, with a made-up setup in GOG's place (installer/test/standin_gog_setup.iss, built here; only a test setup takes it for GOG's): the game and the mod in one silent run, GOG's setup found near the setup without being pointed to, a setup of GOG's that refuses, fails late, or leaves a game that isn't whole, data files that are damaged, missing or the wrong size, files that aren't GOG's, a folder that isn't empty, a full disk, an install cut short by the setup being ended, and what the setup says it will do to a mod that is already there. GOG's own setup is never run: given its path, the setup is only asked what it makes of the file.
#
# And it proves that the setup looks for a newer build and hands over to it, with a server on this computer in GitHub's place (tools/newest.py; only a test setup looks anywhere but GitHub): a newer build is fetched and does the work, with the same switches and the same exit code; anything else, from the same build to a server that never answers, a signature that isn't right or a setup damaged on the way, ends with the build the setup carries and the reason in words.
#
# What it can't show: how GOG's real setup behaves when it is run unseen (that needs a computer without the game), how the wizard's pages read with a screen reader, and anything about the game itself. A person has to run the wizard for the second, and the game for the third.
#
# The stand-in folders get the real game's two small text files (Default.archcfg and dxwrapper.ini, as GOG shipped them if the .orig copies are there) and a copy of its scripts folder, but never the uninstaller in it; FEAR.exe and dxwrapper.dll are made-up files of a few bytes, since the setup only looks for them. The real game folder is only read, and the tool checks at the end that nothing in it changed.
#
# Usage: python -I tools/test_installer.py <setup exe> <build folder> <game folder> [work folder] [--gog-setup <GOG's setup exe>] [--part together|alone] [--report <file>]
# --part splits the tests, so that a release can test two setups at the same time. "alone" is the few tests that run a program named FEAR.exe: every setup looks for one anywhere on the computer before it changes anything, so nothing else that runs a setup may run beside them. "together" is all the others; they don't mind another setup's tests beside them, as long as that setup has another identity in Windows' list of apps. Without --part everything is run.
# With --report everything the tool would print goes into that file instead, with "exit <code>" as its last line: for running it where it has no output of its own, such as a desktop nobody sees (tools/release_setup.py does that, so that no window of a test can ever come up in front of someone).
# The setup should be a test setup (make_installer.py --test), which has an identity of its own in Windows' list of apps. A real setup is refused while a real install is registered, because the test would replace that entry and then remove it.
# Needs Windows, the rights to install (the setup asks Windows for an administrator's rights by itself; where Windows would ask the person at the keyboard to allow that, run this from an elevated prompt), Zig (pip install ziglang==0.13.0) to build the stand-in for a running game, and Inno Setup 6 to build the stand-in for GOG's setup.

import ctypes
import glob
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import traceback
import winreg

# This tool is run with -I, which leaves its own folder out of where Python looks; its neighbour is wanted.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import newest  # noqa: E402

TREE_LINE = b"scripts\\fear_access_game"
PLUGIN_FILES = ["fear_access.asi", "fear_access_speech.exe", "prism.dll"]
# The builds' symbols, which went into the game until 0.0.23. An install takes them out.
OLD_SYMBOLS = ["fear_access.pdb", "fear_access_speech.pdb"]
# All that is the mod's own in a game's scripts folder, and goes with an uninstall.
OWN_FILES = ["scripts\\" + name for name in PLUGIN_FILES + ["fear_access_readme.txt", "fear_access_licences.txt"]]
OWN_FOLDERS = tuple(f"scripts\\{name}\\" for name in ("fear_access_game", "fear_access_levels", "fear_access_previous", "fear_access_uninstall"))
REAL_ID = "{A9C49053-DF71-4F60-AD44-FF7BF3D2F740}_is1"
TEST_ID = "{7C0E9242-5A30-4DEF-BDAD-8F9E4430C97F}_is1"
UNINSTALL_KEYS = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
# The switches of every silent run. A real setup also gets /NOUPDATE (main adds it), so that what is tested is the file under test and not a newer one from GitHub; a test setup never asks unless a test tells it where.
SILENT = ["/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART"]
# The setup's helper program, the file that marks a game install as unfinished, and the made-up setup's name: as installer/fear_access.iss and installer/test/standin_gog_setup.iss have them.
HELPER = "fear_access_wizard_helper.exe"
MARK = "fear_access_game_install_unfinished.txt"
STAND_IN_NAME = "setup_f.e.a.r._platinum_collection_standin"
TIMEOUT_SECONDS = 120

checks = 0
failures = []

# Set once the tool has seen that no install is registered under the setup's identity, so anything registered after that is the test's own.
own_app_id = None
# The folder of the installed game, which no test may change.
real_game = None


def check(passed, what):
	global checks
	checks += 1
	if not passed:
		failures.append(what)
		print(f"  FAILED: {what}")
	return passed


def read(path):
	with open(path, "rb") as source:
		return source.read()


def write(path, data):
	os.makedirs(os.path.dirname(path), exist_ok=True)
	with open(path, "wb") as target:
		target.write(data)


def sha256(path):
	return hashlib.sha256(read(path)).hexdigest()


def registered(app_id):
	# The setup is a 32-bit program, so Windows keeps its entry in the 32-bit view of the registry.
	try:
		with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, UNINSTALL_KEYS + app_id, 0, winreg.KEY_READ | winreg.KEY_WOW64_32KEY) as key:
			return winreg.QueryValueEx(key, "InstallLocation")[0]
	except OSError:
		return None


def tree(folder):
	# Every file under a folder, as path -> bytes.
	found = {}
	for root, _folders, files in os.walk(folder):
		for name in files:
			path = os.path.join(root, name)
			found[os.path.relpath(path, folder).lower()] = read(path)
	return found


def real_game_state(game):
	# Sizes and times of everything, and the contents of what an install could change.
	state = {}
	for root, _folders, files in os.walk(game):
		for name in files:
			path = os.path.join(root, name)
			status = os.stat(path)
			relative = os.path.relpath(path, game).lower()
			inside_scripts = relative.startswith("scripts" + os.sep)
			state[relative] = (status.st_size, status.st_mtime_ns, sha256(path) if inside_scripts or status.st_size < 1 << 20 else None)
	return state


def run(command, timeout=TIMEOUT_SECONDS):
	# Returns the exit code, or None if the program had to be stopped (a window waiting for an answer nobody can give).
	try:
		return subprocess.run(command, timeout=timeout, capture_output=True).returncode
	except subprocess.TimeoutExpired:
		return None
	except OSError as error:
		raise SystemExit(f"Couldn't start {command[0]}: {error}. The setup asks for an administrator; run this from an elevated prompt.")


def uninstall(folder):
	uninstaller = os.path.join(folder, "scripts", "fear_access_uninstall", "unins000.exe")
	if not os.path.isfile(uninstaller):
		return "no uninstaller"
	# An uninstaller goes by the paths in its log, not by where it is: a copy of the real install's, run in a stand-in, takes the mod out of the real game. It once did.
	log = read(os.path.splitext(uninstaller)[0] + ".dat").lower()
	own, real = ((place + "\\scripts\\").encode("utf-16-le").lower() for place in (folder, real_game))
	if own not in log or real in log:
		return "nothing, since it wasn't run: its log names files outside the stand-in"
	code = run([uninstaller] + SILENT)

	# The uninstaller finishes from a copy of itself in the temporary folder; its own folder goes a moment later.
	deadline = time.time() + 15
	while os.path.exists(uninstaller) and time.time() < deadline:
		time.sleep(0.25)
	return code


def original_files(game):
	# The game's two text files as GOG shipped them: the kept .orig copies, or today's files with the mod's changes taken out again.
	archive = os.path.join(game, "Default.archcfg")
	settings = os.path.join(game, "dxwrapper.ini")
	if os.path.isfile(archive + ".orig"):
		archive_data = read(archive + ".orig")
	else:
		archive_data = b"".join(line for line in read(archive).splitlines(keepends=True) if line.strip().lower() != TREE_LINE)
	if os.path.isfile(settings + ".orig"):
		settings_data = read(settings + ".orig")
	else:
		settings_data = read(settings)
	return archive_data, settings_data


def with_load_plugins(data, value):
	lines = data.splitlines(keepends=True)
	for index, line in enumerate(lines):
		body = line.rstrip(b"\r\n")
		parts = body.split(b"=")
		if len(parts) == 2 and parts[0].strip().lower() == b"loadplugins":
			lines[index] = parts[0] + b"= " + value + line[len(body):]
			return b"".join(lines)
	raise SystemExit("The game's dxwrapper.ini has no LoadPlugins line, so there's nothing to test against.")


def load_plugins_value(data):
	for line in data.splitlines():
		parts = line.split(b"=")
		if len(parts) == 2 and parts[0].strip().lower() == b"loadplugins":
			return parts[1].strip()
	return None


def make_stand_in(folder, archive, settings):
	write(os.path.join(folder, "FEAR.exe"), b"a stand-in for the game, for tools/test_installer.py")
	write(os.path.join(folder, "dxwrapper.dll"), b"a stand-in for DxWrapper, for tools/test_installer.py")
	write(os.path.join(folder, "Default.archcfg"), archive)
	write(os.path.join(folder, "dxwrapper.ini"), settings)


def check_texts(name, setup_tree):
	# The texts only the setup puts in: its readme, and the licences, since what is given out has to come with the licence it is given out under.
	check("scripts\\fear_access_readme.txt" in setup_tree, f"{name}: the setup left no fear_access_readme.txt")
	licences = setup_tree.get("scripts\\fear_access_licences.txt", b"").replace(b"\r\n", b"\n")
	for text in ("NOTICE.md", "LICENSE", "installer/licences/mingw-w64.txt", "installer/licences/llvm.txt", "installer/licences/zig.txt"):
		check(read(os.path.join(newest.CHECKOUT, text)).replace(b"\r\n", b"\n").strip(b"\n") in licences, f"{name}: the setup's licences don't hold all of {text}")


def compare_installs(by_script, by_setup, build, name):
	# The named set: plugin files, cues, tables, the two text files and their kept copies.
	script_tree = tree(by_script)
	setup_tree = tree(by_setup)
	cues = "scripts\\fear_access_game\\fearaccess\\sounds\\"
	tables = "scripts\\fear_access_levels\\"
	wanted = ["scripts\\" + plugin_file for plugin_file in PLUGIN_FILES] + ["default.archcfg", "dxwrapper.ini", "default.archcfg.orig", "dxwrapper.ini.orig"]
	wanted += sorted(path for path in set(script_tree) | set(setup_tree) if path.startswith(cues) or path.startswith(tables))
	same = 0
	for path in wanted:
		if path not in script_tree and path not in setup_tree and path.endswith(".orig"):
			continue
		if check(path in script_tree and path in setup_tree, f"{name}: {path} is there after {'install.py' if path in script_tree else 'the setup'} only"):
			same += check(script_tree[path] == setup_tree[path], f"{name}: {path} differs between install.py and the setup")
	for plugin_file in PLUGIN_FILES:
		check(setup_tree.get("scripts\\" + plugin_file) == read(os.path.join(build, plugin_file)), f"{name}: the setup's {plugin_file} isn't the build's")
	build_cues = sorted(glob.glob(os.path.join(build, "game", "FEARAccess", "Sounds", "*.wav")))
	build_tables = sorted(glob.glob(os.path.join(build, "fear_access_levels", "*.txt")))
	for path in build_cues:
		check(setup_tree.get(cues + os.path.basename(path).lower()) == read(path), f"{name}: the setup's cue {os.path.basename(path)} isn't the build's")
	for path in build_tables:
		check(setup_tree.get(tables + os.path.basename(path).lower()) == read(path), f"{name}: the setup's table {os.path.basename(path)} isn't the build's")
	check_texts(name, setup_tree)
	for symbols in OLD_SYMBOLS:
		check("scripts\\" + symbols not in script_tree and "scripts\\" + symbols not in setup_tree, f"{name}: an older build's {symbols} is still there after the install")
	return same, len(build_cues), len(build_tables)


def scenario(name, work, tools, setup, build, app_id, archive, settings, scripts_from=None, keep_copies=None, before_uninstall=None, expect_archive=None, expect_copy=False):
	# One stand-in game, installed into twice and uninstalled once. expect_archive is what Default.archcfg must hold after the uninstall; expect_copy says whether Default.archcfg.orig must still be there then.
	print(f"{name}:")
	pristine = os.path.join(work, name, "pristine")
	by_script = os.path.join(work, name, "by_install_py")
	by_setup = os.path.join(work, name, "by_setup")
	make_stand_in(pristine, archive, settings)
	if scripts_from:
		shutil.copytree(scripts_from, os.path.join(pristine, "scripts"), ignore=shutil.ignore_patterns("fear_access_uninstall"))
	for path, data in (keep_copies or {}).items():
		write(os.path.join(pristine, path), data)
	shutil.copytree(pristine, by_script)
	shutil.copytree(pristine, by_setup)
	before = tree(pristine)

	code = run([sys.executable, "-I", os.path.join(tools, "install.py"), by_script, build])
	check(code == 0, f"{name}: install.py ended with {code}")
	code = run([setup] + SILENT + [f"/DIR={by_setup}", f"/LOG={os.path.join(work, name, 'setup.log')}"])
	if not check(code == 0, f"{name}: the setup ended with {code}"):
		return
	check((registered(app_id) or "").rstrip("\\").lower() == by_setup.lower(), f"{name}: Windows' list of apps doesn't show the install in {by_setup}")
	same, cues, tables = compare_installs(by_script, by_setup, build, name)
	installed = tree(by_setup)
	check(TREE_LINE in [line.strip().lower() for line in installed["default.archcfg"].splitlines()], f"{name}: Default.archcfg doesn't name the mod's folder after the setup")
	check(load_plugins_value(installed["dxwrapper.ini"]) == b"1", f"{name}: dxwrapper.ini doesn't load plugins after the setup")
	print(f"  install: {same} files the same as install.py's ({cues} cues, {tables} tables)")

	if before_uninstall:
		before_uninstall(by_setup)
	settings_before_uninstall = read(os.path.join(by_setup, "dxwrapper.ini"))
	code = uninstall(by_setup)
	check(code == 0, f"{name}: the uninstaller ended with {code}")
	check(registered(app_id) is None, f"{name}: Windows' list of apps still shows the install after the uninstall")
	after = tree(by_setup)
	leftovers = sorted(path for path in after if path.startswith(OWN_FOLDERS) or path in OWN_FILES)
	check(not leftovers, f"{name}: the uninstall left {', '.join(leftovers[:6])}")
	check(after.get("default.archcfg") == expect_archive, f"{name}: Default.archcfg after the uninstall isn't what it should be")
	check(("default.archcfg.orig" in after) == expect_copy, f"{name}: Default.archcfg.orig is {'there' if 'default.archcfg.orig' in after else 'gone'} after the uninstall")
	check(after.get("dxwrapper.ini") == settings_before_uninstall, f"{name}: the uninstall changed dxwrapper.ini")
	check(after.get("fear.exe") == before["fear.exe"] and after.get("dxwrapper.dll") == before["dxwrapper.dll"], f"{name}: the game's own files changed")

	# What the player made stays: every file that was in scripts before and isn't the mod's own.
	kept = [path for path in before if path.startswith("scripts\\") and not path.startswith(OWN_FOLDERS) and path not in OWN_FILES + ["scripts\\" + symbols for symbols in OLD_SYMBOLS]]
	for path in kept:
		check(after.get(path) == before[path], f"{name}: the uninstall changed or removed {path}")
	if not kept:
		check(not os.path.exists(os.path.join(by_setup, "scripts")), f"{name}: an empty scripts folder was left behind")
	print(f"  uninstall: the mod's files are gone, Default.archcfg is as expected, {len(kept)} of the player's files kept")


def refusal(name, work, setup, app_id, archive, settings, damage=None, during=None):
	# The setup must end with an error and leave the folder exactly as it was.
	folder = os.path.join(work, name)
	make_stand_in(folder, archive, settings)
	if damage:
		damage(folder)
	before = tree(folder) if os.path.isdir(folder) else {}
	holding = during(folder) if during else None
	try:
		code = run([setup] + SILENT + [f"/DIR={folder}", f"/LOG={os.path.join(work, name + '.log')}"])
	finally:
		if holding:
			holding()
	after = tree(folder) if os.path.isdir(folder) else {}
	passed = check(code not in (0, None), f"{name}: the setup ended with {code} instead of refusing")
	passed &= check(after == before, f"{name}: the setup changed the folder although it refused")
	passed &= check(registered(app_id) is None, f"{name}: Windows' list of apps shows an install although the setup refused")
	if not before:
		passed &= check(not os.path.exists(folder), f"{name}: the setup made the folder although it refused")
	print(f"{name}: {'refused, nothing changed' if passed else 'FAILED'} (exit code {code})")


def find_compiler():
	# Inno Setup's compiler, or None.
	try:
		return newest.find_inno("ISCC.exe")
	except SystemExit:
		return None


def build_stand_in(checkout, work, archive, settings):
	# Builds the made-up setup that stands in for GOG's (installer/test/standin_gog_setup.iss), and writes beside it what the wizard may expect of it: how many data files, their sizes and SHA-256, and how many bytes it installs. Returns its folder, or None if Inno Setup's compiler isn't there.
	compiler = find_compiler()
	if not compiler:
		return None
	stage = os.path.join(work, "standin_stage")
	output = os.path.join(work, "standin")
	make_stand_in(stage, archive, settings)
	for number in (1, 2, 3):
		write(os.path.join(stage, f"filler{number}.bin"), os.urandom(9 << 20))
	result = subprocess.run([compiler, "/Q", f"/DStage={stage}", f"/DOutputFolder={output}", os.path.join(checkout, "installer", "test", "standin_gog_setup.iss")], capture_output=True)
	if result.returncode != 0:
		raise SystemExit("The stand-in for GOG's setup couldn't be built: " + result.stdout.decode("utf-8", "replace")[-600:] + result.stderr.decode("utf-8", "replace")[-600:])
	parts = sorted(glob.glob(os.path.join(output, STAND_IN_NAME + "-*.bin")))
	lines = [f"parts={len(parts)}"]
	for number, part in enumerate(parts, start=1):
		lines.append(f"part{number}={os.path.getsize(part)}")
		lines.append(f"sha256_{number}={sha256(part)}")
	lines.append(f"game_bytes={sum(os.path.getsize(os.path.join(stage, name)) for name in os.listdir(stage))}")
	lines.append("piece_bytes=1048576")
	write(os.path.join(output, STAND_IN_NAME + ".exe.expect"), ("\r\n".join(lines) + "\r\n").encode("ascii"))
	return output


def stand_in_copy(master, work, name, settings="", damage=None):
	# A copy of the stand-in for one test, with its own standin.ini, so each test sees whether its copy was run.
	folder = os.path.join(work, name, "gog")
	shutil.copytree(master, folder)
	write(os.path.join(folder, "standin.ini"), ("[standin]\r\n" + settings).encode("ascii"))
	if damage:
		damage(folder)
	return os.path.join(folder, STAND_IN_NAME + ".exe")


def ran(stand_in):
	# The command lines the stand-in was run with, one for each run; None if it never ran.
	path = os.path.join(os.path.dirname(stand_in), "standin_ran.txt")
	return read(path).decode("mbcs", "replace") if os.path.isfile(path) else None


def log_text(path):
	return read(path).decode("utf-8-sig", "replace") if os.path.isfile(path) else ""


def dry_run(setup, report, extra):
	# What the setup says it sees and would do: its exit code, the lines it wrote, and the name=value lines among them.
	if os.path.isfile(report):
		os.remove(report)
	code = run([setup] + SILENT + [f"/CHECK={report}"] + extra)
	lines = read(report).decode("utf-8-sig", "replace").splitlines() if os.path.isfile(report) else []
	return code, lines, dict(line.split("=", 1) for line in lines[2:] if "=" in line)


def game_install(name, work, setup, master, settings="", damage=None, extra=None, prepare=None, ask=True, give=True):
	# One silent run of the setup on a "computer without the game": a new folder for the game, and a copy of the stand-in to install it from. Returns the exit code, the folder, the stand-in's path and the setup's log.
	stand_in = stand_in_copy(master, work, name, settings, damage)
	target = os.path.join(work, name, "new game")
	if prepare:
		prepare(target)
	log = os.path.join(work, name, "setup.log")
	command = [setup] + SILENT + [f"/DIR={target}", f"/LOG={log}"]
	if ask:
		command.append("/INSTALLGAME")
	if give:
		command.append(f"/GOGSETUP={stand_in}")
	code = run(command + (extra or []), timeout=300)
	return code, target, stand_in, log_text(log)


def game_refused(name, work, setup, app_id, master, words, settings="", damage=None, extra=None, prepare=None, ask=True, run_expected=False, give=True):
	# The setup must end with an error, say why in its log, leave no game folder (or leave the one that was there as it was), and, unless run_expected, never have run the stand-in.
	target_before = None
	def prepared(target):
		nonlocal target_before
		prepare(target)
		target_before = tree(target)
	code, target, stand_in, text = game_install(name, work, setup, master, settings, damage, extra, prepared if prepare else None, ask, give)
	passed = check(code not in (0, None), f"{name}: the setup ended with {code} instead of refusing")
	passed &= check(words.lower() in text.lower(), f"{name}: the setup's log doesn't say \"{words}\"")
	if target_before is None:
		passed &= check(not os.path.exists(target), f"{name}: a game folder was left behind: {sorted(tree(target))[:6] if os.path.isdir(target) else target}")
	else:
		passed &= check(tree(target) == target_before, f"{name}: the folder that was there was changed")
	passed &= check((ran(stand_in) is not None) == run_expected, f"{name}: the stand-in was {'not ' if run_expected else ''}run")
	passed &= check(registered(app_id) is None, f"{name}: Windows' list of apps shows an install although the setup refused")
	print(f"{name}: {'refused, nothing left behind' if passed else 'FAILED'} (exit code {code})")
	return text


def kill_as_administrator(image):
	# The setup runs with an administrator's rights, so only an administrator's taskkill can end it. Where Windows would ask at the keyboard to allow that, this fails and the test says so.
	command = f"Start-Process -FilePath taskkill.exe -ArgumentList '/F','/IM','\"{image}\"' -Verb RunAs -WindowStyle Hidden -Wait"
	return run(["powershell", "-NoProfile", "-NonInteractive", "-Command", command], timeout=60)


def running(image):
	listed = subprocess.run(["tasklist", "/FI", f"IMAGENAME eq {image}", "/FO", "CSV", "/NH"], capture_output=True, timeout=60).stdout.decode("mbcs", "replace")
	return image.lower() in listed.lower()


def check_mod_in(name, folder, build):
	# The mod's files in a game folder are the build's, and the two text files carry the mod's changes.
	installed = tree(folder)
	for plugin_file in PLUGIN_FILES:
		check(installed.get("scripts\\" + plugin_file) == read(os.path.join(build, plugin_file)), f"{name}: {plugin_file} in the game isn't the build's")
	for path in glob.glob(os.path.join(build, "game", "FEARAccess", "Sounds", "*.wav")):
		check(installed.get("scripts\\fear_access_game\\fearaccess\\sounds\\" + os.path.basename(path).lower()) == read(path), f"{name}: the cue {os.path.basename(path)} in the game isn't the build's")
	for path in glob.glob(os.path.join(build, "fear_access_levels", "*.txt")):
		check(installed.get("scripts\\fear_access_levels\\" + os.path.basename(path).lower()) == read(path), f"{name}: the table {os.path.basename(path)} in the game isn't the build's")
	check(TREE_LINE in [line.strip().lower() for line in installed.get("default.archcfg", b"").splitlines()], f"{name}: Default.archcfg doesn't name the mod's folder")
	check(load_plugins_value(installed.get("dxwrapper.ini", b"")) == b"1", f"{name}: dxwrapper.ini doesn't load plugins")
	check(not any(HELPER.lower() in path for path in installed), f"{name}: the setup's helper was copied into the game")
	return installed


def game_tests(work, setup, build, app_id, checkout, archive, settings_off):
	# Everything about installing the game first, with the stand-in in GOG's place. Only a test setup takes the stand-in for GOG's setup.
	master = build_stand_in(checkout, work, archive.rstrip(b"\r\n"), settings_off)
	if not master:
		check(False, "Inno Setup's compiler wasn't found, so the stand-in for GOG's setup couldn't be built and installing the game wasn't tested")
		return None
	stage = os.path.join(work, "standin_stage")
	parts = sorted(glob.glob(os.path.join(master, STAND_IN_NAME + "-*.bin")))
	check(len(parts) == 3, f"the stand-in has {len(parts)} data files, not 3 as GOG's setup has")
	report = os.path.join(work, "game_dry_run.txt")

	if app_id != TEST_ID:
		# A real setup must not take the stand-in for GOG's.
		code, lines, values = dry_run(setup, report, [f"/DIR={os.path.join(work, 'no such game')}", f"/GOGSETUP={os.path.join(master, STAND_IN_NAME + '.exe')}"])
		passed = check("signature" in values.get("gog_setup_state", "") and "would" in values and "offer" not in values["would"], f"stand_in_refused: a real setup said of the stand-in: {values.get('gog_setup_state')!r}, and would: {values.get('would')!r}")
		print(f"stand_in_refused: {'a real setup does not take the stand-in for GOG''s setup' if passed else 'FAILED'}")
		return master

	# 1. A computer without the game: the game from the stand-in, then the mod, in one silent run.
	print("game_install:")
	code, target, stand_in, text = game_install("game_install", work, setup, master, "delay=400\r\n")
	if check(code == 0, f"game_install: the setup ended with {code}"):
		tail = ran(stand_in) or ""
		check(tail.count("\n") == 1, f"game_install: the stand-in was run {tail.count(chr(10))} times, not once")
		for switch in ("/VERYSILENT", "/SP-", "/SUPPRESSMSGBOXES", "/NORESTART", "/NOCANCEL", "/LANG=english", f'/DIR="{target}"', "/LOG="):
			check(switch.lower() in tail.lower(), f"game_install: the stand-in wasn't given {switch}: {tail.strip()}")
		installed = check_mod_in("game_install", target, build)
		for name in os.listdir(stage):
			check(installed.get(name.lower()) == read(os.path.join(stage, name)) or name.lower() in ("default.archcfg", "dxwrapper.ini"), f"game_install: the game's {name} isn't what the stand-in carries")
		check(MARK not in installed, "game_install: the file that marks an install as unfinished is still there")
		check("scripts\\fear_access_game_install.log" in installed, "game_install: the log of the game's setup wasn't kept in the scripts folder")
		check("on record" in text and "The game is installed in" in text, "game_install: the setup's log doesn't show the data files being checked and the game being found whole")
		check("Told the helper to stop" not in text, "game_install: the helper was told to stop")
		check((registered(app_id) or "").rstrip("\\").lower() == target.lower(), f"game_install: Windows' list of apps doesn't show the mod in {target}")
		code = uninstall(target)
		check(code == 0 and registered(app_id) is None, f"game_install: the mod's uninstaller ended with {code}")
		after = tree(target)
		check(all(name.lower() in after for name in os.listdir(stage)), "game_install: the mod's uninstaller removed some of the game")
		print(f"  the game ({len(os.listdir(stage))} files from the stand-in) and the mod were installed in one run; the stand-in got: {tail.strip()}")

	# 2. GOG's setup is found without being pointed to: in a folder inside the setup's own (a dry run), and beside the setup (a whole install).
	print("game_found_nearby:")
	stand_in = stand_in_copy(master, work, "game_found_nearby")
	above = os.path.join(os.path.dirname(os.path.dirname(stand_in)), os.path.basename(setup))
	shutil.copyfile(setup, above)
	target = os.path.join(work, "game_found_nearby", "new game")
	code, lines, values = dry_run(above, report, [f"/DIR={target}"])
	check(values.get("gog_setup", "").lower() == stand_in.lower() and values.get("gog_setup_state") == "ok", f"game_found_nearby: from the folder above, the setup found {values.get('gog_setup')!r} and said {values.get('gog_setup_state')!r}")
	check("offer to install the game" in values.get("would", ""), f"game_found_nearby: the setup would: {values.get('would')!r}")
	check(values.get("gog_data", "").startswith("3 files") and values.get("gog_game_bytes") == str(sum(os.path.getsize(os.path.join(stage, name)) for name in os.listdir(stage))), f"game_found_nearby: the setup read the stand-in as {values.get('gog_data')!r}, {values.get('gog_game_bytes')!r} bytes installed")
	check(ran(stand_in) is None and not os.path.exists(target), "game_found_nearby: the dry run ran the stand-in or made the folder")
	beside = os.path.join(os.path.dirname(stand_in), os.path.basename(setup))
	shutil.copyfile(setup, beside)
	code = run([beside] + SILENT + ["/INSTALLGAME", f"/DIR={target}", f"/LOG={os.path.join(work, 'game_found_nearby', 'setup.log')}"], timeout=300)
	if check(code == 0, f"game_found_nearby: the setup ended with {code}"):
		check_mod_in("game_found_nearby", target, build)
		check(os.path.isfile(os.path.join(target, "FEAR.exe")) and ran(stand_in) is not None, "game_found_nearby: the game wasn't installed from the stand-in beside the setup")
		code = uninstall(target)
		check(code == 0 and registered(app_id) is None, f"game_found_nearby: the mod's uninstaller ended with {code}")
		print("  found in a folder inside the setup's own (dry run) and beside the setup (installed)")

	# 3. What must not install the game, or must clean up after it.
	game_refused("game_not_asked_for", work, setup, app_id, master, "There is no FEAR.exe", ask=False)
	game_refused("game_setup_refuses", work, setup, app_id, master, "its exit code was 7", settings="fail=1\r\n", run_expected=True)
	text = game_refused("game_setup_fails_late", work, setup, app_id, master, "its exit code was 4", settings="fail=2\r\n", run_expected=True)
	check("uninstaller ended as: done" in text, "game_setup_fails_late: the stand-in's own uninstaller wasn't run to take the game out again")
	text = game_refused("game_not_whole", work, setup, app_id, master, "isn't whole: FEAR.exe is not in", settings="nogame=1\r\n", run_expected=True)
	check("uninstaller ended as: done" in text, "game_not_whole: the stand-in's own uninstaller wasn't run to take the game out again")
	game_refused("game_too_small", work, setup, app_id, master, "bytes and should have", settings="short=1\r\n", run_expected=True)

	def flip_a_byte(folder):
		path = os.path.join(folder, STAND_IN_NAME + "-2.bin")
		data = bytearray(read(path))
		data[len(data) // 2] ^= 0x01
		write(path, bytes(data))
	def lose_a_part(folder):
		os.remove(os.path.join(folder, STAND_IN_NAME + "-3.bin"))
	def lengthen_a_part(folder):
		with open(os.path.join(folder, STAND_IN_NAME + "-1.bin"), "ab") as part:
			part.write(b"x")
	game_refused("game_damaged_data_file", work, setup, app_id, master, "-2.bin is damaged", damage=flip_a_byte)
	game_refused("game_missing_data_file", work, setup, app_id, master, "Setup found 2 in a row", damage=lose_a_part)
	game_refused("game_wrong_size_data_file", work, setup, app_id, master, "bytes and should have", damage=lengthen_a_part)

	def something_inside(target):
		write(os.path.join(target, "someone's file.txt"), b"not the setup's to remove")
	game_refused("game_folder_not_empty", work, setup, app_id, master, "has something in it", prepare=something_inside)
	game_refused("game_no_room", work, setup, app_id, master, "free, and at least", extra=["/TESTFREE=1000000"])

	# Files that aren't GOG's setup: one with no signature, one signed by someone else. Neither is run.
	unsigned = os.path.join(work, "not_gogs", "setup_fear_made_up.exe")
	waiting = waiting_game(work)
	if waiting:
		os.makedirs(os.path.dirname(unsigned), exist_ok=True)
		shutil.copyfile(waiting, unsigned)
	else:
		write(unsigned, b"not even a program")
	target = os.path.join(work, "not_gogs", "new game")
	log = os.path.join(work, "not_gogs", "unsigned.log")
	code = run([setup] + SILENT + ["/INSTALLGAME", f"/GOGSETUP={unsigned}", f"/DIR={target}", f"/LOG={log}"], timeout=300)
	passed = check(code not in (0, None) and ("has no signature" in log_text(log) or "doesn't accept the signature" in log_text(log)) and not os.path.exists(target), f"game_setup_unsigned: a file with no signature gave exit code {code}")
	signed = find_compiler()
	log = os.path.join(work, "not_gogs", "signed.log")
	code = run([setup] + SILENT + ["/INSTALLGAME", f"/GOGSETUP={signed}", f"/DIR={target}", f"/LOG={log}"], timeout=300)
	said = [line.split("Refused: ", 1)[1] for line in log_text(log).splitlines() if "Refused: " in line]
	passed &= check(code not in (0, None) and said and ("not by GOG" in said[0] or "signature" in said[0]) and not os.path.exists(target), f"game_setup_someone_elses: another maker's signed program gave exit code {code} and: {said}")
	print(f"game_setup_not_gogs: {'refused, nothing was run' if passed else 'FAILED'} ({said[0] if said else 'nothing said'})")

	# 4. An install that is cut short by the setup itself being ended: the helper ends the stand-in, the folder is marked, and the next run clears it away and installs.
	print("game_cut_short:")
	stand_in = stand_in_copy(master, work, "game_cut_short", "delay=8000\r\n")
	target = os.path.join(work, "game_cut_short", "new game")
	log = os.path.join(work, "game_cut_short", "setup.log")
	process = subprocess.Popen([setup] + SILENT + ["/INSTALLGAME", f"/GOGSETUP={stand_in}", f"/DIR={target}", f"/LOG={log}"])
	deadline = time.time() + 90
	while not os.path.isfile(os.path.join(target, "filler1.bin")) and time.time() < deadline:
		time.sleep(0.25)
	started = check(os.path.isfile(os.path.join(target, "filler1.bin")), "game_cut_short: the stand-in never began to copy")
	kill_as_administrator(os.path.splitext(os.path.basename(setup))[0] + ".tmp")
	try:
		process.wait(timeout=60)
	except subprocess.TimeoutExpired:
		check(False, "game_cut_short: the setup couldn't be ended (this needs an administrator's rights without a question at the keyboard)")
		process.kill()
	deadline = time.time() + 30
	while (running(STAND_IN_NAME + ".tmp") or running(STAND_IN_NAME + ".exe")) and time.time() < deadline:
		time.sleep(0.5)
	if started:
		check(not running(STAND_IN_NAME + ".tmp") and not running(STAND_IN_NAME + ".exe"), "game_cut_short: the stand-in went on running after the setup was ended")
		check(os.path.isfile(os.path.join(target, MARK)) and not os.path.isfile(os.path.join(target, "filler3.bin")), "game_cut_short: the folder isn't a marked, unfinished install")
		check(registered(app_id) is None, "game_cut_short: Windows' list of apps shows an install")
		cut_short = tree(target)

		# A run that only wants to add the mod must not take this folder for a game, although FEAR.exe is in it.
		code = run([setup] + SILENT + [f"/DIR={target}", f"/LOG={log}"], timeout=300)
		check(code not in (0, None) and "didn't finish" in log_text(log) and tree(target) == cut_short, f"game_cut_short: asked to put the mod into the unfinished install, the setup ended with {code}")
		write(os.path.join(os.path.dirname(stand_in), "standin.ini"), b"[standin]\r\n")
		code = run([setup] + SILENT + ["/INSTALLGAME", f"/GOGSETUP={stand_in}", f"/DIR={target}", f"/LOG={log}"], timeout=300)
		if check(code == 0, f"game_cut_short: the second run ended with {code}"):
			installed = check_mod_in("game_cut_short", target, build)
			check(MARK not in installed and "filler3.bin" in installed and "didn't finish left in" in log_text(log), "game_cut_short: the second run didn't clear the unfinished install away and install the game whole")
			code = uninstall(target)
			check(code == 0 and registered(app_id) is None, f"game_cut_short: the mod's uninstaller ended with {code}")
			print("  ended half way, the stand-in stopped and the folder stayed marked; the next run cleared it and installed")
	return master


def version_beside(version, step):
	# A version just below the one given (step -1) or above it (step 1), as the bytes of a stamp: b"0.0.22" gives b"0.0.21" and b"0.1.0". None if there is none below.
	parts = [int(part) for part in version.decode("ascii").split(".")]
	if step > 0:
		parts[1:] = [parts[1] + 1, 0]
	elif parts[2] > 0:
		parts[2] -= 1
	elif parts[1] > 0:
		parts[1:] = [parts[1] - 1, 99]
	else:
		return None
	return ".".join(str(part) for part in parts).encode("ascii")


def plan_tests(work, setup, build, archive, settings_off):
	# What the setup says it will do to a mod that is already there, by the build it finds. The made-up builds are numbered from the version of the build under test, since the wizard compares the version first and the build number only within one version (the first release of 0.0.23 stopped here: the stamps said 0.0.22 outright).
	stamp = re.search(rb"fear_access_build (\d+\.\d+\.\d+) ", read(os.path.join(build, "fear_access.asi")))
	version = stamp.group(1) if stamp else b"0.0.22"
	older, newer = version_beside(version, -1), version_beside(version, 1)
	folder = os.path.join(work, "plans")
	make_stand_in(folder, archive, settings_off)
	report = os.path.join(work, "plans.txt")
	plugin = os.path.join(folder, "scripts", "fear_access.asi")
	cases = [
		("no mod", None, "will be installed"),
		("this same build", read(os.path.join(build, "fear_access.asi")), "This same build"),
		("a build from before builds were numbered", b"junk\x000.0.20 (an older build)\x00junk", "0.0.20 is there. It will be updated to"),
		("an older numbered build", b"junk\x00fear_access_build " + version + b" 1 0000000 2026-11-01\x00junk", "It will be updated to"),
		("a newer numbered build", b"junk\x00fear_access_build " + version + b" 999999 fffffff 2027-01-01\x00junk", "which is newer than"),
		("a newer version", b"junk\x00fear_access_build " + newer + b" 1 fffffff 2027-01-01\x00junk", "which is newer than"),
		("a file with no version in it", b"nothing to read here", "whose version Setup can't read"),
	]
	if older:
		# The version decides before the build number does.
		cases.insert(5, ("an older version with a larger build number", b"junk\x00fear_access_build " + older + b" 999999 fffffff 2027-01-01\x00junk", "It will be updated to"))
	said = 0
	for name, data, words in cases:
		if data is None:
			if os.path.isfile(plugin):
				os.remove(plugin)
		else:
			write(plugin, data)
		code, lines, values = dry_run(setup, report, [f"/DIR={folder}"])
		said += check(len(lines) >= 3 and lines[1] == "ok" and words in values.get("mod_plan", ""), f"plans: with {name} in the game, the setup said: {values.get('mod_plan')!r}")
	print(f"plans: {said} of {len(cases)} builds found in a game got the right words")


def stamp_of(build):
	# Version, build number, commit and date, as the build's plugin says them.
	found = re.search(rb"fear_access_build (\d+\.\d+\.\d+) (\d+) (\S+) (\S+)\x00", read(os.path.join(build, "fear_access.asi")))
	return (found.group(1).decode("ascii"), int(found.group(2)), found.group(3).decode("ascii"), found.group(4).decode("ascii")) if found else None


def build_program(path, code, libraries=()):
	# Builds a small program for a test from C source, and says whether that worked.
	source = os.path.splitext(path)[0] + ".c"
	write(source, code)
	result = subprocess.run([sys.executable, "-m", "ziglang", "cc", "-target", "x86_64-windows-gnu", "-O2", "-o", path, source] + [f"-l{library}" for library in libraries], capture_output=True, creationflags=0x08000000)
	return result.returncode == 0 and os.path.isfile(path)


def waiting_game(work):
	# A program named FEAR.exe that only waits, in place of a running game. Returns its path, or None if it couldn't be built. Building it runs nothing.
	path = os.path.join(work, "running_game", "FEAR.exe")
	if not os.path.isfile(path) and not build_program(path, b"#include <windows.h>\nint main(void) { Sleep(120000); return 0; }\n"):
		check(False, "the stand-in for a running game couldn't be built (pip install ziglang==0.13.0)")
		return None
	return path


def make_newer(work, tools, setup, build):
	# The next build of the same version, made up: the build under test with another number in its stamp (nothing runs its plugin), and a test setup that carries it, signed for by the key the setup under test believes. Returns the build's folder, the setup and the number, or None if it couldn't be made.
	folder = os.path.join(work, "update", "newer build")
	shutil.copytree(build, folder)
	if os.path.isfile(os.path.join(folder, "SHA256SUMS.txt")):
		os.remove(os.path.join(folder, "SHA256SUMS.txt"))
	version, number, _commit, _date = stamp_of(build)
	plugin = os.path.join(folder, "fear_access.asi")
	old, new = (f"fear_access_build {version} {which} ".encode("ascii") for which in (number, number + 1))
	write(plugin, read(plugin).replace(old, new))
	output = os.path.join(work, "update", "newer setup")
	os.makedirs(output)
	for end in (".isprivatekey", ".ispublickey"):
		key = os.path.join(os.path.dirname(setup), newest.TEST_KEY + end)
		if not os.path.isfile(key):
			check(False, f"updates: the tests' key {key} isn't beside the setup, so updates weren't tested")
			return None
		shutil.copyfile(key, os.path.join(output, os.path.basename(key)))
	result = subprocess.run([sys.executable, "-I", os.path.join(tools, "make_installer.py"), folder, "--output", output, "--test", "--allow-uncommitted"], capture_output=True, creationflags=0x08000000)
	made = glob.glob(os.path.join(output, "*_TEST.exe"))
	if not check(result.returncode == 0 and len(made) == 1, f"updates: the newer setup couldn't be built: {result.stderr.decode('utf-8', 'replace')[-400:]}"):
		return None
	return folder, made[0], number + 1


prepared_updates = {}


def updates_ready(work, tools, setup, build):
	# The newer build and what is served of it, made the first time a test asks: the build's folder, the setup, the build number and the served folder. None if they couldn't be made.
	if work not in prepared_updates:
		newer = make_newer(work, tools, setup, build)
		prepared_updates[work] = newer + (serve_updates(work, setup, build, newer),) if newer else None
	return prepared_updates[work]


def serve_updates(work, setup, build, newer):
	# What the stand-in for GitHub serves: a folder for each case, with what a release holds.
	version, number, commit, date = stamp_of(build)
	_folder, newer_setup, newer_number = newer
	private = os.path.join(os.path.dirname(newer_setup), newest.TEST_KEY + ".isprivatekey")
	served = os.path.join(work, "update", "served")

	def release(case, carried, build_number, key=private, with_setup=True):
		folder = os.path.join(served, case)
		os.makedirs(folder)
		description = newest.describe(carried, version, build_number, commit.rstrip("+"), date, folder)
		newest.sign(description, key)
		if with_setup:
			shutil.copyfile(carried, os.path.join(folder, newest.SETUP))
		return folder

	release("newer", newer_setup, newer_number)
	release("same", setup, number, with_setup=False)
	release("older", setup, number - 1, with_setup=False)
	release("no_setup", newer_setup, newer_number, with_setup=False)
	folder = release("damaged", newer_setup, newer_number)
	damaged = bytearray(read(os.path.join(folder, newest.SETUP)))
	damaged[len(damaged) // 2] ^= 0x01
	write(os.path.join(folder, newest.SETUP), bytes(damaged))

	# Signed with somebody else's key; signed and then changed, with not a byte more or less; and with no signature at all.
	other = os.path.join(work, "update", "another key")
	os.makedirs(other)
	release("other_key", newer_setup, newer_number, key=newest.test_key(other)[0])
	folder = release("changed", newer_setup, newer_number)
	description = os.path.join(folder, newest.DESCRIPTION)
	text = read(description)
	at = text.index(b"sha256=") + 7
	write(description, text[:at] + (b"0" if text[at:at + 1] != b"0" else b"1") + text[at + 1:])
	folder = release("unsigned", newer_setup, newer_number)
	os.remove(os.path.join(folder, newest.SIGNATURE))
	return served


def temporary_setups():
	# The folders setups work in. One that is left behind when they are done is a fault.
	return {name for name in os.listdir(tempfile.gettempdir()) if re.fullmatch(r"is-\w+\.tmp", name, re.IGNORECASE)}


def update_tests(work, tools, setup, build, app_id, checkout, archive, settings_off):
	# Looking for a newer build and handing over to it.
	version, number, _commit, _date = stamp_of(build)
	mine = f"{version} build {number} "
	report = os.path.join(work, "updates.txt")
	game = os.path.join(work, "update", "a game in a folder with spaces")
	make_stand_in(game, archive.rstrip(b"\r\n"), settings_off)
	if app_id != TEST_ID:
		# A real setup asks GitHub and nothing else, whatever it is told. What GitHub answers depends on the day, so it is only printed.
		server = newest.StandInServer(os.path.join(work, "update"))
		if os.path.isfile(report):
			os.remove(report)
		code = run([setup, "/VERYSILENT", "/SUPPRESSMSGBOXES", f"/CHECK={report}", f"/DIR={game}", "/TESTURL=" + server.address("newer/")])
		lines = log_text(report).splitlines()
		values = dict(line.split("=", 1) for line in lines[2:] if "=" in line)
		check(not server.asked, f"updates: a real setup asked the address it was given with /TESTURL: {server.asked[:3]}")
		check(values.get("update", "not asked") != "not asked", f"updates: a real setup didn't ask GitHub: {values.get('update')!r}")
		server.close()
		print(f"updates: a real setup asks GitHub only (exit code {code}). Today it says: {values.get('update')}")
		code, lines, values = dry_run(setup, report, [f"/DIR={game}"])
		check(values.get("update") == "not asked" and values.get("setup", "").startswith(mine), f"updates: with /NOUPDATE a real setup said: {values.get('update')!r}")
		return None

	newer = updates_ready(work, tools, setup, build)
	if not newer:
		return None
	newer_build, newer_setup, newer_number, served = newer
	theirs = f"{version} build {newer_number} "
	server = newest.StandInServer(served)
	before = temporary_setups()
	plain, lines, values = dry_run(setup, report, [f"/DIR={game}"])
	check(values.get("update") == "not asked" and not server.asked, f"updates: with no address a test setup said: {values.get('update')!r}")
	fetched = "This is the newest build. Setup fetched it from GitHub just now."
	cases = [
		# name, address, which build writes the report, words of its update line
		("newer", server.address("newer/"), theirs, fetched),
		("newer, by a redirect", server.address("elsewhere/newer/"), theirs, fetched),
		("the same", server.address("same/"), mine, "This is the newest build. Setup asked GitHub just now."),
		("older", server.address("older/"), mine, "carries a newer build than the newest on GitHub, which is"),
		("nothing there", server.address("nowhere/"), mine, "couldn't ask GitHub for a newer build (it answered with status 404)"),
		("nobody at the address", "http://127.0.0.1:9/", mine, "couldn't ask GitHub for a newer build ("),
		("no signature", server.address("unsigned/"), mine, "couldn't ask GitHub for a newer build (it answered with status 404)"),
		("another key", server.address("other_key/"), mine, "can't use the answer (it isn't signed as this project signs its builds"),
		("changed after signing", server.address("changed/"), mine, "can't use the answer (it isn't signed as this project signs its builds"),
		("a setup that isn't there", server.address("no_setup/"), mine, "but Setup couldn't fetch it ("),
		("a damaged setup", server.address("damaged/"), mine, "but Setup couldn't fetch it ("),
		("a setup cut off half way", server.address("cut/newer/"), mine, "but Setup couldn't fetch it ("),
	]
	said = 0
	for name, address, whose, words in cases:
		code, lines, values = dry_run(setup, report, [f"/DIR={game}", f"/TESTURL={address}"])
		passed = check(values.get("setup", "").startswith(whose), f"updates: {name}: the report was written by {values.get('setup')!r}")
		passed &= check(words in values.get("update", ""), f"updates: {name}: the setup said {values.get('update')!r}")
		passed &= check(len(lines) >= 3 and lines[0].lower() == game.lower() and lines[1] == "ok" and values.get("source", "").lower() == os.path.dirname(setup).lower(), f"updates: {name}: the report says folder {lines[:1]}, {lines[1:2]}, started from {values.get('source')!r}")
		passed &= check(code == plain, f"updates: {name}: the setup ended with {code}, and with {plain} when it asks nobody")
		said += passed
		if name != "newer":
			print(f"  {name}: {values.get('update')}")
	print(f"updates: {said} of {len(cases)} answers dealt with as they should be")

	# A server that takes the call and never answers holds setup up for its own time limit and no longer.
	started = time.time()
	code, lines, values = dry_run(setup, report, [f"/DIR={game}", "/TESTURL=" + server.address("silent/")])
	took = time.time() - started
	passed = check("no answer within 8 seconds" in values.get("update", "") and values.get("setup", "").startswith(mine), f"updates: with a silent server the setup said {values.get('update')!r}")
	passed &= check(took < 20, f"updates: a silent server held the setup up for {took:.0f} seconds")
	print(f"updates: a silent server {'held the setup up for its time limit only' if passed else 'FAILED'} ({took:.0f} seconds in all)")

	server.asked.clear()
	code, lines, values = dry_run(setup, report, [f"/DIR={game}", "/TESTURL=" + server.address("newer/"), "/NOUPDATE"])
	check(not server.asked and values.get("update") == "not asked" and values.get("setup", "").startswith(mine), f"updates: with /NOUPDATE the setup asked for {server.asked} and said {values.get('update')!r}")

	# A fetched setup still finds GOG's setup beside the one the player started.
	beside = os.path.join(work, "update", "beside GOG's")
	os.makedirs(beside)
	copy = os.path.join(beside, os.path.basename(setup))
	shutil.copyfile(setup, copy)
	named = os.path.join(beside, STAND_IN_NAME + ".exe")
	write(named, b"only its name matters here")
	code, lines, values = dry_run(copy, report, [f"/DIR={os.path.join(work, 'update', 'no game here')}", "/TESTURL=" + server.address("newer/")])
	check(values.get("setup", "").startswith(theirs) and values.get("gog_setup", "").lower() == named.lower() and values.get("source", "").lower() == beside.lower(), f"updates: from {beside} the fetched setup found GOG's setup at {values.get('gog_setup')!r}, started from {values.get('source')!r}")

	# A whole install and a refusal through a fetched setup.
	log = os.path.join(work, "update", "install.log")
	code = run([setup] + SILENT + [f"/DIR={game}", "/TESTURL=" + server.address("newer/"), f"/LOG={log}"])
	if check(code == 0, f"updates: installing through a fetched setup ended with {code}"):
		check_mod_in("updates", game, newer_build)
		check((registered(app_id) or "").rstrip("\\").lower() == game.lower(), "updates: Windows' list of apps doesn't show the install the fetched setup made")
		check("Handing over to" in log_text(log) and "ended with exit code 0" in log_text(log), "updates: the first setup's log doesn't say that it handed over")
		check("This is the newest build" in log_text(os.path.join(work, "update", "install_fetched.log")) or os.path.isfile(os.path.join(work, "update", "install_fetched.log")), "updates: the fetched setup left no log beside the first one's")
		code = uninstall(game)
		check(code == 0 and registered(app_id) is None, f"updates: the uninstaller ended with {code}")
		print("updates: a silent run fetched the newer setup, and that one installed its build")
	nowhere = os.path.join(work, "update", "no game here")
	refused = run([setup] + SILENT + [f"/DIR={nowhere}"])
	code = run([setup] + SILENT + [f"/DIR={nowhere}", "/TESTURL=" + server.address("newer/")])
	check(code == refused and code not in (0, None), f"updates: a fetched setup's refusal ended with {code}, the setup's own with {refused}")

	# A game for the wizard walk to start (tools/walk_wizard.py): it writes down who it was started as. Nothing here starts it.
	check(build_program(os.path.join(game, "FEAR.exe"), STARTED, ["advapi32"]), "updates: the stand-in game that says who started it couldn't be built (pip install ziglang==0.13.0)")
	server.close()

	# Every setup clears its own folder away. Another setup's tests may be running beside these, and their folders go when they end, so each folder seen now gets a while to go.
	left = temporary_setups() - before
	deadline = time.time() + 60
	while left and time.time() < deadline:
		time.sleep(0.5)
		left &= temporary_setups()
	check(not left, f"updates: setups left temporary folders behind: {sorted(left)[:5]}")
	return newer_setup


# A game that only writes down whether it was started with an administrator's rights.
STARTED = b"#include <windows.h>\n#include <stdio.h>\nint main(void) {\n\tHANDLE token;\n\tTOKEN_ELEVATION elevation = {0};\n\tDWORD size;\n\tOpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token);\n\tGetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);\n\tFILE* out = fopen(\"started.txt\", \"w\");\n\tif (out) {\n\t\tfprintf(out, \"elevated=%lu\", elevation.TokenIsElevated);\n\t\tfclose(out);\n\t}\n\treturn 0;\n}\n"


def start_test(work, tools, setup, build, app_id, archive, settings_off):
	# The game is started by the first setup, as the person who started that one, and not with the fetched one's administrator's rights.
	newer = updates_ready(work, tools, setup, build)
	if not newer:
		return
	game = os.path.join(work, "update", "a game that is started")
	make_stand_in(game, archive.rstrip(b"\r\n"), settings_off)
	if not check(build_program(os.path.join(game, "FEAR.exe"), STARTED, ["advapi32"]), "start: the stand-in game that says who started it couldn't be built (pip install ziglang==0.13.0)"):
		return
	server = newest.StandInServer(newer[3])
	code = run([setup] + SILENT + [f"/DIR={game}", "/TESTURL=" + server.address("newer/"), "/TESTSTART"])
	started_file = os.path.join(game, "started.txt")
	deadline = time.time() + 15
	while not (os.path.isfile(started_file) and read(started_file)) and time.time() < deadline:
		time.sleep(0.25)
	told = read(started_file).decode("ascii", "replace") if os.path.isfile(started_file) else "nothing"
	mine_elevated = 1 if ctypes.windll.shell32.IsUserAnAdmin() else 0
	check(code == 0 and told == f"elevated={mine_elevated}", f"start: the game started after a fetched setup (exit code {code}) says {told!r}, and this test runs with elevated={mine_elevated}")
	print(f"start: the game asked for on the fetched setup's last page was started, and says {told}")
	server.close()
	code = uninstall(game)
	check(code == 0 and registered(app_id) is None, f"start: the uninstaller ended with {code} after the start of the game")


def running_game_tests(work, setup, app_id, archive, settings_off):
	# Neither the setup nor the uninstaller changes anything while the game runs.
	stand_in = waiting_game(work)
	if not stand_in:
		return

	def game_running(_folder):
		process = subprocess.Popen([stand_in], creationflags=subprocess.CREATE_NO_WINDOW)
		time.sleep(1.0)
		def stop():
			process.kill()
			process.wait()
		return stop
	refusal("refuse_game_running", work, setup, app_id, archive, settings_off, during=game_running)

	# The uninstaller leaves the install whole.
	folder = os.path.join(work, "uninstall_while_running")
	make_stand_in(folder, archive.rstrip(b"\r\n"), settings_off)
	code = run([setup] + SILENT + [f"/DIR={folder}"])
	check(code == 0, f"uninstall_while_running: the setup ended with {code}")
	installed = tree(folder)
	stop = game_running(folder)
	try:
		code = run([os.path.join(folder, "scripts", "fear_access_uninstall", "unins000.exe")] + SILENT)
		time.sleep(2.0)
	finally:
		stop()
	passed = check(tree(folder) == installed, "uninstall_while_running: the uninstaller changed files while the game ran")
	passed &= check(registered(app_id) is not None, "uninstall_while_running: the install left Windows' list of apps while the game ran")
	print(f"uninstall_while_running: {'refused, nothing changed' if passed else 'FAILED'} (exit code {code})")
	code = uninstall(folder)
	check(code == 0 and registered(app_id) is None, f"uninstall_while_running: the uninstall afterwards ended with {code}")
	check(read(os.path.join(folder, "Default.archcfg")) == archive.rstrip(b"\r\n"), "uninstall_while_running: Default.archcfg isn't the original after the uninstall")


def main(arguments):
	gog_setup = None
	if "--gog-setup" in arguments:
		at = arguments.index("--gog-setup")
		if at + 1 >= len(arguments):
			raise SystemExit("--gog-setup needs the path of GOG's setup.")
		gog_setup = os.path.abspath(arguments[at + 1])
		arguments = arguments[:at] + arguments[at + 2:]
	part = "all"
	if "--part" in arguments:
		at = arguments.index("--part")
		part = arguments[at + 1] if at + 1 < len(arguments) else ""
		if part not in ("together", "alone"):
			raise SystemExit("--part is together or alone.")
		arguments = arguments[:at] + arguments[at + 2:]
	if len(arguments) not in (3, 4):
		print("Usage: test_installer.py <setup exe> <build folder> <game folder> [work folder] [--gog-setup <GOG's setup exe>] [--part together|alone] [--report <file>]")
		return 2
	setup, build, game = (os.path.abspath(argument) for argument in arguments[:3])
	tools = os.path.dirname(os.path.abspath(__file__))
	parent = os.path.abspath(arguments[3]) if len(arguments) == 4 else tempfile.gettempdir()

	# A plain folder, not tempfile.mkdtemp's: that one is private to whoever made it, and the setup runs as an administrator, so this tool couldn't read what the setup wrote there.
	app_id = TEST_ID if setup.lower().endswith("_test.exe") else REAL_ID
	work = os.path.join(parent, f"fear_access_setup_test_{time.strftime('%Y%m%d_%H%M%S')}_{'twin' if app_id == TEST_ID else 'real'}")
	if registered(app_id):
		raise SystemExit(f"Windows' list of apps already has this setup's entry (installed in {registered(app_id)}). The test would replace it and then remove it, so nothing was run. Use a test setup (make_installer.py --test).")
	if not os.path.isfile(setup):
		raise SystemExit(f"There's no setup at {setup}.")
	if not os.path.isfile(os.path.join(game, "FEAR.exe")):
		raise SystemExit(f"There's no FEAR.exe in {game}.")
	os.makedirs(work)
	global own_app_id, real_game
	own_app_id, real_game = app_id, game
	if app_id == REAL_ID:
		SILENT.append("/NOUPDATE")
	print(f"Testing {os.path.basename(setup)} in {work}.")
	real_before = real_game_state(game)
	archive, settings = original_files(game)
	settings_off = with_load_plugins(settings, b"0")
	if part != "alone":
		together_tests(work, tools, setup, build, game, app_id, archive, settings, settings_off, gog_setup)
	if part != "together":
		running_game_tests(work, setup, app_id, archive, settings_off)
		if app_id == TEST_ID:
			start_test(work, tools, setup, build, app_id, archive, settings_off)

	check(registered(app_id) is None, "an entry is left in Windows' list of apps at the end")
	check(real_game_state(game) == real_before, f"something changed in the real game folder {game} during the test")
	print(f"{checks} checks, {len(failures)} failed." + (" Nothing in the real game folder changed." if not failures else ""))
	for failure in failures:
		print(f"FAILED: {failure}")
	return 1 if failures else 0


def together_tests(work, tools, setup, build, game, app_id, archive, settings, settings_off, gog_setup):
	# Everything that doesn't run a program named FEAR.exe.
	line_break = b"\r\n"

	# 1. The game as GOG installs it: no line break at the end of the archive list, plugins off, no scripts folder.
	scenario("fresh", work, tools, setup, build, app_id, archive.rstrip(b"\r\n"), settings_off, expect_archive=archive.rstrip(b"\r\n"))

	# 2. The installed game as it is now, with whatever build of the mod is in it, and the player's own files in scripts.
	current_archive = read(os.path.join(game, "Default.archcfg"))
	current_settings = read(os.path.join(game, "dxwrapper.ini"))
	copies = {}
	for name in ("Default.archcfg.orig", "dxwrapper.ini.orig"):
		if os.path.isfile(os.path.join(game, name)):
			copies[name] = read(os.path.join(game, name))
	if "Default.archcfg.orig" in copies and os.path.isdir(os.path.join(game, "scripts")):
		scenario("already_installed", work, tools, setup, build, app_id, current_archive, current_settings, scripts_from=os.path.join(game, "scripts"), keep_copies=copies, expect_archive=copies["Default.archcfg.orig"])
	else:
		print("already_installed: skipped (the game has no mod installed by install.py)")

	# 3. An archive list that already ends with a line break.
	scenario("ends_with_line_break", work, tools, setup, build, app_id, archive.rstrip(b"\r\n") + line_break, settings_off, expect_archive=archive.rstrip(b"\r\n") + line_break)

	# 4. Other line endings and bytes that aren't plain letters: everything but the two changes must come through untouched.
	odd_archive = archive.rstrip(b"\r\n").replace(b"\r\n", b"\n") + b"\n" + bytes(range(0x80, 0x100)) + b".Arch00"
	odd_settings = settings_off.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
	odd_settings = b"; " + bytes(range(0x80, 0x100)) + b"\r\n" + odd_settings.replace(b"LoadPlugins", b"loadPLUGINS") + b"\r\n; LoadPlugins = 0 = no\r\nlast line with no break"
	scenario("odd_bytes", work, tools, setup, build, app_id, odd_archive, odd_settings, expect_archive=odd_archive)

	# 5. Something else changed the archive list after the install: the uninstall takes out the mod's line only, and keeps the copy of the original.
	def add_another(folder):
		with open(os.path.join(folder, "Default.archcfg"), "ab") as archive_list:
			archive_list.write(b"another_mod.Arch00\r\n")
	scenario("changed_by_something_else", work, tools, setup, build, app_id, archive.rstrip(b"\r\n"), settings_off, before_uninstall=add_another, expect_archive=archive.rstrip(b"\r\n") + line_break + b"another_mod.Arch00\r\n", expect_copy=True)

	# 6. The line is already there, written another way, and plugins are already on: nothing to change, no copies kept; the uninstall still takes the line out.
	spelled = archive.rstrip(b"\r\n") + line_break + b"  SCRIPTS\\Fear_Access_Game \t" + line_break + b"after.Arch00"
	scenario("line_already_there", work, tools, setup, build, app_id, spelled, with_load_plugins(settings, b"1"), expect_archive=archive.rstrip(b"\r\n") + line_break + b"after.Arch00")

	# What the setup must refuse.
	def no_game(folder):
		os.remove(os.path.join(folder, "FEAR.exe"))
	def no_wrapper(folder):
		os.remove(os.path.join(folder, "dxwrapper.dll"))
		os.remove(os.path.join(folder, "dxwrapper.ini"))
	def no_archive_list(folder):
		os.remove(os.path.join(folder, "Default.archcfg"))
	def no_setting(folder):
		write(os.path.join(folder, "dxwrapper.ini"), b"[Plugins]\r\nLoadCustomDllPath = \r\n")
	def no_folder(folder):
		shutil.rmtree(folder)
	def read_only(folder):
		os.chmod(os.path.join(folder, "Default.archcfg"), 0o444)
	def writable_again(folder):
		os.chmod(os.path.join(folder, "Default.archcfg"), 0o666)
	def old_plugin(folder):
		write(os.path.join(folder, "scripts", "fear_access.asi"), b"an old plugin")
	def plugin_in_use(folder):
		# Held open the way Windows holds a loaded plugin: others may read the file, nobody may write it.
		create_file = ctypes.windll.kernel32.CreateFileW
		create_file.restype = ctypes.c_void_p
		create_file.argtypes = [ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
		generic_read, share_read, open_existing = 0x80000000, 0x1, 3
		handle = create_file(os.path.join(folder, "scripts", "fear_access.asi"), generic_read, share_read, None, open_existing, 0, None)
		if handle is None or handle == ctypes.c_void_p(-1).value:
			raise SystemExit("Couldn't hold the stand-in plugin open.")
		return lambda: ctypes.windll.kernel32.CloseHandle(ctypes.c_void_p(handle))

	refusal("refuse_no_game", work, setup, app_id, archive, settings_off, damage=no_game)
	refusal("refuse_no_folder", work, setup, app_id, archive, settings_off, damage=no_folder)
	refusal("refuse_no_dxwrapper", work, setup, app_id, archive, settings_off, damage=no_wrapper)
	refusal("refuse_no_archive_list", work, setup, app_id, archive, settings_off, damage=no_archive_list)
	refusal("refuse_no_loadplugins_line", work, setup, app_id, archive, settings_off, damage=no_setting)
	refusal("refuse_read_only", work, setup, app_id, archive, settings_off, damage=read_only)
	writable_again(os.path.join(work, "refuse_read_only"))

	refusal("refuse_plugin_in_use", work, setup, app_id, archive, settings_off, damage=old_plugin, during=plugin_in_use)

	# The dry run: which folder the setup finds by itself (the one GOG's setup recorded, where the real game is), and whether it would take it. It only looks; the check at the end proves it.
	report = os.path.join(work, "dry_run.txt")
	code, lines, values = dry_run(setup, report, [])
	try:
		with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, "SOFTWARE\\GOG.com\\Games\\1423058413", 0, winreg.KEY_READ | winreg.KEY_WOW64_32KEY) as key:
			recorded = winreg.QueryValueEx(key, "path")[0].rstrip("\\")
	except OSError:
		recorded = None
	passed = check(len(lines) >= 3 and values.get("setup", "").startswith("0.") and "would" in values, f"dry_run: the setup wrote {len(lines)} lines, and of itself: {values.get('setup')!r}")
	if passed and recorded:
		passed &= check(lines[0].lower() == recorded.lower(), f"dry_run: the setup found {lines[0]} where GOG's setup recorded {recorded}")
		passed &= check(lines[0].lower() == game.lower(), f"dry_run: the setup found {lines[0]}, not the game folder given to this tool")
		passed &= check(lines[1] == "ok", f"dry_run: the setup wouldn't install into the real game: {lines[1]}")
	elif passed:
		passed &= check(lines[1].startswith("F.E.A.R. was not found"), f"dry_run: with no folder recorded by GOG's setup, the setup said: {lines[1]}")
	print(f"dry_run: {'the setup finds ' + lines[0] + ' by itself and would install there' if passed and recorded else ('says the game was not found, as it should' if passed else 'FAILED')} (exit code {code})")
	if passed and recorded:
		check(values.get("would") == "install the mod into the game it found" and values.get("mod_plan"), f"dry_run: for the real game the setup would: {values.get('would')!r}, and said of the mod there: {values.get('mod_plan')!r}")
		print(f"  of the mod in the real game it says: {values.get('mod_plan')}")
	other = os.path.join(work, "refuse_no_game")
	code, lines, values = dry_run(setup, report, [f"/DIR={other}"])
	check(len(lines) >= 3 and lines[0].lower() == other.lower() and lines[1].startswith("There is no FEAR.exe") and values.get("mod_plan") == "", "dry_run: a folder with no game wasn't reported as such")

	# Installing the game first, with the stand-in in GOG's place, and what the setup says of a mod that is already there.
	checkout = os.path.dirname(tools)
	game_tests(work, setup, build, app_id, checkout, archive, settings_off)
	plan_tests(work, setup, build, archive, settings_off)
	update_tests(work, tools, setup, build, app_id, checkout, archive, settings_off)

	# GOG's real setup is only looked at, never run: the setup must know it as the build it was written against.
	if gog_setup:
		code, lines, values = dry_run(setup, report, [f"/DIR={other}", f"/GOGSETUP={gog_setup}"])
		passed = check(values.get("gog_setup_state") == "ok" and "2.1.0.7 (80111)" in values.get("gog_setup_is", ""), f"gog_setup: the setup said of GOG's own setup: {values.get('gog_setup_state')!r}, {values.get('gog_setup_is')!r}")
		passed &= check(values.get("gog_data") == "3 files, 9454311361 bytes" and values.get("gog_game_bytes") == "16777939672", f"gog_setup: the setup read GOG's setup as {values.get('gog_data')!r}, {values.get('gog_game_bytes')!r} bytes installed")
		passed &= check("offer to install the game" in values.get("would", ""), f"gog_setup: with no game in the folder and GOG's setup given, the setup would: {values.get('would')!r}")
		print(f"gog_setup: {'known as ' + values.get('gog_setup_is', '') + ', signed by ' + values.get('gog_signer', '') if passed else 'FAILED'} (only looked at, not run)")


if __name__ == "__main__":
	given = sys.argv[1:]
	report_file = None
	if "--report" in given:
		place = given.index("--report")
		if place + 1 >= len(given):
			raise SystemExit("--report needs the name of a file.")
		report_file = open(given[place + 1], "w", encoding="utf-8", buffering=1)
		sys.stdout = sys.stderr = report_file
		given = given[:place] + given[place + 2:]
	code = 1
	try:
		code = main(given)
	except SystemExit as stopped:
		if isinstance(stopped.code, int):
			code = stopped.code
		elif stopped.code is not None:
			print(stopped.code)
	except Exception:  # noqa: BLE001
		traceback.print_exc()
	finally:
		# If the tool stopped half way, the stand-in install it was working on mustn't stay registered in Windows.
		left = registered(own_app_id) if own_app_id else None
		if left:
			print(f"An install in {left} was still registered when the tool stopped; its uninstaller ended with {uninstall(left.rstrip(chr(92)))}.")
		if report_file:
			print(f"exit {code}")
			report_file.close()
			sys.stdout, sys.stderr = sys.__stdout__, sys.__stderr__
	sys.exit(code)
