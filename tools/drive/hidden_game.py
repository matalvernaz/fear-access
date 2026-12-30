"""The copy of the game that hidden test runs use.

A hidden run (drive.py start --hidden) needs a Direct3D that works on a desktop nobody sees.
Plain Direct3D 9, which the game asks for, makes no device there: Windows refuses it on any
desktop that isn't the one in use. Direct3D 9Ex does make one. DxWrapper, the wrapper GOG
ships with the game, can hand a Direct3D 9 game a 9Ex device since its release 1.10 (the
setting D3d9to9Ex); the build GOG ships (1.2.7500.25) is older and can't.

So a hidden run never uses the installed game. It uses a copy that differs from it in three
things only: the two wrapper files (d3d9.dll and dxwrapper.dll, from the wrapper's own
release) and one more line in dxwrapper.ini. The installed game is only read, never changed.
What a hidden run shows is therefore the mod's own logic, by its log; it says nothing about
how the installed game starts or draws.

    python -I tools/drive/hidden_game.py make --wrapper <folder the release was unpacked into>
    python -I tools/drive/hidden_game.py check
    python -I tools/drive/hidden_game.py where

The wrapper's release is fetched by hand, into a new empty folder, and looked at by Windows
Defender before and after unpacking:

    gh release download v1.10.8800.25 -R elishacloud/dxwrapper -p dxwrapper.zip -D <new folder>

"make" takes the two files from the unpacked release only if they are byte for byte the ones
this was tried with (their SHA-256 is below), copies the game's top-level files (about 5.5 GB;
the expansions and the movies are left out), and then says how to put the mod in.
"""

import argparse
import hashlib
import os
import shutil
import subprocess
import sys

DEFAULT_GAME = r"C:\GOG Games\F.E.A.R. Platinum Collection"
MARKER = "hidden-test-copy.txt"

WRAPPER_RELEASE = "DxWrapper v1.10.8800.25 (github.com/elishacloud/dxwrapper, dxwrapper.zip)"
WRAPPER_ARCHIVE_SHA256 = "e6258c16630ff5b8ad4659e6864271df2150400795e11ba1970052a54a667e04"
# name in the game folder: (where it is in the unpacked release, its SHA-256)
WRAPPER_FILES = {
    "d3d9.dll": (os.path.join("Stub", "d3d9.dll"), "09162a4bfc040f80f7c19ae62ad0459279b8e5a9eb355f525f38bc273ea26ddf"),
    "dxwrapper.dll": ("dxwrapper.dll", "4c095be9002097fcf96a8e79f13963ad7c79cd24dc8c105500072e7b75c3ab04"),
}
SETTINGS = "dxwrapper.ini"
ADDED_LINE = b"D3d9to9Ex                  = 1"
ADDED_AFTER = b"D3d8to9"

# What the copy must have in dxwrapper.ini, and why.
NEEDED = {
    "d3d9to9ex": ("1", "without it the game's Direct3D makes no device on a desktop nobody sees"),
    "loadplugins": ("1", "without it nothing loads the mod"),
    "enabled3d9wrapper": ("1", "the Direct3D 9 wrapper does the conversion"),
    "fullscreenwindowmode": ("0", "it would change the display mode of the real screen"),
    "fullscreen": ("0", "it would resize the game's window to the whole screen"),
    "enabledsoundwrapper": ("0", "a hidden run is silent; nothing of the wrapper's should touch sound"),
}


def folder():
    """Where the copy lives: outside the repository, beside it, in the scratch folder."""
    given = os.environ.get("FEAR_ACCESS_HIDDEN_GAME")
    if given:
        return given
    checkout = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    return os.path.join(os.path.dirname(checkout), "fear-scratch", "hidden-game")


def same_folder(a, b):
    return os.path.normcase(os.path.abspath(a)) == os.path.normcase(os.path.abspath(b))


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def left_out(name):
    """Top-level files of the game that the copy doesn't need: the uninstaller (it belongs to
    the installed game), shortcuts, logs, and the wrapper files, which come from the release."""
    low = name.lower()
    return (low.startswith("unins000.") or low.endswith(".lnk") or low.endswith(".log")
            or low in WRAPPER_FILES or low == SETTINGS)


def settings_of(path):
    """dxwrapper.ini's settings as {lower-case name: value}."""
    found = {}
    with open(path, "rb") as f:
        for line in f.read().splitlines():
            name, equals, value = line.partition(b"=")
            if equals and not name.strip().startswith(b";"):
                found[name.strip().decode("latin-1").lower()] = value.strip().decode("latin-1")
    return found


def settings_for_copy(game):
    """The installed game's dxwrapper.ini as bytes, with the one line added."""
    with open(os.path.join(game, SETTINGS), "rb") as f:
        data = f.read()
    newline = b"\r\n" if b"\r\n" in data else b"\n"
    out = []
    added = 0
    for line in data.split(newline):
        if line.split(b"=")[0].strip().lower() == ADDED_LINE.split(b"=")[0].strip().lower():
            continue    # a newer wrapper's own file may have the line already; ours replaces it
        out.append(line)
        if line.split(b"=")[0].strip() == ADDED_AFTER and b"=" in line:
            out.append(ADDED_LINE)
            added += 1
    if added != 1:
        raise SystemExit("The game's %s has no %s line to put the new line after." % (SETTINGS, ADDED_AFTER.decode()))
    return newline.join(out)


def game_running():
    listing = subprocess.run(["tasklist", "/FI", "IMAGENAME eq FEAR.exe", "/NH"], capture_output=True, text=True).stdout
    return "fear.exe" in listing.lower()


