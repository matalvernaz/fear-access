# Plan

What is built, what comes next, and why in this order. The order is set by what blocks play: menus first (nothing else matters if you can't start a game), then the game's own text, then getting around, then fighting. The design rules in CLAUDE.md apply to every step.

What is said to work below was shown in one of three ways, and each says which. Played: by a person, up to build 0.0.17. Scripts: run in the game itself, in front and with its sound on, by the test tools pressing real keys, up to build 0.0.20. Hidden runs: only seen in the log of a run nobody sees or hears (docs/testing.md says what that can't show).

## Built

- The menus: each screen's name, the selected item, a setting's value as it changes, popups with their buttons and text boxes, the profile list, the briefing. Played.
- The game's own text in play: tutorial hints, chapter titles, objectives, the game message list, the name of what the crosshair is on, the pickup prompt, Escape's menu and the mission screen. Played for the most part.
- The scanner: usable things, pickups, people, ladders, and the boards and vent covers that block a way until broken, nearest first, with names from the level files; a key that turns the view to the picked thing and aims at it, up and down too. Played; the aim missed a lot then, and its repair, with the words for whether a shot can land, was run by scripts.
- Walls and openings as sounds, with no key needed, through the game's own sound engine, in 3D and under the game's own volume. Played; the looks at chest and head height, and the name of what blocks you, were run by scripts.
- The mod's keys in the game's own Controls list, its settings on an Accessibility page in the game's Options, and an F1 help that pauses the game and names the player's own keys. The help was played; the Controls rows and the page were run by scripts; the key names in the help were seen in hidden runs.
- The aim sound (whether the view is still on the picked thing after the turn, and which way it drifted) and steady aim as a choice. Hidden runs only.
- Saying when the game takes the controls and gives them back: story sequences, rides, animations on the player's body. Hidden runs only.
- A word for a low thing in the way. Hidden runs only.
- The setup, which can install the game itself from GOG's files and fetches the newest build of the mod (docs/setup.md).

## Next

1. The scanner's list. Characters named by their own model record in the game instead of by where they stand, and "enemy" only for a person or a machine that hates you (a rat was called an enemy). What is in clear view first, then the same floor behind a wall, then other floors. A number when two things of one name are listed ("door 3").
2. Where to go: a beacon toward the next place the story wants you. Where that is comes from the designers' own triggers and each level's exit; how to get there from a walkable map built from the level's geometry, with the AI's map and its marked links folded in (docs/levels.md). Until then nothing says where to go after the first obstacle, which is what stops a new player soonest.
3. Learning to play: the game's string database holds lines like "Press |Forward| to move forward." that its first level never shows. The mod could have the game show them.
4. Menu faults: rows in the Controls list read with an empty middle column, entering one of its sections says nothing, two labels on screen are cut off or overlap, leaving the Accessibility page lands on Display.
5. "Not broken" when a shot at the picked board leaves it standing. The pistol scatters by up to 16 cm at 8 metres, and a board is 20 cm tall.
6. The help's hiss and hum samples are silent while the help has the game paused.

## The opening scenes, described

Description is worth having early for what plays before the player has to do anything. The first level opens with three scenes in a row (an opening cinematic, the briefing, the car ride with a vision), then has a vision and a closing scene later. Elsewhere there are few: Alma has two, Factory, Hives and WTF_Entry one each, and Aftermath is mostly the ending. Each is a StoryMode object in the level (all can be skipped), so the mod can tell when one starts and which it is. The splash movies are only the four logos.

The mod would speak timed lines from a scene's start, written to stay out of the way of its dialogue. Scares while the player has control depend on where they look, so they'd get short lines tied to the level's triggers instead, later.

## Fighting

Sounds for where enemies are and how far, whether you can see them, grenades landing near you, and the direction damage comes from. Aim help is opt-in. Slow motion stays the game's own.

## Things that break

No door in the game can be broken (every door in the level files has NeverDestroy set), but boards nailed across passages (the Board_200cm prefabs, about 46 across the game) and vent covers (a few dozen, opening crawl spaces) break when shot or hit, and open a way. Glass panes and windows (thousands) and office clutter break too. The level files mark them (NeverDestroy 0 with low HitPoints and a DamageCommand). They're plain world models without an effect, so whether one is still standing is asked of the engine with a ray near its position.

## Later

- The game on Steam: finding it, and loading the plugin there (it has no DxWrapper of its own). Only the GOG release is supported now.
- A switch that turns the whole mod off without taking it out, so that somebody sighted can play or help.
- Description of the story scenes beyond the opening.
- Extraction Point and Perseus Mandate: their code isn't in the SDK, so every hook has to be found again in their DLLs.
