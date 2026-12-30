# The setup: the mod, and the game itself if it isn't installed

What the setup wizard does, why it does it that way, what was read out of GOG's setup to build it, how it is checked, and what nobody has seen work yet. The code is installer/fear_access.iss (the wizard), src/setup_helper/setup_helper.c (a small program the wizard carries), and five tools: tools/make_installer.py, tools/newest.py, tools/test_installer.py, tools/walk_wizard.py and tools/release_setup.py.

## What it is for

One file that puts the mod into the game, and that puts the game there first if it isn't installed, because GOG's own installer isn't usable with a screen reader. Any copy of it, however old, installs the newest build of the mod, and it updates a mod that is already there.

## What the wizard does

- It asks GitHub for the newest build, and if that is newer than the one it carries, it fetches the newest setup and hands over to it ("The newest build", below).
- It looks for the game: the folder GOG's setup recorded in the registry, else the usual folder. A folder given with /DIR is never replaced by one it finds.
- If the game is there, it says on its first page which build of the mod is in the game and what will happen to it (installed, updated from which build to which, the same build put in again, or a newer build replaced by an older one), and installs the mod.
- If no game is found, a page offers two things: install F.E.A.R. from GOG's setup files and then the mod, or say where the game is. It names the setup file of GOG's that it found, or asks for one.
- Installing the game: it asks for a new or empty folder, checks there is room, lists on the Ready page what it will do, then checks GOG's files, runs GOG's setup with none of GOG's windows shown, and shows on a page of its own how far that is. When the game is in, the mod goes into it in the same run.
- Nothing is installed into a folder that isn't empty, and a game install that fails or is stopped is taken out again.

## Switches

