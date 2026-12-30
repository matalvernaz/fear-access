@echo off
rem build.cmd builds the plugin (32-bit) and the speech helper (64-bit) on Windows with Zig, the same way build.sh does on Linux.
rem Needs Python with Zig 0.13 (pip install ziglang==0.13.0) and the GitHub CLI for the first Prism download.
setlocal
cd /d "%~dp0"
set ZIG=python -m ziglang

rem Prism's prebuilt Windows x64 release, for the speech helper.
if not exist third_party\prism\include\prism.h (
	if not exist third_party mkdir third_party
	gh release download v0.18.3 -R ethindp/prism -p prism-windows-x64.zip -D third_party --clobber || exit /b 1
	if not exist third_party\prism mkdir third_party\prism
	rem Windows' own tar reads zip files; Git's GNU tar, often first on the PATH, doesn't.
	"%SystemRoot%\System32\tar.exe" -xf third_party\prism-windows-x64.zip -C third_party\prism || exit /b 1
)

if not exist build mkdir build
rem Which commit this is goes into the plugin, so the setup wizard can say which build is installed.
python -I tools\build_stamp.py build\build_stamp.h || exit /b 1
rem The game's own sound engine plays the mod's cues, so the plugin links nothing for sound; tools\make_sounds.py makes the cue files.
%ZIG% cc -target x86-windows-gnu -std=c11 -O2 -Wall -Wextra -shared -municode -Ibuild -o build/fear_access.asi src/plugin/plugin.c src/plugin/menus.c src/plugin/gui.c src/plugin/game.c src/plugin/nav.c src/plugin/engine.c src/plugin/walls.c src/plugin/audio.c src/plugin/options.c src/plugin/settings.c src/plugin/controls.c src/plugin/dev.c src/plugin/hidden.c src/plugin/recoil.c src/plugin/scenes.c src/plugin/blocker.c src/plugin/aimcue.c src/plugin/keytext.c src/plugin/keys.c src/plugin/help.c src/plugin/tips.c src/plugin/names.c src/plugin/memory.c src/plugin/speech.c src/plugin/log.c || exit /b 1
%ZIG% cc -target x86-windows-gnu -std=c11 -O2 -Wall -Wextra -municode tools/test_names.c src/plugin/names.c -o build/test_names.exe || exit /b 1
if exist build\fear_access_levels\Intro.txt build\test_names.exe build || exit /b 1
rem The parts of the plugin that are plain logic (tools\test_logic.c says which) are checked on every build.
%ZIG% cc -target x86-windows-gnu -std=c11 -O2 -Wall -Wextra tools/test_logic.c src/plugin/scenes.c src/plugin/blocker.c src/plugin/aimcue.c src/plugin/keytext.c -o build/test_logic.exe || exit /b 1
build\test_logic.exe || exit /b 1
%ZIG% c++ -target x86_64-windows-gnu -std=c++20 -O2 -municode -DUNICODE -D_UNICODE -DNOMINMAX -Ithird_party/prism/include src/speech_helper/speech_helper.cpp third_party/prism/dynamic/release/lib/prism.lib -lole32 -Wl,--subsystem,windows -o build/fear_access_speech.exe || exit /b 1
copy /y third_party\prism\dynamic\release\bin\prism.dll build\ >nul
rem The setup wizard's helper (installer\fear_access.iss carries it). Its file name must not have "setup" in it: the top of its source says why.
%ZIG% cc -target x86-windows-gnu -std=c11 -O2 -Wall -Wextra -municode src/setup_helper/setup_helper.c -lwintrust -lcrypt32 -lversion -lshell32 -luser32 -lbcrypt -Wl,--subsystem,windows -o build/fear_access_wizard_helper.exe || exit /b 1
rem What is built must not carry the paths of the computer it was built on.
python -I tools\strip_debug_info.py build\fear_access.asi build\fear_access_speech.exe build\fear_access_wizard_helper.exe || exit /b 1
echo Built build\fear_access.asi, build\fear_access_speech.exe, build\prism.dll and build\fear_access_wizard_helper.exe.
