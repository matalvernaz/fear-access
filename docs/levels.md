# What the level files tell us

Measured with tools/levels_report.py over the 27 files in Worlds/Release of the GOG release (patch 1.08); running it over your own copy gives the full numbers.

## The short version

Navigation looks workable, but the AI's map of walkable space can't be the whole answer. Every campaign level has one (only Aftermath, the short ending scene, doesn't), and it covers where the enemies go: roughly 1,500 to 10,000 square metres per level, with ladders, stairs, jumps, crawl spaces, ducking under, diving through windows and doors all marked as special links. But it was drawn for enemies, so the quiet stretches only the player walks are often missing. In the six levels I measured closely, the player's start point was anywhere from right on the map to 29 metres away from it (55 metres for the first level's briefing start), and the map came in 5 to 31 separate pieces that the AI never needs to join up.

So the plan is two layers. Both are plausible from what's in the files; neither is proven yet:

1. Where to go next: the designers' own triggers. Story beats carry numbered names (100_, 120_, 131_, 140_ in the first level) on their triggers, look-at triggers and scenes, and every level ends with a "msg player exitlevel" command we can find. Only the first level has been read closely enough to see that ordering, and the number of player triggers varies a lot (none in Moody, one each in Hives and Vault, two in WTF_Exfil), so in some levels the route will have to come from other objects (doors, switches, scenes, the exit) or be placed by hand.
2. How to get there: our own walkable map for the player, built from each level's collision geometry, with the AI's map and its marked links (ladders, jumps, crawls) folded in. The collision geometry should be in the same files, but nobody has read it yet; that's the next research step and it could turn out harder than expected.

## Per-level notes worth keeping

- Most levels have one GameStartPoint; Intro has a second one for its briefing scene.
- Between a fifth and nearly all of a level's doors sit on the AI map (22 percent in Intro, 98 in Getting_Out). Switches are common (up to 31 in Facility_Bypass); which of them gate progress isn't worked out yet.
- Ladders appear in 13 of the 22 campaign levels, up to 10 per level.
- Story scenes (StoryMode objects) can end a level from their cleanup command, as in Intro.
- Aftermath has no nav mesh and two exits; at 2 MB it's probably mostly a scene (not checked in the game).

## The first level's way

Its own triggers mark the way in order (x, z; the middle number where there are three is the height): the loose boards at (1190, -1145); a door at (-1162, -1316, -410), with the hint about using things just before it at (-1100, -595); the rat at (-1100, -370); the flashlight hint at (-1350, 730); a scare at (-1025, 1550); the jump hint at (-2096, 3522); the crouch hint at (125, 4180); the hint about locks at (2075, 2580); then up to the end at (5320, -586, 7260). So a beacon could follow them. From the yard behind the boards the door is 24 metres to the west, behind walls.

## Where a level moves the player

Two kinds of command take walking away from the player, besides story scenes (src/plugin/scenes.h says how the mod tells). A ride: the level has the player follow a "player lure" (FOLLOWLURE). An animation on the player's own body (ANIMATE, sent to the player). Read from every level's script:

- Rides: Intro (five: the car, the briefing, a secret, one more and the helicopter), ATC_Roof, Aftermath, Docks, Facility_Bypass (a tram), Factory, Getting_Out, Vault (four, the lifts among them) and Wades.
- Animations: getting out of the car, helicopters (sitting, getting off, roping down), passing out and getting up (Intro, WTF_Entry and Wades), a fall down a vent in Bishop_Evac, and one vision in Alma.

Some lures let the player keep a weapon (the tram and the lifts may). Only the first level's car has been run.

## How the files are laid out

- World header: version 113, then offsets to the render, sector, object and blind-data sections.
- Objects: a class name, then properties (string, vector, colour, float, int, flags, quaternion, command, text). Name and Pos are on almost everything.
- Blind data: an index of (size, type, start) after the data. The nav mesh is type 0x83F47C31, and its block opens with one extra 32-bit value before the version (6). The layout after that is exactly CAINavMesh::RuntimeSetup's order; see tools/world.py.
