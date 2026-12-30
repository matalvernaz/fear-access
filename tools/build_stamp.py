# build_stamp.py writes a small C header saying which commit the source is at, for the plugin to carry: the build scripts run it before they compile, and src/plugin/plugin.c puts the words into the plugin. The setup wizard (installer/fear_access.iss) reads them out of an installed plugin to say which build is there and whether the one it carries is newer.
#
# The build number is how many commits the source has, counted on from the builds made before this repository began: on a history that only ever grows, a larger number is a newer build. A "+" after the commit means the source had changes that weren't committed when it was built. Without git, or outside a checkout, everything is "unknown" and the number 0, and the build still works.
#
# Usage: python -I tools/build_stamp.py <header file to write>

import os
import subprocess
import sys

# This repository begins with the code as it stood after its first builds, which had numbers below this one. A build must never get a smaller number than one that is already in somebody's game: setups take only a larger one for newer.
COUNTED_BEFORE = 100


def git(checkout, *arguments):
	try:
		result = subprocess.run(["git", "-C", checkout] + list(arguments), capture_output=True, text=True, timeout=60)
	except (OSError, subprocess.TimeoutExpired):
		return None
	return result.stdout.strip() if result.returncode == 0 else None


def number(checkout):
	# The build number of the commit the source is at, as text; "0" if git can't tell.
	commits = git(checkout, "rev-list", "--count", "HEAD")
	return str(COUNTED_BEFORE + int(commits)) if commits and commits.isdigit() else "0"


def stamp(checkout):
	commit = git(checkout, "rev-parse", "--short=7", "HEAD")
	count = number(checkout)
	date = git(checkout, "show", "-s", "--format=%cs", "HEAD")
	changes = git(checkout, "status", "--porcelain")
	if not commit or count == "0" or not date or changes is None:
		return "unknown", "0", "unknown"
	return commit + ("+" if changes else ""), count, date


def main(arguments):
	if len(arguments) != 1:
		print("Usage: build_stamp.py <header file to write>")
		return 2
	checkout = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
	commit, count, date = stamp(checkout)
	text = (
		"// Written by tools/build_stamp.py on every build: the commit the source was at. Never committed.\n"
		f'#define BUILD_COMMIT "{commit}"\n'
		f'#define BUILD_NUMBER "{count}"\n'
		f'#define BUILD_DATE "{date}"\n'
	)
	os.makedirs(os.path.dirname(os.path.abspath(arguments[0])), exist_ok=True)
	with open(arguments[0], "w", encoding="ascii", newline="\n") as header:
		header.write(text)
	print(f"Build {count}, commit {commit}, {date}.")
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
