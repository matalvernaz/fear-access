// blocker.h: where to look for what stops the player when the walls' three rays (at the player's middle, chest and head) found nothing ahead, and what the answer means. Plain logic with no game in it, so tools/test_logic.c runs it offline; walls.c casts the rays.
//
// Holding forward should walk you forward unless something is in the way, and then the mod should say so. The gap was a low thing: a thump, and no word. So when the three rays miss, more go out lower down, and in the gaps between the three. A hit only on the lower ones is "something low". Heights here are over the floor under the player.

#pragma once

// The engine carries the player up and over anything this low by itself (the game's DEFAULT_STAIRSTEP_HEIGHT, 40, which its StairStepHeight console variable could change but the game's own files don't), so nothing under it can be what stops them: stairs and kerbs stay out of it.
#define BLOCKER_STEP_CM 40.0f

// How far ahead the extra rays reach: the player is pushing against the thing, so it's within a step. Shorter than the walls' own 120 cm for naming things, so the next obstacle along isn't blamed.
#define BLOCKER_LOW_REACH_CM 80.0f

#define BLOCKER_MAXIMUM_PROBES 8

typedef struct BlockerProbe {
	// Over the floor, in centimetres.
	float height;

	// Below the player's middle: a hit here and nowhere higher is a low thing.
	int low;
} BlockerProbe;

enum BlockerVerdict {
	// Nothing found: something the rays can't see (the log says so).
	BLOCKER_NOTHING,

	// Something that only reaches up below the player's middle.
	BLOCKER_LOW,

	// Something at a height the three main rays pass above or below (a rail between the middle and the chest).
	BLOCKER_PART
};

// How high the player's middle is over the floor, from how far below it a ray found the floor: that distance when it's where a standing or crouched body has it (90 and 61, measured), and a standing body's 90 otherwise (the player is in the air, or no floor was found).
float blocker_middle(float floor_below_cm);

// The heights to probe for a body whose middle is middle_cm over the floor with headroom_cm of room above the middle. Returns how many, lowest first.
int blocker_probes(float middle_cm, float headroom_cm, BlockerProbe* probes, int capacity);

// What the probes found: distances[i] is how far ahead probe i hit, or negative for nothing within reach. which gets the probe whose hit should be named (the nearest of those that decide the verdict), or -1.
int blocker_verdict(const BlockerProbe* probes, const float* distances, int count, int* which);
