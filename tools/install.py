# install.py puts a build into the game: the plugin, the speech helper and Prism in the game's scripts folder (DxWrapper loads plugins from there once dxwrapper.ini has LoadPlugins = 1), the level name tables in scripts\fear_access_levels, and the sound cues in scripts\fear_access_game\FEARAccess\Sounds, a folder the game reads as one of its own resource trees once its archive list, Default.archcfg, names it. Before changing either of the game's own files for the first time, it keeps the original beside it as .orig.
#
# Before copying, the installed build (the plugin's files and the sound folder) is kept in scripts\fear_access_previous, so a build that doesn't start can be undone by copying those back. It says which version it's installing, read from the plugin itself. To install an older build, build it from its tag (v0.0.17 and so on) in a worktree of its own and run that worktree's install.py.
#
# Usage: python -I tools/install.py "<game folder>" [build folder]
# The build folder defaults to this checkout's build; give another to install an older build made in its own worktree.
# The game must be closed: its files are in use while it runs.

import glob
import os
import re
import shutil
import subprocess
import sys

# The folder the game reads as a resource tree, as Default.archcfg names it (relative to the game folder), and where the cues sit inside it: the engine finds them as FEARAccess\Sounds\<cue>.wav.
TREE = "scripts\\fear_access_game"
CUES_IN_TREE = os.path.join("FEARAccess", "Sounds")

PLUGIN_FILES = ["fear_access.asi", "fear_access_speech.exe", "prism.dll"]
# The builds' symbols, which went into the game too until 0.0.23. Nothing there reads them, and they name folders of the computer the mod was built on; they stay with the build now.
OLD_SYMBOLS = ["fear_access.pdb", "fear_access_speech.pdb"]


def game_running():
	listing = subprocess.run(["tasklist", "/FI", "IMAGENAME eq FEAR.exe", "/NH"], capture_output=True, text=True).stdout
	return "fear.exe" in listing.lower()


def keep_original(path):
	backup = path + ".orig"
	if not os.path.exists(backup):
		shutil.copy2(path, backup)
		print(f"Kept the game's own {os.path.basename(path)} as {os.path.basename(backup)}.")


def name_tree_in_archive_list(game):
	path = os.path.join(game, "Default.archcfg")
	with open(path, "rb") as archive_list:
		data = archive_list.read()
	# Both files are handled as bytes, as the setup wizard handles them (installer/fear_access.iss), so whatever line endings and odd characters they hold come through untouched.
	lines = [line.strip() for line in data.splitlines()]
	if any(line.lower() == TREE.lower().encode("latin-1") for line in lines):
		print("Default.archcfg already names the sound folder.")
		return
	keep_original(path)
	# The game's own list ends without a line break: one goes in first, so the folder gets a line of its own and the last archive (patch 1.08's game code) keeps its name.
	if data and not data.endswith(b"\n"):
		data += b"\r\n"
	data += TREE.encode("latin-1") + b"\r\n"
	with open(path, "wb") as archive_list:
		archive_list.write(data)
	print(f"Default.archcfg now names {TREE}, after the game's own {len([line for line in lines if line])} archives.")


def check_plugin_loading(game):
	path = os.path.join(game, "dxwrapper.ini")
	if not os.path.isfile(path):
		print("Warning: there's no dxwrapper.ini, so nothing will load the plugin. The GOG release ships one.")
		return
	with open(path, "rb") as settings:
		data = settings.read()
	start = 0
	for line in data.splitlines(keepends=True):
		body = line.rstrip(b"\r\n")
		parts = body.split(b"=")
		if len(parts) == 2 and parts[0].strip().lower() == b"loadplugins":
			if parts[1].strip() == b"1":
				print("dxwrapper.ini loads plugins.")
				return
			keep_original(path)

			# Only the value changes: the rest of the line and of the file stay as they were.
			with open(path, "wb") as settings:
				settings.write(data[:start] + parts[0] + b"= 1" + data[start + len(body):])
			print("dxwrapper.ini now loads plugins (LoadPlugins = 1).")
			return
		start += len(line)
	print("Warning: dxwrapper.ini has no LoadPlugins line, so the plugin may not load.")


