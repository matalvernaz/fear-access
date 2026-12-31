# F.E.A.R. Access: notes for working on it

A blind accessibility mod for F.E.A.R. (Monolith, 2005). README.md says what it does for a player. If private/NOTES.md exists (the maintainer's own working notes, a separate private repository cloned there), read it first.

This repository is public, and every push to it is public at once. Nothing about anybody's computer, profile, saves, play sessions or conversations goes into it: not in code, comments, docs, commit messages, tests or logs. Dated session notes go into private/. Nothing made from the game's own files is committed either (level tables, extracted databases, disassembly), nor anything made from a test profile.

## Read next

- docs/plan.md: what is built, how far it is proven, what comes next.
- docs/conventions.md: how the mod speaks, sounds and takes keys.
- docs/navigation.md: the engine, the player's camera, the lists of things, shooting, the game's sound calls.
- docs/controls.md and docs/options.md: the mod's rows in the game's Controls and its page in the game's Options.
- docs/levels.md: what the level files hold.
- docs/setup.md: the setup wizard, how it fetches the newest build, and how a release is made. Read it before touching installer/fear_access.iss.
- docs/testing.md: trying a build, the logs, and the hidden test runs.

## Design rules

- Native first: the mod should feel like part of F.E.A.R., not something added on top. Use the game's own systems wherever they can do the job: its sound engine for every cue (placed in the world, under the game's own volume, paused with the game), its Controls list for the mod's keys, its Options for the mod's settings, its own words and names for things, and its own way of moving the player (no instant snaps). Step outside them only where they can't do the job, and say why in the code.
- Exploration first. Guided play is opt-in only: a game in which you are led past nine tenths of it isn't the same game.
- A world without keys: walking around conveys the world through sound on its own (walls and openings, nearby things, enemies, where to go next, being stuck). Keys are for optional detail. Push back on any feature that needs a key to be useful.
- Every instruction names the player's real current keys, never "click". All text on screen can be read again piece by piece. Every button has a keyboard route.
- One list for the game's keys and the mod's, everything in it rebindable. No Insert, Caps Lock or number pad (the screen reader owns them), and nothing that needs Right Ctrl, which many laptops lack.
- No mod sounds during cutscenes. Speech goes to the player's screen reader through Prism, with a system voice when none is running. First-time setup must be easy and spoken.
- Puzzles get audio equivalents. The mod never walks through them for the player.
- Don't layer every sound at once. A repeating beat only for what's picked and for nearby enemies; other things sound once as they come into range.

## Rules for the work

- Never claim something works in the game from offline checks. Say what was checked and how. "Seen in a hidden run's log" is not "works", and only somebody's ears prove a sound.
- PLUGIN_VERSION in src/plugin/plugin.c says in plain words whether that build has been played. The setup shows those words to whoever installs it, so keep them true. Every commit is a build that can be released.
- The mod is under the AGPL, version 3 or later, with the added permission in NOTICE.md, and so is every change to it. Take in somebody else's code or sounds only if their licence allows that, and say whose they are. The game's own SDK is a map to read, never code to copy.
- Never replace normal traversal with teleporting and call it a fix.
- Game memory is read defensively: a bad pointer must cost a log line, never a crash.
- Never name other accessibility mods, their projects or their authors anywhere here. Keep the ideas and say "other access mods". Audio games aren't mods and may be named.
- Tests never play on a person's own profile or saves, and never disturb whoever is using the computer (docs/testing.md).

## What the game is made of

- Engine: LithTech Jupiter EX, 32-bit, DirectX 9. The game's code is in GameClient.dll, GameServer.dll and ClientFx.fxd, which the engine pulls out of the .Arch00 archives at start. Patch 1.08's copies are in FEARE_8.Arch00 (GameClient.dll 1,851,392 bytes, PE timestamp 1156541223).
- Monolith released that game code (not the engine) in the 1.08 SDK. A copy: github.com/xfw5/Fear-SDK-1.08. It's the map for everything the mod hooks. The retail DLLs keep their RTTI (380 class names), so a live object's class can be read from its vtable.
- Units are centimetres. Y is up.
- Levels are `Worlds/Release/*.World00p` in FEAR.Arch00. Each holds the designers' objects (triggers, doors, switches, story scenes) and the AI's nav mesh.
- Plugins are `.asi` files. The DxWrapper that GOG ships (1.2.7500, the d3d9.dll stub plus dxwrapper.dll) loads them from the game folder and its `scripts` folder once `LoadPlugins = 1` is set in dxwrapper.ini. EchoPatch, a fan patch many players use, loads a `plugins` folder. The plugin refuses to run twice in one process, in case both load a copy.
- FEAR.exe needs d3dx9_27.dll from the DirectX 9 runtime. GOG's installer puts it in.

## How the mod is made

- src/plugin (C, 32-bit) is the plugin. plugin.c starts it; menus.c and gui.c read the menus; game.c runs once a frame in play; nav.c is the scanner, the turn to a thing and the aim sound's game side; walls.c the wall sounds; audio.c every cue, over engine.c's calls into the engine; controls.c and options.c the game's Controls and Options; keys.c the player's keys in what is said; help.c and tips.c the texts; scenes.c when the game has the controls; recoil.c steady aim; hidden.c and dev.c the test runs.
- src/speech_helper (C++, 64-bit) speaks for it: Prism is 64-bit only, and the game isn't.
- src/setup_helper (C) is the small program the setup wizard carries.
- Every address and offset in src/plugin/build_108.h is written by tools/gen_build_header.py, which checks each one against the game's code that uses it. Add a new one there, never by hand.
- Logic with no game and no Windows in it goes in a file of its own (scenes.c, blocker.c, aimcue.c, keytext.c) and gets cases in tools/test_logic.c, which every build runs. A failing case stops the build.

## Building

- Windows: `build.cmd`. Needs Python with `pip install ziglang==0.13.0`, and the GitHub CLI the first time (it fetches Prism v0.18.3 into third_party). Output goes to build\. Linux: `./build.sh`, with Zig 0.13.
- The sound cues: `python -I tools/make_sounds.py`. The scanner's name tables come from your own copy of the game (docs/testing.md has the two commands), and are never committed.
- Into the game: `python -I tools/install.py "<game folder>"`.
- A release: `python -I tools/release_setup.py` (docs/setup.md). After a push that changes anything a setup is made from, make one, so that players get it; `--status` says whether one is due.
- Two builds of one commit aren't the same bytes. To release the very files that ran the hidden checks, build with build.cmd, make the cues and tables, install build\ into the copy the hidden runs use, run the lists, then run release_setup.py with `--skip-build`.

## Tools (run with `python -I`; each says at its top how it is used)

- tools/arch.py lists and extracts the game's archives. tools/world.py reads a level's objects and nav mesh, and tools/levels_report.py says what every level covers.
- tools/gamedb.py dumps a game database. The default controls are `profiledatabase/Defaults.Gamdb00p` in FEARL_8.Arch00 (category Bindings); the main database is `Database/FEAR.gamdb00p` in FEAR.Arch00, which patches may override.
- tools/pe.py shows classes, vtables and disassembly of the game's DLLs (needs `pip install capstone`).
- tools/drive drives the game for tests (docs/testing.md).
- tools/make_installer.py, tools/test_installer.py, tools/test_setup_helper.py, tools/walk_wizard.py, tools/newest.py and tools/release_setup.py make, check and publish the setup.
