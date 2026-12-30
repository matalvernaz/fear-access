#!/bin/sh
# build.sh cross-compiles the plugin (32-bit) and the speech helper (64-bit) for Windows with Zig, on any machine. Prism is fetched into third_party/ on first use.
set -e
cd "$(dirname "$0")"
ZIG="${ZIG:-$HOME/venvs/zig/bin/python -m ziglang}"
PYTHON="${PYTHON:-$HOME/venvs/zig/bin/python}"
PRISM_TAG=v0.18.3

# Prism's prebuilt Windows x64 release, for the speech helper.
if [ ! -f third_party/prism/include/prism.h ]; then
	mkdir -p third_party
	gh release download "$PRISM_TAG" -R ethindp/prism -p prism-windows-x64.zip -D third_party --clobber
	7z x -y -othird_party/prism third_party/prism-windows-x64.zip > /dev/null
fi

mkdir -p build
# Which commit this is goes into the plugin, so the setup wizard can say which build is installed.
$PYTHON -I tools/build_stamp.py build/build_stamp.h
# The game's own sound engine plays the mod's cues, so the plugin links nothing for sound; tools/make_sounds.py makes the cue files.
$ZIG cc -target x86-windows-gnu -std=c11 -O2 -Wall -Wextra -shared -municode -Ibuild -o build/fear_access.asi src/plugin/plugin.c src/plugin/menus.c src/plugin/gui.c src/plugin/game.c src/plugin/nav.c src/plugin/engine.c src/plugin/walls.c src/plugin/audio.c src/plugin/options.c src/plugin/settings.c src/plugin/controls.c src/plugin/dev.c src/plugin/hidden.c src/plugin/recoil.c src/plugin/scenes.c src/plugin/blocker.c src/plugin/aimcue.c src/plugin/keytext.c src/plugin/keys.c src/plugin/help.c src/plugin/tips.c src/plugin/names.c src/plugin/memory.c src/plugin/speech.c src/plugin/log.c
$ZIG cc -target x86-windows-gnu -std=c11 -O2 -Wall -Wextra -municode tools/test_names.c src/plugin/names.c -o build/test_names.exe
# The parts of the plugin that are plain logic (tools/test_logic.c says which), built for this machine and run on every build.
$ZIG cc -std=c11 -O2 -Wall -Wextra tools/test_logic.c src/plugin/scenes.c src/plugin/blocker.c src/plugin/aimcue.c src/plugin/keytext.c -lm -o build/test_logic
build/test_logic
$ZIG c++ -target x86_64-windows-gnu -std=c++20 -O2 -municode -DUNICODE -D_UNICODE -DNOMINMAX -Ithird_party/prism/include src/speech_helper/speech_helper.cpp third_party/prism/dynamic/release/lib/prism.lib -lole32 -Wl,--subsystem,windows -o build/fear_access_speech.exe
cp third_party/prism/dynamic/release/bin/prism.dll build/
# The setup wizard's helper (installer/fear_access.iss carries it). Its file name must not have "setup" in it: the top of its source says why.
$ZIG cc -target x86-windows-gnu -std=c11 -O2 -Wall -Wextra -municode src/setup_helper/setup_helper.c -lwintrust -lcrypt32 -lversion -lshell32 -luser32 -lbcrypt -Wl,--subsystem,windows -o build/fear_access_wizard_helper.exe
# What is built must not carry the paths of the computer it was built on.
$PYTHON -I tools/strip_debug_info.py build/fear_access.asi build/fear_access_speech.exe build/fear_access_wizard_helper.exe
echo "Built build/fear_access.asi, build/fear_access_speech.exe, build/prism.dll and build/fear_access_wizard_helper.exe."
