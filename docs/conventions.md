# Conventions

What this mod does by default or means to do, drawn from a survey of about 40 other access mods and the blind accessibility built into mainstream games (November 2026). The design rules in CLAUDE.md win where they differ. This is the aim, not a list of what is built: docs/plan.md says that. Items marked "to confirm" wait on a fact about F.E.A.R. or on what players say.

## Speech

- Speak through the player's screen reader, with a system voice when none is running. Today that's Prism in the 64-bit helper. Prism's NVDA connection doesn't survive NVDA restarting, so the helper builds a fresh one every few seconds and after any failed line; it never reuses a cached one.
- Three priorities, owned by the mod's queue:
  - Anything the player asked for interrupts.
  - Automatic events (pickups, subtitles, objectives) queue.
  - A short list of danger events interrupts.
  - A newer value replaces a stale queued line from the same source, so three health changes don't queue three lines.
- Drop exact repeats within about a quarter of a second, and log every line spoken or dropped. Silently swallowed speech was a real bug elsewhere.
- One repeat key: a second quick press goes one line further back, a third two.
- Braille gets the same text (Prism's output call already does this).
- Combat speech is results only. Urgent information goes out as sound first. Never talk over the game's voiced lines.
- NVDA cancels speech on every key press by default, which in a shooter means walking cuts the mod off. The mod waits for the keys to be let go before it says a tip. A player can also try one of two settings, neither yet tested in F.E.A.R.:
  - an NVDA profile for the game with "Speech interrupt for typed characters" off (letters, Space and Shift stop cancelling; arrows and function keys still do);
  - NVDA's sleep mode for the game, which by NVDA's source still lets the mod speak.
  JAWS's sleep mode silences the mod, so never suggest it to JAWS users.
- Later, possibly: NVDA's own 32-bit controller client inside the plugin, which has real priorities (speak now, then resume), with Prism kept for everything else.

## Keys

- Leave the game's own bindings alone and take a small cluster: Page Up, Page Down, Home, End, a few function keys and punctuation.
- Never Insert, Caps Lock or the number pad, which the screen reader owns, and nothing that needs Right Ctrl, which many laptops lack. JAWS also takes Escape and Backspace, and can delay arrow keys in games.
- Old engines can ignore modifiers on their own bindings (Shift+K opening the K screen, Alt freezing input). Test every chord in F.E.A.R. before fixing it (to confirm). Read mod keys only while the game window is in front.
- No key means different things in different places.
- F1 is the help. In play it opens a help menu that pauses the game the way the game's own popups do (sections: mod keys, sounds with each one playable, the game's keys); in a menu or popup it says the keys that work there (a modifier with F1 is out, since Ctrl and Shift are game keys). The help names the player's own keys, read from the game's bindings as each line is said (docs/controls.md).
- Everything rebindable in the game's own Controls list (built: docs/controls.md).
- A master off switch (vanilla mode) that stops all mod speech, sounds and keys, so a sighted helper can play. It keeps working while the mod is off.
- A bookmark key that writes a numbered marker, the last few spoken lines and the player's position into the log. No other mod has one.
- F.E.A.R.'s own default keys (patch 1.08's default profile, read with tools/gamedb.py): W, A, S and D move; Left and Right arrows turn and Up and Down look up and down; End centres the view; Space jumps; C crouches (a toggle by default); F uses things; Q and E lean; Ctrl is slow-mo; Shift zooms the weapon; R reloads; G throws a grenade; Z uses a medkit; X is the flashlight; M shows the objectives; Tab the status screen; B drops the weapon; H holsters it; 1 to 3 pick weapons and 4 to 6 grenades; T and Y are chat and V the radio (multiplayer); Right Ctrl is the strafe modifier. The mouse fires, melees and changes weapon. Unbound: last weapon, next grenade, run and the run lock.
- So End, the arrows and Ctrl or Shift chords are out: a Ctrl or Shift chord would also fire slow-mo or zoom unless the engine turns out to ignore keys pressed with modifiers. Alt is free but untested (Alt combinations froze input in another game of this era). Keys without modifiers are the safe default.
- What is there: Page Down and Page Up step through nearby things nearest first; Home turns you to face the picked thing and aims at it; semicolon says the distances around you; apostrophe says health, armour and ammo. Ideas for later: the bracket keys to change category, backslash to walk to the picked thing.

## How things are said

- Short label first, details on demand, in a fixed order the player can change. Name first, then state.
- No colons or filler. Collapse repeats ("3 medkits"). Repeat context only when it changes.
- Directions: turning to face the thing comes first and makes words mostly unnecessary. When words are needed, camera-relative ("ahead left") with metres, as other audio games do. "Above" or "below" only when the angle is large. Compass words on request (to confirm).
- No speech for routine kills; a sound does it.

