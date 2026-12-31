F.E.A.R. Access @VERSION@, build @BUILD@ (commit @COMMIT@, @DATE@)

F.E.A.R. Access makes F.E.A.R. playable without sight. It speaks the game's menus and text through your screen reader, plays sounds for the walls and openings around you as you walk, and lists the doors, people and things near you.

This build

This setup carries build @BUILD@ of the mod, made from its source as it was on @DATE@. Each time setup starts, it asks GitHub whether there is a newer build. If there is one, it fetches the newest setup, which then does the rest. If GitHub can't be reached, setup says so and uses the build it carries. What this build says about itself:
@VERSIONTEXT@
This is a test build. Not everything in the game is covered yet.

What this setup needs

The GOG release of the game, F.E.A.R. Platinum Collection.
If the game is installed, setup finds it.
If the game is not installed, setup can install it for you from GOG's own setup files. Those come from your GOG account: one file whose name starts with setup_f.e.a.r and ends in .exe, and its .bin files, all in one folder. Setup looks for them in its own folder, the folders around it and your Downloads folder, and you can also say where they are. GOG's own setup windows stay hidden: this setup checks GOG's files, runs GOG's setup, and shows how far it is. The game takes about 16 GB, and installing it takes a good while.
The game must be closed while setup runs.

What this setup does

It puts the mod's files in the scripts folder inside the game's folder.
It adds one line to the game's file Default.archcfg, so that the game finds the mod's sounds.
It sets LoadPlugins to 1 in the game's file dxwrapper.ini, so that the game loads the mod.
The first time it changes either file, it keeps a copy of the file as it was, with .orig added to its name.
If a build of the mod is already there, setup says which one it found and replaces it.

After setup

Start the game as you always do. The menus speak from the first screen.
While you play, F1 opens the mod's help. It lists the mod's keys and the game's keys, and plays most of the mod's sounds.
The mod's keys can be changed in the game's own Options, under Controls, then Configure controls, in the Status list. The help (F1) always names the keys you have set.
The mod's settings are in the game's Options, under Accessibility.

If something goes wrong

The mod writes down what it does in fear_access.log, in the game's scripts folder. That file says what happened.
If setup installed the game, what GOG's setup wrote down is in fear_access_game_install.log in the same folder.
To take the mod out again, open Windows Settings, then Apps, then Installed apps, find F.E.A.R. Access and choose Uninstall. That removes the mod's files and the line it added to Default.archcfg. Your mod settings and the logs stay in the scripts folder, and dxwrapper.ini is left as it is. The game itself stays; it has its own entry there, F.E.A.R. Platinum Collection.

Whose work it is

F.E.A.R. Access is at https://github.com/matalvernaz/fear-access. It is a fan's work: the makers of F.E.A.R. and GOG have no part in it.
It is free software under the GNU Affero General Public License, version 3 or later, with an added permission for use with F.E.A.R. You may use it, change it and share it. Its source code is at the address above. It comes with no warranty.
It speaks through Prism, which is under the Mozilla Public License 2.0 and lives at https://github.com/ethindp/prism.
Four of its sounds are made from public domain recordings by qubodup, Rob_Marion, GiocoSound and Tissman on freesound.org.
The licences are in full in fear_access_licences.txt, beside this text in the game's scripts folder.
