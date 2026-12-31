# make_installer.py builds the setup wizard for F.E.A.R. Access (installer/fear_access.iss) with Inno Setup 6, and writes a short text file beside it saying exactly what it carries.
#
# It packs the build in the folder it's given, and that folder must be given: it never falls back to this checkout's own build folder, which holds whatever was compiled last. If the folder has a SHA256SUMS.txt (lines of "<sha-256>  <path with forward slashes>"), every file is checked against it first, so a build set aside can't have drifted.
#
# Which build to pack: the setup carries the latest committed build, proven in the game or not, and its information page carries the plugin's own words about itself, which say whether that build has run in the game. tools/release_setup.py does that for every release. Don't pack anything that isn't a commit: a build made from source with uncommitted changes says so in its stamp (a "+" after the commit) and is refused unless --allow-uncommitted is given, which is for trying things out and marks the file's name.
#
# Usage: python -I tools/make_installer.py <build folder> [--date 2026-12-28 --commit ad0a28d] [--output <folder>] [--test] [--allow-uncommitted] [--note "text"]
# A build made since 0.0.22 says itself which commit it is from (tools/build_stamp.py), and --date and --commit are then not needed; if given, they must agree with it. For an older build both must be given. The output folder defaults to dist in this checkout. --test gives the setup an identity of its own in Windows' list of apps, for tools/test_installer.py, lets it take the tests' made-up setup for GOG's, and has it look for newer builds only where a test says, signed with the tests' own key (setup_test.ispublickey in the output folder, made there if it isn't). --note adds a line to the text file (say there what was checked with this build, and how).
# Inno Setup's compiler comes from the ISCC environment variable, the PATH, or its usual install folders (winget install -e --id JRSoftware.InnoSetup).

import argparse
import glob
import os
import re
import subprocess
import sys
import tempfile

# This tool is run with -I, which leaves its own folder out of where Python looks; its neighbour is wanted.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import newest  # noqa: E402
from newest import sha256  # noqa: E402

PLUGIN_FILES = ["fear_access.asi", "fear_access_speech.exe", "prism.dll"]
# Setup's own helper (src/setup_helper/setup_helper.c). Setup runs it from its temporary folder; it is never copied into the game.
HELPER = "fear_access_wizard_helper.exe"
CUES = os.path.join("game", "FEARAccess", "Sounds")
TABLES = "fear_access_levels"


def licences(checkout):
	# The licences of all that the setup carries: the mod's own, Prism's with those of the pieces of other projects inside it, those of the compiler's runtime that is linked into the programs, and where the recorded sounds come from. The runtime's texts are the ones that come with Zig 0.13.0, but for mingw-w64's, which is that project's own text for finished programs (COPYING.MinGW-w64-runtime.txt).
	prism = os.path.join(checkout, "third_party", "prism")
	notice = os.path.join(prism, "NOTICE")
	if not os.path.isfile(notice):
		raise SystemExit(f"Prism's notice isn't at {notice}, and the setup has to carry it. Run build.cmd, which fetches Prism.")
	own = [os.path.join(checkout, name) for name in ("NOTICE.md", "LICENSE")]
	parts = ["F.E.A.R. Access is free software under the GNU Affero General Public License, version 3 or later, with an added permission: its notice and that licence come first. The mod speaks through Prism, version 0.18.3 (prism.dll), which is under the Mozilla Public License 2.0; Prism's source is at https://github.com/ethindp/prism. Prism's own notice and the licences it names come next, then those of the small parts of the compiler's runtime (mingw-w64's, LLVM's and Zig's) that are inside the mod's programs, and last where the recorded sounds come from."]
	paths = own + [notice]
	for root, folders, files in os.walk(os.path.join(prism, "LICENSES")):
		folders.sort()
		paths += [os.path.join(root, name) for name in sorted(files)]
	runtime = [os.path.join(checkout, "installer", "licences", name) for name in ("mingw-w64.txt", "llvm.txt", "zig.txt")]
	paths += runtime + [os.path.join(checkout, "sounds", "CREDITS.md")]
	for path in paths:
		with open(path, "r", encoding="utf-8", errors="replace") as source:
			text = source.read().strip("\n")
		if path in own:
			name = "F.E.A.R. Access: " + os.path.basename(path)
		elif path in runtime:
			name = "The compiler's runtime: " + os.path.basename(path)
		elif path.endswith("CREDITS.md"):
			name = "Recorded sounds"
		else:
			name = "Prism: " + os.path.relpath(path, prism).replace(os.sep, "/")
		parts.append(f"{'=' * 20} {name} {'=' * 20}\n\n{text}")
	return "\n\n\n".join(parts) + "\n"


