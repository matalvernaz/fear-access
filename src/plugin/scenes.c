// scenes.c: see scenes.h.

#include "scenes.h"

void scenes_reset(Scenes* scenes) {
	scenes->told = -1;
	scenes->seen = -1;
	scenes->since = 0;
}

int scenes_step(Scenes* scenes, int story, int may_move, int carried, uint32_t now) {
	int taken = story || !may_move || carried;
	if (scenes->seen != taken) {
		scenes->seen = taken;
		scenes->since = now;
	}
	if (scenes->told == taken) {
		return SCENE_LINE_NONE;
	}

	// Unsigned, so the clock may wrap.
	uint32_t held = now - scenes->since;
	if (!taken) {
		if (held < SCENES_BACK_AFTER_MS) {
			return SCENE_LINE_NONE;
		}
		int first = scenes->told == -1;
		scenes->told = 0;
		return first ? SCENE_LINE_NONE : SCENE_LINE_BACK;
	}
	if (held < SCENES_TAKEN_AFTER_MS) {
		return SCENE_LINE_NONE;
	}
	scenes->told = 1;

	// By what holds now, not by what began it: the game may lock the player's input a few frames before it starts the sequence.
	return story ? SCENE_LINE_STORY : SCENE_LINE_TAKEN;
}

const char* scenes_text(int line) {
	switch (line) {
		// The game's own name for it: Escape's menu offers "Skip story sequence".
		case SCENE_LINE_STORY: return "Story sequence.";
		case SCENE_LINE_TAKEN: return "The game has the controls.";
		case SCENE_LINE_BACK: return "You have the controls.";
		default: return "";
	}
}