def problems(game=DEFAULT_GAME, copy=None):
    """What is wrong with the copy, as a list of sentences; empty when a hidden run may use it."""
    copy = copy or folder()
    if same_folder(copy, game):
        return ["The copy's folder is the installed game's own folder."]
    if not os.path.isfile(os.path.join(copy, MARKER)):
        return ["There is no copy of the game for hidden runs at %s (tools/drive/hidden_game.py make makes it)." % copy]
    wrong = []
    for name in sorted(os.listdir(game)):
        source = os.path.join(game, name)
        if not os.path.isfile(source) or left_out(name):
            continue
        target = os.path.join(copy, name)
        if not os.path.isfile(target):
            wrong.append("%s is missing from the copy." % name)
        elif os.path.getsize(target) != os.path.getsize(source):
            wrong.append("%s has another size in the copy than in the installed game." % name)
    for name in ("FEAR.exe", "Default.archcfg"):
        source, target = os.path.join(game, name), os.path.join(copy, name)
        if os.path.isfile(source) and os.path.isfile(target) and sha256(source) != sha256(target):
            wrong.append("%s differs between the copy and the installed game." % name)
    for name, (_, digest) in WRAPPER_FILES.items():
        path = os.path.join(copy, name)
        if not os.path.isfile(path):
            wrong.append("%s is missing from the copy." % name)
        elif sha256(path) != digest:
            wrong.append("%s in the copy isn't the file of %s." % (name, WRAPPER_RELEASE))
    path = os.path.join(copy, SETTINGS)
    if not os.path.isfile(path):
        wrong.append("%s is missing from the copy." % SETTINGS)
    else:
        found = settings_of(path)
        for name, (value, why) in NEEDED.items():
            if found.get(name) != value:
                wrong.append("%s in the copy has %s = %s; it must be %s: %s." % (SETTINGS, name, found.get(name, "nothing"), value, why))
    return wrong


def make(game, wrapper, copy=None):
    copy = copy or folder()
    if same_folder(copy, game):
        raise SystemExit("The copy can't be the installed game's own folder.")
    if not os.path.isfile(os.path.join(game, "FEAR.exe")):
        raise SystemExit("There's no FEAR.exe in %s." % game)
    if game_running():
        raise SystemExit("F.E.A.R. is running. Close it first.")
    for name, (inside, digest) in WRAPPER_FILES.items():
        source = os.path.join(wrapper, inside)
        if not os.path.isfile(source):
            raise SystemExit("%s isn't in %s. Give the folder %s was unpacked into." % (inside, wrapper, WRAPPER_RELEASE))
        if sha256(source) != digest:
            raise SystemExit("%s isn't the file of %s that this was tried with, so it is not used." % (source, WRAPPER_RELEASE))
    if os.path.exists(copy) and not os.path.isfile(os.path.join(copy, MARKER)):
        if os.listdir(copy):
            raise SystemExit("%s exists and isn't a copy this tool made. Look before doing anything." % copy)
    os.makedirs(copy, exist_ok=True)
    with open(os.path.join(copy, MARKER), "w", encoding="utf-8") as f:
        f.write("A copy of F.E.A.R. for hidden test runs of F.E.A.R. Access (tools/drive/hidden_game.py in the\n"
                "mod's repository made it). It is the installed game's top-level files with a newer DxWrapper,\n"
                "%s,\nand one more line in dxwrapper.ini (D3d9to9Ex = 1). Nobody plays here. It can be deleted\n"
                "at any time; the tool makes it again.\n" % WRAPPER_RELEASE)
    copied = kept = 0
    size = 0
    for name in sorted(os.listdir(game)):
        source = os.path.join(game, name)
        if not os.path.isfile(source) or left_out(name):
            continue
        target = os.path.join(copy, name)
        size += os.path.getsize(source)
        if (os.path.isfile(target) and os.path.getsize(target) == os.path.getsize(source)
                and abs(os.path.getmtime(target) - os.path.getmtime(source)) < 2):
            kept += 1
            continue
        if os.path.getsize(source) > 100 << 20:
            print("Copying %s (%d MB) ..." % (name, os.path.getsize(source) >> 20), flush=True)
        shutil.copy2(source, target)
        copied += 1
    for name, (inside, _) in WRAPPER_FILES.items():
        shutil.copyfile(os.path.join(wrapper, inside), os.path.join(copy, name))
    with open(os.path.join(copy, SETTINGS), "wb") as f:
        f.write(settings_for_copy(game))
    print("The copy is at %s: %d files copied, %d already there, %.1f GB in all." % (copy, copied, kept, size / (1 << 30)))
    print("Its wrapper is %s, with D3d9to9Ex = 1." % WRAPPER_RELEASE)
    wrong = problems(game, copy)
    for line in wrong:
        print("WRONG: " + line)
    if not wrong:
        print("Checked: it differs from the installed game in the two wrapper files and that one line.")
        print("Now put the mod in:  python -I tools/install.py \"%s\"" % copy)
    return 1 if wrong else 0


def main():
    parser = argparse.ArgumentParser(description="The copy of the game that hidden test runs use.")
    parser.add_argument("--game", default=os.environ.get("FEAR_ACCESS_GAME", DEFAULT_GAME), help="the installed game's folder (only read)")
    commands = parser.add_subparsers(dest="command", required=True)
    making = commands.add_parser("make")
    making.add_argument("--wrapper", required=True, help="the folder the wrapper's release was unpacked into")
    commands.add_parser("check")
    commands.add_parser("where")
    args = parser.parse_args()
    if args.command == "where":
        print(folder())
        return 0
    if args.command == "make":
        return make(args.game, args.wrapper)
    wrong = problems(args.game)
    for line in wrong:
        print("WRONG: " + line)
    if not wrong:
        print("The copy at %s is as a hidden run needs it (%s)." % (folder(), WRAPPER_RELEASE))
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