def built_version(plugin):
	# What the plugin says about itself: its version, the whole line it logs, and (since 0.0.22) the stamp the build scripts gave it: build number, commit, date. The last three are None for a build without a stamp.
	with open(plugin, "rb") as plugin_file:
		data = plugin_file.read()
	found = re.search(rb"((0\.\d+\.\d+) \([^)\x00]*\))", data)
	if not found:
		raise SystemExit(f"{plugin} doesn't say which version it is.")
	version, text = found.group(2).decode("ascii"), found.group(1).decode("latin-1")
	stamp = re.search(rb"fear_access_build ([0-9.]+) (\d+) ([0-9a-f]{7,40}\+?|unknown) (\d{4}-\d{2}-\d{2}|unknown)\x00", data)
	if not stamp:
		return version, text, None, None, None
	if stamp.group(1).decode("ascii") != version:
		raise SystemExit(f"{plugin} says it is version {version} in one place and {stamp.group(1).decode('ascii')} in another.")
	return version, text, int(stamp.group(2)), stamp.group(3).decode("ascii"), stamp.group(4).decode("ascii")


def payload_files(build):
	missing = [name for name in PLUGIN_FILES + [HELPER] if not os.path.isfile(os.path.join(build, name))]
	if missing:
		raise SystemExit(f"{build} is missing {', '.join(missing)}.")
	cues = sorted(glob.glob(os.path.join(build, CUES, "*.wav")))
	tables = sorted(glob.glob(os.path.join(build, TABLES, "*.txt")))
	if not cues:
		raise SystemExit(f"{build} has no sound cues in {CUES}.")
	if not tables:
		raise SystemExit(f"{build} has no level name tables in {TABLES}.")
	return [os.path.join(build, name) for name in PLUGIN_FILES] + cues + tables


def check_sums(build, files):
	sums_path = os.path.join(build, "SHA256SUMS.txt")
	if not os.path.isfile(sums_path):
		print("Note: the build folder has no SHA256SUMS.txt, so its files are packed as they are, unchecked.")
		return
	expected = {}
	with open(sums_path, "r", encoding="ascii") as sums:
		for line in sums:
			parts = line.strip().split(None, 1)
			if len(parts) == 2:
				expected[parts[1].replace("\\", "/")] = parts[0].lower()
	for path in files:
		name = os.path.relpath(path, build).replace("\\", "/")
		if name not in expected:
			raise SystemExit(f"{name} isn't listed in SHA256SUMS.txt.")
		if sha256(path) != expected[name]:
			raise SystemExit(f"{name} has changed since SHA256SUMS.txt was written.")
	extra = sorted(set(expected) - {os.path.relpath(path, build).replace("\\", "/") for path in files})
	if extra:
		raise SystemExit(f"SHA256SUMS.txt lists files the setup wouldn't pack: {', '.join(extra)}.")
	print(f"All {len(files)} files match SHA256SUMS.txt.")


