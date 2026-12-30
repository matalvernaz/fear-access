// aimcue.c: see aimcue.h.

#include <math.h>

#include "aimcue.h"

void aimcue_start(AimCue* cue, uint32_t now) {
	cue->live = 1;
	cue->renewed = now;
	cue->anchored = now;
	cue->sounded = 0;
	cue->last_sound = AIM_SOUND_NONE;
	cue->last_at = now;
	cue->away = 0;
	cue->away_since = now;
	cue->searching = 0;
	cue->searched_side = 0.0f;
	cue->searched_rise = 0.0f;
}

void aimcue_renew(AimCue* cue, uint32_t now) {
	if (cue->live) {
		cue->renewed = now;
		cue->anchored = now;
		cue->searching = 0;
	}
}

void aimcue_stop(AimCue* cue) {
	cue->live = 0;
}

uint32_t aimcue_beep_every(float off_degrees) {
	// Written so that an angle that isn't a number counts as near.
	if (!(off_degrees > AIM_NEAR_DEGREES)) {
		return AIM_BEEP_FASTEST_MS;
	}
	if (off_degrees >= AIM_FAR_DEGREES) {
		return AIM_BEEP_SLOWEST_MS;
	}
	float share = (off_degrees - AIM_NEAR_DEGREES) / (AIM_FAR_DEGREES - AIM_NEAR_DEGREES);
	return AIM_BEEP_FASTEST_MS + (uint32_t)(share * (float)(AIM_BEEP_SLOWEST_MS - AIM_BEEP_FASTEST_MS) + 0.5f);
}

static int beep_for(const AimCueInput* input) {
	float rise = input->rise_degrees;
	if (fabsf(rise) >= AIM_RISE_FLOOR_DEGREES && fabsf(rise) >= AIM_RISE_SHARE * fabsf(input->side_degrees)) {
		return rise > 0.0f ? AIM_SOUND_UP : AIM_SOUND_DOWN;
	}
	return AIM_SOUND_LEVEL;
}

void aimcue_step(AimCue* cue, const AimCueInput* input, uint32_t now, AimCueOutput* output) {
	output->sound = AIM_SOUND_NONE;
	output->pan_degrees = 0.0f;
	output->ended = AIM_END_NONE;
	if (!cue->live) {
		return;
	}

	// Turned well away, and still so a moment later: the player has left the thing.
	if (input->off_degrees > AIM_AWAY_DEGREES) {
		if (!cue->away) {
			cue->away = 1;
			cue->away_since = now;
		} else if (now - cue->away_since >= AIM_AWAY_MS) {
			cue->live = 0;
			output->ended = AIM_END_AWAY;
			return;
		}
	} else {
		cue->away = 0;
	}

	int sound = input->on_target ? AIM_SOUND_ON : beep_for(input);

	// The view leaving the thing, or coming back to it, is news: the session goes on from here, and the new sound comes at once instead of waiting its turn.
	int turned = cue->sounded && ((sound == AIM_SOUND_ON) != (cue->last_sound == AIM_SOUND_ON));
	if (turned) {
		cue->renewed = now;
		cue->searching = 0;
	}

	// Off the thing, and it has moved against the view since the session last had a reason to go on: the player is steering back to it, or it is moving. Going silent now would leave them without the one sound that says when the view is on it again. A view at rest gives no such reason. (Written so that an angle that isn't a number never counts as a move.)
	if (sound == AIM_SOUND_ON) {
		cue->searching = 0;
	} else if (!cue->searching) {
		cue->searching = 1;
		cue->searched_side = input->side_degrees;
		cue->searched_rise = input->rise_degrees;
	} else {
		float side = input->side_degrees - cue->searched_side;
		float rise = input->rise_degrees - cue->searched_rise;
		if (side * side + rise * rise >= AIM_SEARCH_DEGREES * AIM_SEARCH_DEGREES) {
			cue->renewed = now;
			cue->searched_side = input->side_degrees;
			cue->searched_rise = input->rise_degrees;
		}
	}
	if (now - cue->renewed >= AIM_QUIET_AFTER_MS || now - cue->anchored >= AIM_LONGEST_MS) {
		cue->live = 0;
		output->ended = AIM_END_QUIET;
		return;
	}
	if (cue->sounded) {
		uint32_t since = now - cue->last_at;
		uint32_t every = sound == AIM_SOUND_ON ? AIM_ON_EVERY_MS : aimcue_beep_every(input->off_degrees);
		if (since < AIM_MINIMUM_GAP_MS || (!turned && since < every)) {
			return;
		}
	}
	cue->sounded = 1;
	cue->last_sound = sound;
	cue->last_at = now;
	output->sound = sound;
	if (sound != AIM_SOUND_ON && fabsf(input->side_degrees) >= AIM_SIDE_FLOOR_DEGREES) {
		float pan = input->side_degrees * AIM_PAN_GAIN;
		output->pan_degrees = pan > AIM_PAN_MOST_DEGREES ? AIM_PAN_MOST_DEGREES : (pan < -AIM_PAN_MOST_DEGREES ? -AIM_PAN_MOST_DEGREES : pan);
	}
}

int aimcue_tilt(int tilted, uint32_t tilted_ms, int shot_known, uint32_t since_shot_ms, int kicks) {
	if (kicks && shot_known && since_shot_ms <= AIM_KICK_AFTER_SHOT_MS) {
		return AIM_TILT_KICK;
	}
	if (!tilted) {
		return AIM_TILT_SAME;
	}
	if (!kicks) {
		return AIM_TILT_OWN;
	}
	return tilted_ms < AIM_KICK_GRACE_MS ? AIM_TILT_WAIT : AIM_TILT_OWN;
}
