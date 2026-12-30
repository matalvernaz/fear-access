// scenes.h: when to say that the game has taken the controls, and that the player has them back. Nothing here touches the game or Windows, so tools/test_logic.c runs it offline; game.c feeds it the game's three signs once a frame and speaks what it returns.
//
// The game takes the controls in three ways the mod can read. Story mode (CPlayerMgr's m_bStoryMode, set by the level's script for a story sequence: weapons away, no firing, and "Skip story sequence" in Escape's menu when it can be skipped), the movement lock (m_bAllowPlayerMovement: a cinematic camera, the server or a stun switches the player's input off altogether), and being moved (a ride: the vehicle manager's physics model is a "player lure" and the game carries the player along; or an animation the level plays on the player's own body, which goes where the animation says; either way the walking keys do nothing although the other two say the player is free). Any one means the player isn't free; what holds when the player is told decides the words. The player is told once when that starts and once when it's over.
//
// Being moved was found by the first new game started in a hidden run (Dec 29): the opening's story mode ended with the player still in the car that drives into the alley, the mod said "You have the controls.", and for seven and a half seconds more the game drove the car (the ride) and then lifted the player out of it (the animation, "getout"). By the SDK's source neither comes from the player's own keys, and both take the walking keys away: only a level's own command to the player starts them (FOLLOWLURE and ANIMATE); on a ride the player's place is set to the lure's every frame; and while such an animation plays the game moves the player by the animation in place of the keys and refuses crouching, zooming and changing weapon (CMoveMgr::UpdateMotion, CPlayerBodyMgr). A looping or lingering animation lasts until the level stops it or plays another. The game's levels use them for getting out of the car, sitting in and leaving a helicopter, the rope down from one, passing out and getting up, a fall down a vent and one vision.
//
// None of the three is said the moment it changes. A level starts free for a moment before its opening scene begins (98 ms on Dec 28), cameras may hand over through a frame of freedom, and a stun too short to notice isn't news: a change has to hold for a while first. And the first thing ever seen is only said if it's a scene: play starting isn't news either.

#pragma once

#include <stdint.h>

enum SceneLine {
	SCENE_LINE_NONE,

	// A story sequence has begun.
	SCENE_LINE_STORY,

	// The game has switched the player's input off outside a story sequence.
	SCENE_LINE_TAKEN,

	// Play is free again.
	SCENE_LINE_BACK,
	SCENE_LINE_COUNT
};

// How long a change must hold before it's said, in milliseconds.
#define SCENES_TAKEN_AFTER_MS 300
#define SCENES_BACK_AFTER_MS 700

typedef struct Scenes {
	// What the player was last told, or taken as known without a word: -1 nothing yet, 0 free, 1 not free.
	int told;

	// What the last step saw (-1 before the first), and when that began.
	int seen;
	uint32_t since;
} Scenes;

// Before the first step, and whenever a level ends: what comes next is looked at afresh.
void scenes_reset(Scenes* scenes);

// Once a frame during play: story is the game's story mode, may_move its movement flag, carried whether the game moves the player along (a ride or an animation), now a millisecond clock (it may wrap). Returns the line to say now, mostly SCENE_LINE_NONE.
int scenes_step(Scenes* scenes, int story, int may_move, int carried, uint32_t now);

// The words for a line.
const char* scenes_text(int line);