def main(arguments):
	parser = argparse.ArgumentParser(prog="make_installer.py", description="Builds the setup wizard for F.E.A.R. Access from a build folder.")
	parser.add_argument("build", help="the folder with the build to pack")
	parser.add_argument("--date", help="the date of the build's commit, like 2026-12-28 (only for a build that doesn't say it itself)")
	parser.add_argument("--commit", help="the build's commit, like ad0a28d (only for a build that doesn't say it itself)")
	parser.add_argument("--output", help="the folder to build into (dist in this checkout if not given)")
	parser.add_argument("--test", action="store_true", help="a test setup, with its own entry in Windows' list of apps")
	parser.add_argument("--allow-uncommitted", action="store_true", help="pack a build made from source with uncommitted changes, for trying things out")
	parser.add_argument("--note", help="a line for the text file beside the setup")
	options = parser.parse_args(arguments)

	checkout = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
	build = os.path.abspath(options.build)
	output = os.path.abspath(options.output) if options.output else os.path.join(checkout, "dist")
	files = payload_files(build)
	helper = os.path.join(build, HELPER)
	check_sums(build, files + [helper])
	version, version_text, number, commit, date = built_version(os.path.join(build, "fear_access.asi"))
	if commit in (None, "unknown"):
		if not options.date or not options.commit:
			raise SystemExit("This build doesn't say which commit it was made from. Give --date and --commit.")
		number, commit, date = number or 0, options.commit, options.date
	else:
		if (options.commit and not commit.rstrip("+").startswith(options.commit[:7])) or (options.date and options.date != date):
			raise SystemExit(f"The build says it was made from commit {commit} of {date}, not from {options.commit} of {options.date}.")
	if not re.fullmatch(r"\d{4}-\d{2}-\d{2}", date) or not re.fullmatch(r"[0-9a-f]{7,40}\+?", commit):
		raise SystemExit("Give the date as 2026-12-28 and the commit as its hexadecimal name, like ad0a28d.")
	uncommitted = commit.endswith("+")
	if uncommitted and not options.allow_uncommitted:
		raise SystemExit(f"This build was made from source with changes that weren't committed (its stamp says {commit}). Commit, build again and pack that; or give --allow-uncommitted to try something out.")
	name = f"fear_access_setup_{version}_{date}_{commit.rstrip('+')[:7]}" + ("_uncommitted" if uncommitted else "") + ("_TEST" if options.test else "")
	os.makedirs(output, exist_ok=True)

	with tempfile.TemporaryDirectory() as work:
		# The information page and the readme that gets installed are one text, with what the build says about itself filled in.
		with open(os.path.join(checkout, "installer", "readme.txt"), "r", encoding="utf-8") as source:
			text = source.read()
		for mark, value in (("@VERSION@", version), ("@DATE@", date), ("@BUILD@", str(number)), ("@COMMIT@", commit), ("@VERSIONTEXT@", version_text)):
			text = text.replace(mark, value)
		readme = os.path.join(work, "fear_access_readme.txt")
		with open(readme, "w", encoding="utf-8", newline="\r\n") as target:
			target.write(text)
		licence_file = os.path.join(work, "fear_access_licences.txt")
		with open(licence_file, "w", encoding="utf-8", newline="\r\n") as target:
			target.write(licences(checkout))
		update_key = newest.test_key(output)[1] if options.test else newest.PUBLIC_KEY
		command = [newest.find_inno("ISCC.exe"), "/Q", f"/DLicences={licence_file}", f"/DUpdateKey={update_key}", f"/DPayload={build}", f"/DModVersion={version}", f"/DReadme={readme}", f"/DOutputName={name}", f"/DOutputFolder={output}", f"/DAsiSha256={sha256(os.path.join(build, 'fear_access.asi'))}", f"/DBuildCommit={commit}", f"/DBuildDate={date}", f"/DBuildNumber={number}"]
		if options.test:
			command.append("/DTestSetup")
		command.append(os.path.join(checkout, "installer", "fear_access.iss"))
		result = subprocess.run(command)
		if result.returncode != 0:
			raise SystemExit(f"Inno Setup's compiler failed (exit code {result.returncode}).")

	setup = os.path.join(output, name + ".exe")
	# Releases carry the setup under one name that never changes, so that is the name the commands below use.
	called = name + ".exe" if options.test else newest.SETUP
	game = "C:\\GOG Games\\F.E.A.R. Platinum Collection"
	lines = [
		"F.E.A.R. Access setup" + (" (a test setup: it shows in Windows' list of apps under its own name, and takes the tests' made-up setup for GOG's)" if options.test else ""),
		"",
		f"File: {called}",
		f"Size: {os.path.getsize(setup)} bytes",
		f"SHA-256: {sha256(setup)}",
		"",
		f"It carries the mod's build {number}, made from commit {commit} of {date}. What that build says about itself: {version_text}",
		"Each time it starts, it asks GitHub for the project's newest release. If the build there is newer, it fetches that setup and hands over to it; if GitHub can't be reached, or the answer isn't signed with the project's key, it goes on with the build it carries and says why. /NOUPDATE makes it use the build it carries without asking.",
	]
	if options.note:
		lines.append(options.note)
	lines += [
		"",
		"It needs the GOG release of F.E.A.R. (F.E.A.R. Platinum Collection), and the game closed. If the mod is already in the game, it says which build it found and replaces it.",
		"If the game isn't installed, it offers to install it from GOG's own setup files (setup_f.e.a.r._platinum_collection_....exe with its .bin files), which it looks for in its own folder, the folders in it, the folder above, the folders in that, and Downloads. It runs GOG's setup with no window of GOG's and shows the progress itself.",
		"",
		"To install the mod without any questions (the folder is the game's):",
		f'{called} /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /DIR="{game}"',
		"",
		"To install the game and then the mod without any questions, on a computer without the game (/GOGSETUP and /DIR can be left out: GOG's setup is then looked for as above, and the game goes where GOG puts it). Without /INSTALLGAME a silent run never installs the game:",
		f'{called} /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /INSTALLGAME /GOGSETUP="<GOG\'s setup .exe>" /DIR="{game}"',
		"",
		"To remove the mod without any questions:",
		f'"{game}\\scripts\\fear_access_uninstall\\unins000.exe" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART',
		"",
		"To ask it what it sees and would do, without installing anything. It writes a text file (UTF-8): the game folder it finds, then ok or what is wrong with it, then lines of name=value: the build it carries, what would happen to a mod already there, what came of asking GitHub for a newer build, and which setup of GOG's it found and what it makes of it:",
		f'{called} /VERYSILENT /SUPPRESSMSGBOXES /CHECK="%TEMP%\\fear_access_check.txt"',
		"",
		"The files it puts in the game's scripts folder, with their SHA-256:",
	]
	for path in files:
		lines.append(f"{sha256(path)}  {os.path.relpath(path, build).replace(os.sep, '/')}")
	lines += ["", "Its own helper program, which it runs from its temporary folder and never copies into the game:", f"{sha256(helper)}  {HELPER}"]
	with open(os.path.join(output, name + ".txt"), "w", encoding="utf-8", newline="\r\n") as manifest:
		manifest.write("\n".join(lines) + "\n")
	print(f"Built {setup} ({os.path.getsize(setup)} bytes) and {name}.txt beside it. It carries build {number}, commit {commit}: {version_text}")
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
