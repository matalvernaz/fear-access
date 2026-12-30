// audio.h: the mod's sound cues, played by the game's own sound engine as the game plays its own: placed in the world in 3D, mixed with the game's sound under its Sound effects volume, paused when the game pauses, and stopped with every other sound when a level ends. Game thread only.

#pragma once

#include <stdint.h>

enum AudioCue {
	CUE_WALL,
	CUE_OPENING,
	CUE_CLOSING,
	CUE_BLOCKED,

	// The aim sound (aimcue.h): the tone for a view that is on the picked thing, and the beeps for one that has left it, with the thing above the view, below it, or level with it. These four go by the Accessibility page's Aim sound level; the ones above by its Movement sounds.
	CUE_AIM_ON,
	CUE_AIM_UP,
	CUE_AIM_DOWN,
	CUE_AIM_LEVEL,
	CUE_COUNT
};

// The constant sounds: the walls at either side and ahead, and one for the help's sound list.
enum AudioLoop {
	LOOP_LEFT,
	LOOP_RIGHT,
	LOOP_AHEAD,
	LOOP_DEMO,
	LOOP_COUNT
};

// What a constant sound plays: the soft hiss of a wall beside you, the low hum of a wall ahead. Each file holds its sound at its loudest (a wall right there), so a volume of 1 is that.
enum AudioLoopSound {
	SOUND_HISS,
	SOUND_HUM,
	LOOP_SOUND_COUNT
};

void audio_install(uintptr_t game_client_base);

// 1 once a cue has played, 0 before any has been tried, -1 once the game has refused the mod's sound files (they aren't installed, or its archive list doesn't name their folder). The first refusal is said aloud once.
int audio_status(void);

// Once, at the first menu: plays a cue too quietly to hear and asks the engine how long it is, which proves the game reads the mod's sound folder. The log says what happened.
void audio_probe(void);

// A one-off cue at a point in the world (centimetres, the engine's coordinates). volume 0 to 1, pitch 1 for normal.
void audio_play_at(int cue, const float* position, float volume, float pitch);

// The same around the listener: pan from -1 (left) through 0 (ahead) to 1 (right), at ear height, a metre and a half away.
void audio_play(int cue, float pan, float volume, float pitch);

// A constant sound around the listener: angle in radians from where the player faces (positive to the right), distance in centimetres, at ear height. Its place follows the listener every frame, so it stays put relative to the player while they walk and turn. It holds its volume (0 to 1) until set again; 0 fades it out, and once it has been silent for a moment it's stopped, to start again when it next has a volume.
void audio_loop(int loop, int sound, float angle, float distance, float volume);

// Stops every constant sound at once: when a menu comes up (the game may restart its sound system from Options) and before the help pauses the game, so nothing paused comes back stale.
void audio_stop_loops(void);

// Stops one constant sound at once.
void audio_stop_loop(int loop);

// Once a frame during play: moves the constant sounds with the listener and stops those that have been silent for a while.
void audio_tick(void);

// The level is ending (the game's OnExitWorld, just before it stops every sound): the mod's sounds end with it.
void audio_world_exit(void);