def built_version(plugin):
	with open(plugin, "rb") as plugin_file:
		found = re.search(rb"(0\.\d+\.\d+ \([^)\x00]*\))", plugin_file.read())
	return found.group(1).decode("latin-1") if found else "an unknown version"


def keep_previous(game, scripts):
	previous = os.path.join(scripts, "fear_access_previous")
	if not os.path.isfile(os.path.join(scripts, "fear_access.asi")):
		return
	if os.path.isdir(previous):
		shutil.rmtree(previous)
	os.makedirs(previous)
	for name in PLUGIN_FILES + OLD_SYMBOLS:
		source = os.path.join(scripts, name)
		if os.path.isfile(source):
			shutil.copy2(source, os.path.join(previous, name))
	tree = os.path.join(game, TREE)
	if os.path.isdir(tree):
		shutil.copytree(tree, os.path.join(previous, "fear_access_game"))
	print(f"Kept the build that was installed ({built_version(os.path.join(scripts, 'fear_access.asi'))}) in {previous}.")


def copy_files(sources, folder):
	os.makedirs(folder, exist_ok=True)
	for source in sources:
		shutil.copy2(source, os.path.join(folder, os.path.basename(source)))
	return len(sources)


def main(arguments):
	if len(arguments) not in (1, 2):
		print('Usage: install.py "<game folder>" [build folder]')
		return 2
	game = arguments[0]
	build = arguments[1] if len(arguments) == 2 else os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "build")
	if not os.path.isfile(os.path.join(game, "FEAR.exe")):
		print(f"There's no FEAR.exe in {game}. Give the folder the game is installed in.")
		return 1
	if game_running():
		print("F.E.A.R. is running. Close it first: its files are in use while it runs.")
		return 1
	missing = [name for name in PLUGIN_FILES if not os.path.isfile(os.path.join(build, name))]
	if missing:
		print(f"The build is missing {', '.join(missing)}. Run build.cmd first.")
		return 1
	cues = sorted(glob.glob(os.path.join(build, "game", CUES_IN_TREE, "*.wav")))
	if not cues:
		print("There are no sound cues in the build. Run tools/make_sounds.py first.")
		return 1

	scripts = os.path.join(game, "scripts")
	print(f"Installing {built_version(os.path.join(build, 'fear_access.asi'))}.")
	keep_previous(game, scripts)
	copy_files([os.path.join(build, name) for name in PLUGIN_FILES], scripts)
	print(f"Copied the plugin, the speech helper and Prism into {scripts}.")
	for name in OLD_SYMBOLS:
		if os.path.isfile(os.path.join(scripts, name)):
			os.remove(os.path.join(scripts, name))
	count = copy_files(cues, os.path.join(game, TREE, CUES_IN_TREE))
	print(f"Copied {count} sound cues into {os.path.join(game, TREE, CUES_IN_TREE)}.")
	tables = sorted(glob.glob(os.path.join(build, "fear_access_levels", "*.txt")))
	if tables:
		copy_files(tables, os.path.join(scripts, "fear_access_levels"))
		print(f"Copied {len(tables)} level name tables.")
	else:
		print("No level name tables in the build (tools/make_level_names.py makes them); the ones already installed stay.")

	# Before build 0.0.17 the plugin played its cues itself, from scripts\fear_access_sounds; the game plays them now, from the tree above.
	old_cues = os.path.join(scripts, "fear_access_sounds")
	if os.path.isdir(old_cues):
		shutil.rmtree(old_cues)
		print("Removed the old scripts\\fear_access_sounds folder, which nothing uses any more.")

	name_tree_in_archive_list(game)
	check_plugin_loading(game)
	print("Installed. To undo: close the game, copy scripts\\fear_access_previous's files back into scripts (its fear_access_game folder over scripts\\fear_access_game), and if the game won't start at all, copy Default.archcfg.orig over Default.archcfg.")
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
