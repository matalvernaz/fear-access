# F.E.A.R. Access

A mod that makes F.E.A.R. (Monolith, 2005) playable without sight. It speaks the game's menus and text through your screen reader, plays sounds for the walls and openings around you as you walk, and lists the doors, people and things near you.

## How far it is

It is an early mod. You can start a game and move about in the beginning of the first level by sound, find the things around you, aim and shoot. The rest of the game hasn't been tried by anyone yet, and nothing in the mod tells you yet where the story wants you to go next. The newest parts (the sound that says whether you are still aiming at the thing you picked, words for scenes and rides, and some new sounds) have only been checked by the mod's log, not by ear. Each build says about itself what has been tried, on the setup's information page.

## What you need

- The GOG release, F.E.A.R. Platinum Collection. The Steam release isn't supported yet.
- Windows 10 or 11, 64-bit.
- A screen reader is a good idea. The mod has been tried with NVDA; JAWS and others should work too, through [Prism](https://github.com/ethindp/prism). Without one, a Windows voice speaks.

## Installing

1. Download [fear_access_setup.exe](https://github.com/matalvernaz/fear-access/releases/latest/download/fear_access_setup.exe).
2. Close the game and start the file. It isn't signed by a company Windows knows, so Windows may stop it with "Windows protected your PC". Choose "More info", then "Run anyway".
3. The setup finds the game and puts the mod in. If the game isn't installed, it offers to install it from GOG's own files, if you have those: the file whose name starts with `setup_f.e.a.r` and its `.bin` files, all in one folder. GOG's installer can't be used with a screen reader, so the setup runs it out of sight and shows how far it is in its own window.

Every time it starts, the setup asks GitHub for the newest build and installs that one, so the file you have never gets too old. To update the mod, run it again.

To take the mod out, use Windows Settings, Apps, Installed apps, F.E.A.R. Access.

## First steps

Start the game as you always do. The menus speak from the first screen.

While you play, F1 opens the help and pauses the game. It lists the mod's keys, plays most of its sounds, and lists the game's own keys. These are the mod's keys to begin with:

- Page Down and Page Up step through the things near you, nearest first.
- Home turns you to face the thing you picked and aims at it.
- Semicolon says how far the walls are around you.
- Apostrophe says your health, armour and ammo.

They can be changed in the game's own Options, under Controls, Configure controls, Status. The help always says the keys you have set. How loud the mod's sounds are, and a few choices, are in Options under Accessibility.

If you can't use a mouse: Fire and Melee are on the mouse's buttons to begin with, and you can put them on keys in Options, Controls, Configure controls, Interaction.

## If it doesn't work

- Nothing speaks: look for `fear_access.log` in the game's `scripts` folder. If it isn't there, the mod wasn't loaded: run the setup again.
- Anything else: [open an issue](https://github.com/matalvernaz/fear-access/issues) and say what you did, what you heard, and what you expected. The log helps a lot. Read it before you post it, because it can hold your profile's name and the names of folders on your computer.

## For developers

CLAUDE.md says how the mod is built and what the rules are, and docs has the rest: the plan, what was learned about the game's engine, the setup, and how the mod is tested.

## Whose work it is

A fan's work. The makers of F.E.A.R. and GOG have no part in it. The mod speaks through Prism (Mozilla Public License 2.0). Four of its sounds are made from public domain recordings; [sounds/CREDITS.md](sounds/CREDITS.md) says whose.

## Licence

F.E.A.R. Access is free software under the [GNU Affero General Public License](LICENSE), version 3 or later. You may use it, change it and share it. If you share it, changed or not, whoever gets it from you must be able to get its source code too, under the same terms. The game itself isn't free software, so [NOTICE.md](NOTICE.md) adds a permission to share the mod for use with it. It also says which parts of the setup have terms of their own.

Changes you send in come under these same terms, the added permission included.
