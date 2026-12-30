# Trying a build, and testing it

## Trying a build in the game

A released build comes with the setup (docs/setup.md). For a build of your own:

1. Build (CLAUDE.md, Building). The sound cues come from `python -I tools/make_sounds.py`. The scanner's names for doors, switches and people come from your own copy of the game: take the levels out of it once with `python -I tools/arch.py extract "<game folder>\FEAR.Arch00" <a folder> worlds`, then run `python -I tools/make_level_names.py <that folder>\Worlds\Release build\fear_access_levels`.
2. Close the game, then `python -I tools/install.py "<game folder>"`. It says which version it installs, keeps the build it replaces in `scripts\fear_access_previous`, and keeps a copy (`.orig`) of each of the game's own files the first time it changes it.
3. Start the game. Within a few seconds the menus should speak. Arrow up and down, open Options with Enter, change a setting with left and right, go back with Escape. In play, F1 opens the mod's help.

If the game won't start after an install, copy `Default.archcfg.orig` over `Default.archcfg` and put the previous build's files back.

## The logs

All in the game's `scripts` folder:

- `fear_access.log`: which build this is, what loaded, every line the mod spoke, what the keys did, and anything it couldn't read ("can't read a ... control yet"). The session before that is in `fear_access.previous.log`.
- `fear_access_speech.log`: the speech helper's own.

A report of a fault is most useful with both files, what was pressed last, and what was said or not said. Look through them before you post them anywhere: they can hold your profile's name and the names of folders on your computer.

## If something goes wrong

- Nothing speaks and there is no `fear_access.log`: the plugin wasn't loaded. `dxwrapper.ini` in the game's folder must say `LoadPlugins = 1`.
- A log, but no speech: look in `fear_access_speech.log`. If it isn't there, the helper didn't start. An antivirus program may have blocked it.
- "This version of F.E.A.R. isn't supported yet": the game's code isn't patch 1.08's. The log has the details.
- The game crashes: Windows' Application event log (Event Viewer) records it too.

## Hidden test runs

The mod can be tested in the real game while somebody goes on using the computer, screen reader and all. The game runs on a desktop of its own that nobody sees, without sound, and nothing real is pressed; the mod writes what it would have said and played into its log, and the log is what is checked. The tools are in tools/drive, and the top of each has the whole account of it:

- `hidden_game.py` makes the copy of the game that hidden runs use, and says why it can't be the installed one: Direct3D 9 makes no device on a desktop that isn't the one in use, so the copy has a newer release of DxWrapper that hands the game a Direct3D 9Ex device instead.
- `drive.py` starts the game (`start --hidden`, or `boot --hidden` to load the test profile's quick save as well), presses keys, waits for lines of the log, says where the player is, and closes the game. A guard runs beside the game and ends it at once if it makes a sound, changes the display mode, or shows a window on the real desktop.
- `run_steps.py` runs a list of such steps and checks the log against what the list says must and mustn't be there. `run_checks.py` runs every list in tools/drive/checks: a new game's opening and the car ride, the help and its key names, the aim sound, steady aim off, a low thing in the way, the loose boards and crouching, and the game's Controls screen. About eight minutes for all seven.

To set it up, make the copy, install the mod into it with tools/install.py, and run `drive.py start --hidden` once. It makes the test profile from the game's documents folder as it is (`Monolith Productions\FEAR` in the Public Documents), and swaps the two around each run, so nobody's own profile, saves or settings are ever played on. The lists expect a quick save in the alley at the start of the first level, "Distances around you" on the K key, Fire on Right Shift and Melee on Enter. Keep a copy of the test folder in that state, and give it to `run_checks.py --profile`, which starts every list from it. It is made from a person's own profile and the game's own files, so it never goes into the repository.

If a folder `FEAR.own-keep` is ever there with no game running, a run was cut short: `python -I tools/drive/drive.py swap-out` puts the player's own folder back.

What the plugin does differently in such a run is in src/plugin/hidden.c. Nothing of it is active unless the test tool sets an environment variable for that one start.

What a hidden run can show: that the mod's logic does the right thing in the real game, by its own log. What it can't:

- Anything by ear. The log says which cue was asked for, when, how loud and from which side, never whether it sounds right.
- How the game as installed starts or draws: the copy has another DirectX wrapper, a small window and 30 frames a second (`--fps 60` where timing matters).
- How any of it is to play.

So say "seen in a hidden run's log" for what such a run showed, and "works in the game" only for what a person has played.

A run with the game in front (`start --in-front`) takes the screen and the keyboard, and the screen reader speaks the mod's lines aloud. That is only for a computer nobody is using at the time; drive.py's header has the rules it keeps.