## Settings

- One commented settings file that's rebuilt if deleted, edited from an in-game menu that reads every setting with its description.
- Every alert can be speech, a sound or off, one switch each.
- Per-sound volume, pitch and on or off, and presets over the fine switches.
- Defaults: a small passive set on (where to go next, walls and openings when they change, enemies during fights), the rest off until the player wants it. That gives a world you hear without pressing a key, and without everything beeping at once.

## Getting around

- Scanner categories, to confirm in the game: enemies, doors and exits, pickups (health, armour, ammunition, weapons, reflex boosters), intel and objectives, things to use, ladders and crawl spaces.
- Nearest first, same floor first indoors. The list refreshes as you move; picked-up things vanish at once; identical things group with a count; distances are along the path, not straight-line. One item at a time, plus one summary key with counts by type.
- Turn-to-face is the single most praised feature anywhere. Pair it with the scanner and with where the story wants you.
- The guide beacon points at the next corner of a walkable path, with its pace tied to the distance to the goal; straight-line beacons get people stuck on walls. Beacon speed is a setting.
- Auto-walk is optional, uses the game's own movement, stops on any movement key or Escape, turns you to face the target and offers to use it on arrival. Teleport is off by default and never stands in for traversal.
- Walls: other mods mostly give a positional click off the nearest wall in each direction, only when that distance changes. Tried here first, then replaced after play by constant sounds: a soft hiss from a wall at either side and a low hum from a wall ahead, silent in open space, louder as they near. The rule against layering everything still holds, so these should duck under speech and under later cues (not built). Doors and stairs should sound different from walls. Say when space opens or closes at your side.
- Drops: a sound toward the edge, warn before falls, and only ever block one that would kill you.
- Traversal cues for jumpable gaps, climbable ledges, crouch and crawl spaces, ladders (with progress), doors with their real state, and gaining or losing control of movement.
- A where-am-I key: the area's shape and exits, plus coordinates for bug reports.

## Fighting

- Hold-to-aim lock-on to the nearest visible enemy, smoothed, with the rule as a setting (nearest, closest to the crosshair, whoever is attacking you). A sound-only aiming mode for players who want the challenge.
- A held tone while the shot is clear. Different sounds for a hit, a headshot and a kill.
- An enemy radar: repeat rate for distance, a pitch interval for above or below, a different timbre per enemy type, quieter and duller behind you. Only enemies the game itself would let you see or hear.
- Warnings for incoming fire and grenades. A heartbeat that starts at half health and speeds up.
- "Area clear" only claims what the mod knows: no known enemy alive and aware nearby.
- F.E.A.R.'s own slow motion is the natural pacing aid.

## Sound design

- Every cue plays from where its source is. Height is pitch. Distance is repeat rate for beacons, loudness for walls and objects. Behind is quieter, duller and a little lower. Headphone 3D (HRTF) is optional, with stereo plus pitch as the fallback.
- A signal when you're facing the thing (faster, or a click, within a few degrees).
- Every system gets its own timbre; two cues that sound alike are a bug.
- Caps on how many cues start per frame and play at once.
- An in-game sound glossary by category that plays each cue, kept complete.
- A one-ear or mono option that says left and right instead of relying on stereo.
- Reuse audio objects. A 32-bit game has little address space and other mods crashed games by leaking sounds.

## Docs, setup and support

- The README goes: what it does, requirements, install, first steps, keys by context, settings, troubleshooting by symptom ("If it doesn't speak"), how to report a bug. Changelog in plain player language.
- The mod says what's missing when an optional part is absent, and on an unknown game build it switches off everything that reads game memory and says so.
- Setup (docs/setup.md): find an installed game first, install from GOG's files only if there isn't one, back up anything it replaces, keep the player's settings across updates. No installer that needs screen reader object navigation.
- Logs: the main log, a transcript of everything spoken, a flight recorder whose last entries the next launch writes into the log, a fuse file before risky calls, a collect-logs step and a bug report template. Keep the debug symbols (.pdb) for every release so crash dumps can be read.

## Game settings the mod depends on

- Subtitles are off by default. The mod should switch them on (or read dialogue another way) so there's text to speak for what characters say.
- Crouch is a toggle and always-run is on by default, which suits keyboard play.

## Open questions for F.E.A.R.

- Whether the engine ignores Shift, Ctrl or Alt on its own bindings, and whether the F-keys are free.
- Whether the NVDA profile fix and sleep mode behave in this game as NVDA's source suggests.
- Whether a key named by a sign in one of the game's own hints (";") is spoken by a screen reader.