- `/DIR="<folder>"`: the game's folder, or the new folder for the game.
- `/INSTALLGAME`: lets a silent run install the game. Without it a silent run never does: 16 GB must not land on a disk because a folder name was mistyped.
- `/GOGSETUP="<file>"`: GOG's setup, instead of the one found near the setup.
- `/CHECK="<file>"`: installs nothing and shows nothing. Writes what it sees and would do into the file (UTF-8 with a byte order mark): line 1 the game folder, line 2 `ok` or what is wrong with it, then `name=value` lines: `setup` (the build it carries), `source` (the folder it runs from), `mod_installed`, `mod_plan`, `gog_setup`, `gog_setup_state`, `gog_setup_is`, `gog_signer`, `gog_data`, `gog_game_bytes`, `gog_cloud_bytes`, `would`, and `update` (what came of asking GitHub).
- `/NOUPDATE`: doesn't ask GitHub, and installs the build it carries.
- The usual ones of Inno Setup: `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG="<file>"`.
- `/ORIGIN="<folder>"`: given by a setup to the newer one it fetched, so that the newer one, which lies in a temporary folder, looks for GOG's files where the first was started. It counts only in a setup that was fetched.
- Only in a test setup: `/TESTFREE=<bytes>` (how much room to pretend every drive has), `/TESTPACE=<milliseconds>` (a wait after each megabyte of GOG's files that is checked), `/TESTURL=<address>` (where to look for a newer build; without it a test setup asks nobody) and `/TESTSTART` (a silent run that ends as if the box that starts the game had been ticked).

## Where it looks for GOG's setup

In its own folder and the folders right inside it, the folder above and the folders right inside that (the first two hundred), then the Downloads folder. No drive is searched through. The names it takes are `setup_f.e.a.r*.exe` and `setup_fear*.exe`; of several, the one whose name sorts last.

A setup started from a network drive's letter is given its place by Windows as a network name (`\\server\share\...`), so it finds GOG's files beside itself although a program with an administrator's rights doesn't see the drive letters of network drives. A file typed in by its drive letter is another matter: the wizard then says to give the network name.

## How it decides the file is GOG's

It will run the file with an administrator's rights and with no window, so it must be sure whose it is. It is taken for GOG's in one of two ways:

- It is, byte for byte, build 2.1.0.7 (80111), the one the wizard was written against (SHA-256 `ccba686c3f1a78e21e9fe1d94210ee46682e5537166b5c106e3b6a12c4e312f2`). Then its three data files must have that build's sizes, and before anything is installed all three are read through and their SHA-256 compared with the record.
- Or Windows finds its signature good, the signer is GOG, and the product name in it says F.E.A.R. That is another build, whose behaviour when run unseen has not been read. Its data files are not checked (there is nothing to check them against), and the game's size is judged from the data files' size.

A file with no signature, a damaged signature, another signer or another product is refused with the reason, and nothing is run.

## What was read out of GOG's setup

All of this comes from reading the files. GOG's setup has never been run by this project, unseen or otherwise: where the game is installed already, it would write over that game's registry record and uninstall entry. So how it behaves when run unseen is what its script says, not what anyone watched.

- The files: `setup_f.e.a.r._platinum_collection_2.1.0.7_gog_v1_(80111).exe` (1,008,432 bytes, product "F.E.A.R. Platinum", company "GOG.com", signed by GOG sp. z o.o) and three data files of 4,293,967,358, 4,294,967,294 and 865,376,709 bytes.
- The setup carries the MD5 of each data file as text, 0xf4177 bytes in: `75f05c37599ceceb2fc59560ac198a07`, `2b526c30dddf49ef7534a7eeafcf24d9`, `eab3a4b7249474251fe5dfccf2c349c9`. Its own code only compares them when its wizard is shown. The three files this was read from have exactly these MD5s, so that copy is as GOG made it, and their SHA-256 went into the wizard's record: `059e9d1a0910d7ee867246eb054574e4e3d77765b13b784d6ccef6a9ee38176e`, `efea3a0cae9212d822b95213fc54ec98fc1f86e245ca56207832785c793de187`, `ef8c8114d975231e5dba81e56d0a07bb6b8c3d9746c5c23d35457aa5b591e1b2`.
- It is an Inno Setup 5.6.2 setup with an English language entry. It has no shortcuts section: its shortcuts are made by a program of GOG's that it runs at the end. Its registry section writes `HKLM\SOFTWARE\GOG.com\Games\1423058413`.
- It installs 137 files of the game, 16,777,939,672 bytes. 136 of them have exactly the sizes of the files in an install made by hand (the 137th is Default.archcfg, which the mod changed). A few megabytes of GOG's support files and, if the computer has no record of it, DirectX 9's installer (104 MB) land in the folder too.
- Run silently, by its compiled code: its pages go by, its licence is accepted, its own file check is skipped, `/DIR=` is used, it tells GOG Galaxy (and may start it) only if Galaxy is installed, it runs its shortcut program and waits for it, and it runs DirectX's setup silently unless DirectX is on record. A failure of its own unpacking is only written to its log, so its exit code 0 doesn't prove a whole game. It shows a plain message box if another copy of itself is running (a mutex named `F.E.A.R. Platinum`).
- Its uninstaller does nothing but notify Galaxy and remove what it listed, with no window of its own, and the uninstaller in an installed game's folder carries GOG's signature. GOG's setup itself rolls back by running it with `/VERYSILENT`.
- An Inno Setup log says "Installation process succeeded." once the files, the registry entries and the uninstaller are in place, before the last steps (DirectX, the shortcuts).

The command line the wizard runs it with:

```
"<GOG's setup>" /VERYSILENT /SP- /SUPPRESSMSGBOXES /NORESTART /NOCANCEL /LANG=english /DIR="<folder>" /LOG="<log file>"
```

## How the unseen run is done

- The wizard's helper starts GOG's setup with no window, holds every process it starts in one job, and keeps a small status file up to date: still running, how many bytes are in the game's folder, whether GOG's log has reached "Installation process succeeded", whether a window has come up, how it ended. The wizard reads that file a few times a second.
- Progress is the bytes in the game's folder against the 16.8 GB the game takes. The page has two lines of text, a progress bar, a note, and a Stop button. The window's title carries the percent.
- A marker file (`fear_access_game_install_unfinished.txt`) goes into the folder before GOG's setup starts and comes out when the game is whole. A folder with the marker is never taken for a game; the next run offers to remove it and start over.
- Stop: allowed while GOG's files are checked and while the game's files are copied (up to a sixteenth of the game before the end, 1 GB at most). It asks first. It ends GOG's setup, then runs GOG's own uninstaller unseen if the install got far enough to have one (only if it carries GOG's signature), then deletes what is left of the folder, which was empty or absent before. In GOG's last steps Stop is refused with the reason: ended there, Windows would be left saying things that aren't so.
- If nothing is copied for ten minutes the wizard asks whether to keep waiting. A silent run gives up after half an hour (two hours while checking files, since a cloud folder may download a whole file first).
- If a window of GOG's does come up, the page says so, with what the window says and its buttons, and that Alt+Tab reaches it.
- Afterwards the wizard looks for itself: FEAR.exe, Default.archcfg, DxWrapper and its LoadPlugins line must be there, and for the known build at least the game's 16,777,939,672 bytes. Only then is the game called installed. It warns if `d3dx9_27.dll` is missing, and its last page names GOG's shortcuts only if they are there and start this game.
- GOG's log is kept as `scripts\fear_access_game_install.log` in the game.

## Cloud folders

If GOG's files are in a cloud folder's placeholders (Nextcloud's virtual files, OneDrive's Files On-Demand), they aren't on the computer until something reads them. The helper sees that from their attributes, the wizard says how much has to be brought in and checks the room for it, and reading the files through is what brings them: the cloud program downloads as the helper reads. Tested with files marked offline by hand, never with a real cloud program.

## For a screen reader

- The focus is on the Stop button while the game installs, and the button's name carries the state: "Stop (40 percent installed)", "Stop (finishing, can't be stopped now)", "Stop (GOG's setup is asking something, Alt+Tab reaches it)". NVDA says a focused control's name again when it changes (its `event_nameChange`), so every ten percent is spoken without a key. Read from NVDA's source, never heard.
- The wizard answers while it waits. A screen reader reads a window by asking it, one question for each thing. The first version slept 150 ms between looks at the status file and answered only in between, and the wizard walk showed that reading the page then took longer than a whole test install. Now it waits with `MsgWaitForMultipleObjects` and answers at once (`WaitAwake` in the script).
- Controls made by the script land in Windows' list of a page's controls in reverse order, and a screen reader takes an edit box's name from the text just before it in that list. So the script turns the order round (`SendToBack` on each, in the order made). Before that, the box for GOG's setup file had no name.
- Every text says "choose", never "click".

## Which build it carries, and updating

Every build of the plugin since 0.0.22 carries a stamp: `fear_access_build <version> <build number> <commit> <date>` (tools/build_stamp.py; the build number is a hundred more than how many commits the source had, because the first hundred builds were made before this repository was public, and a `+` after the commit means the source had uncommitted changes). The wizard reads the stamp of the plugin in the game, or the version line of an older build, and compares: version first, then build number. The plugin's SHA-256 tells it when the very same build is already there.

The setup carries the latest commit, whether or not that build has been played; its information page gives the plugin's own words about itself, which say so.

## The newest build

As it starts, before its window opens, setup asks for two small files of this project's newest GitHub release: `fear_access_latest.txt`, which says which build that is and has the SHA-256 and size of its setup, and the signature of that file (`.issig`, Inno Setup's own signatures). Both together get eight seconds. Then:

- The signature must be good for the public key the setup was built with (installer/setup_update.ispublickey). The private half has never been in the repository. Nothing that isn't signed with it is believed, whoever sent it.
- If the build isn't newer than the one it carries, setup goes on, and its first page says that this is the newest build.
- If it is newer, setup fetches `fear_access_setup.exe` of that release. Its window opens on a page that shows how far that is, with a button to stop it. What arrives is only started if its SHA-256 is the one in the signed description. The new setup gets the same switches, the first one's window goes away once the new one's is up, and the first ends with the new one's exit code. A silent run and `/CHECK` do the same without a window.
- Whatever goes wrong on the way (no connection, GitHub down, a bad signature, a download broken off or stopped), setup says so in a sentence on its first page and installs the build it carries.

Setup sends nothing about the computer or the player. It only asks for files, as a browser would.

The address and the key are fixed when a setup is built, and no switch changes them in a real one. tools/newest.py has the names and the address, and signs and describes a release.

## Making a release

`python -I tools/release_setup.py` does all of it from a clean checkout whose commit is on GitHub: it builds everything afresh, sets the build aside whole in dist\builds (with its symbols, which don't go into the setup), checks that no file to be published names the folders of whoever built it, builds the setup and a test twin, runs every test below, has Windows Defender look at the programs, publishes the release (`build-<number>`), fetches it back from the public address and compares, removes the older releases, and has a setup with an older build find, fetch and start the new one. It stops at the first thing that is wrong, and what it hasn't published yet by then stays unpublished. The top of the file has its options and what it needs. `--no-publish` stops before anything is published. `--status` says whether the newest release is behind the latest commit, and whether that matters: a commit that only changed notes or tests needs no new release.

The signing key is only on the maintainer's computer. A fork needs a key pair of its own (Inno Setup's ISSigTool makes one), its public half in installer/setup_update.ispublickey, and its own address in tools/newest.py and installer/fear_access.iss.

## How it is checked

- `tools/test_setup_helper.py`: the helper alone. Signed, unsigned and changed files, data files counted, cloud files noticed, files read through with their SHA-256, a program run unseen with its progress, stopped, its starter gone, a window reported.
- `tools/test_installer.py`: the setup run silently into stand-in game folders, compared byte for byte with what tools/install.py does, then uninstalled; every refusal; the game install with a made-up setup in GOG's place (installer/test/standin_gog_setup.iss): the game and the mod in one run, the setup found nearby, a setup that refuses, fails late, leaves no game or too small a game, data files damaged, missing or the wrong size, a file that isn't GOG's, a folder that isn't empty, a full disk, an install cut short and the next run clearing it, and what the wizard can say of a mod that is already there; and the fetching of a newer build, against a small server of the test's own: a newer build, the same one, an older one, nothing there, nobody at the address, a server that never answers, no signature, another key, a description changed after it was signed, and a setup that is missing, damaged or broken off half way. Only a test setup (`make_installer.py --test`) takes the stand-ins and the tests' key; the real setup must refuse them. GOG's real setup is only looked at. The tests that start a program named FEAR.exe can't run beside the others, because setup waits for any game that runs: `--part together` and `--part alone` split them.
- `tools/walk_wizard.py`: the wizard's pages read through UI Automation, the interface screen readers use, on a desktop nobody sees: every page's texts and controls, the progress page as it changes, Stop while checking, Stop half way, Stop at the last steps, a question from the stand-in; and a newer build fetched and handed over to, the fetching stopped, a download broken off, and a setup that is already the newest.
- Windows Defender on the helper and the setups.

The setups ask Windows for an administrator's rights, so the tests can't run where that needs an answer.

## Not proven

- GOG's real setup run unseen. It has never been run that way. It needs a computer without the game.
- The wizard heard through a screen reader by a person: where the focus lands on each page, and whether the Stop button's changing name is really spoken.
- A real cloud folder.
- A computer with GOG Galaxy (Galaxy may open at the end), and one where DirectX 9 has to be installed.
- Whether GOG's setup clears its temporary folder as it goes: the room check allows for the worst case and says when room is tight.
- GOG's uninstaller run unseen as the cleanup after a stop.
