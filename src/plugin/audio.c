// audio.c plays the mod's sound cues through the game's own sound engine (ILTClientSoundMgr, which g_pLTClient hands out), the way the game plays its own: each cue is a 3D sound at a point in the world, so the engine pans it as the player turns, mixes it with the game's sound under the Sound effects volume, pauses it when the game pauses and stops it with everything else when a level ends. The cues go on the game's interface mix channel, which its slow motion, ear ringing and visions leave clear, as they do its own interface sounds.
//
// The cue files are plain .wav files (44.1 kHz mono 16-bit, like the game's own) in a folder the game reads as one of its own resource trees: Default.archcfg, the game's list of archives, names the folder (tools/install.py adds the line), and FEAR.exe adds each entry of that list as a tree, taking a directory as a folder of loose files (its find-first on the entry says whether it's a directory). So the engine finds the cues by game path, FEARAccess\Sounds\..., like its own sounds. audio_probe proves it at the first menu of every launch.
//
// Everything here runs on the game thread (the HUD update, the menus' updates, the key hooks, OnExitWorld), the only thread that may call the engine.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "build_108.h"
#include "engine.h"
#include "hidden.h"
#include "log.h"
#include "nav.h"
#include "settings.h"
#include "speech.h"

// PlaySoundInfo flags, mix channel and priority, from the SDK (ltbasedefs.h, SoundTypes.h).
#define FLAG_LOCAL 0x0u
#define FLAG_3D 0x2u
#define FLAG_LOOP 0x4u
#define FLAG_GET_HANDLE 0x10u
#define FLAG_CONTROL_VOLUME 0x40u
#define FLAG_CONTROL_PITCH 0x80u
#define FLAG_REVERB 0x100u
#define FLAG_CLIENT 0x200u
#define FLAG_FADE_CONTROL 0x40000u
#define MIX_INTERFACE 12
#define PRIORITY_PLAYER_HIGH 6

// Within the inner radius the engine plays a sound at the volume it's given, so every cue's level is the mod's own choice; beyond it the engine fades it out by distance.
#define INNER_RADIUS_CM 300.0f
#define OUTER_RADIUS_CM 2000.0f

// Where a one-off cue placed around the listener sounds from: ear height, a metre and a half away.
#define AROUND_CM 150.0f

// SetSoundVolume's fade time is in seconds (the game's breath loop fades over Breath.0.FadeTime, 1.0, from its client database).
#define FADE_SECONDS 0.15f
#define SILENT_STOP_MS 1500
#define RETRY_MS 3000
#define MOVED_CM 1.0f
#define PI 3.14159265f

#define SOUND_FOLDER "FEARAccess\\Sounds\\"

static const char* const cue_files[CUE_COUNT] = { "wall.wav", "opening.wav", "closing.wav", "blocked.wav", "aim_on.wav", "aim_up.wav", "aim_down.wav", "aim_level.wav" };
static const char* const loop_files[LOOP_SOUND_COUNT] = { "hiss.wav", "hum.wav" };

typedef struct Loop {
	uint32_t handle;
	int sound;
	int volume;
	float angle;
	float distance;
	float position[3];
	DWORD silent_since;
	DWORD retry_at;
} Loop;

static Loop loops[LOOP_COUNT];
static int status = 0;
static int failures_logged = 0;
static int successes_logged = 0;
static int unreachable_logged = 0;
static int probed = 0;

// A hidden test run (hidden.h) has the game's sound off, and the engine then refuses every sound. That says nothing about the mod's files, and a test should see the mod go the way it goes when its sounds play: the tips that follow a first sound, the sound check, the help's sound list. So in such a run, once the engine has refused a sound whose file is where the installer puts it, no sound is offered to the engine any more. Each one is written to the log with its side, distance and level and counts as played, under a handle made up here; nothing is ever asked of the engine about such a handle, and nothing is heard. Outside a hidden run none of this happens.
#define UNHEARD_HANDLE 0xACCE0000u
#define UNHEARD_LINES 1500
static int unheard = 0;
static uint32_t unheard_made = 0;
static int unheard_lines = 0;

// Whether a cue's file is in the mod's sound folder beside the plugin.
static int file_in_place(const char* file) {
	wchar_t path[MAX_PATH];
	wchar_t whole[MAX_PATH + 96];
	HMODULE plugin = NULL;
	if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&file_in_place, &plugin)) {
		return 0;
	}
	DWORD length = GetModuleFileNameW(plugin, path, MAX_PATH);
	if (length == 0 || length >= MAX_PATH) {
		return 0;
	}
	wchar_t* slash = wcsrchr(path, L'\\');
	if (slash == NULL) {
		return 0;
	}
	*slash = L'\0';
	_snwprintf(whole, sizeof(whole) / sizeof(whole[0]), L"%ls\\fear_access_game\\FEARAccess\\Sounds\\%hs", path, file);
	whole[sizeof(whole) / sizeof(whole[0]) - 1] = L'\0';
	DWORD attributes = GetFileAttributesW(whole);
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

// A sound of a hidden run, written down in place of being played. Returns what start_sound returns for one that played.
static uint32_t unheard_sound(const char* name, const float* position, int volume, uint32_t flags) {
	float eye[3];
	float yaw = 0.0f;
	if (status != 1) {
		log_line("audio: the mod's sounds count as played from here on, unheard (first was %s)", name);
	}
	status = 1;
	if (unheard_lines < UNHEARD_LINES) {
		unheard_lines += 1;
		if (position != NULL && nav_listener(eye, &yaw)) {
			float dx = position[0] - eye[0];
			float dz = position[2] - eye[2];
			float degrees = (atan2f(dx, dz) - yaw) * 180.0f / PI;
			while (degrees > 180.0f) {
				degrees -= 360.0f;
			}
			while (degrees < -180.0f) {
				degrees += 360.0f;
			}
			log_line("audio: unheard: %s, volume %d, %.0f degrees to the %s, %.0f cm away%s%s", name, volume, fabsf(degrees), degrees < 0.0f ? "left" : "right", sqrtf(dx * dx + dz * dz), (flags & FLAG_LOOP) ? ", looping" : "", unheard_lines == UNHEARD_LINES ? " (the last such line of this run)" : "");
		} else {
			log_line("audio: unheard: %s without a place, volume %d", name, volume);
		}
	}
	if (flags & FLAG_GET_HANDLE) {
		unheard_made += 1;
		return UNHEARD_HANDLE | (unheard_made & 0xFFFFu);
	}
	return 1;
}

// The engine's calls on a sound that plays. A sound of a hidden run that was only written down has no handle the engine knows, so for those the answer is given here.
static void kill_sound(uint32_t handle) {
	if (!unheard) {
		engine_sound_kill(handle);
	}
}

static int set_sound_volume(uint32_t handle, int volume, float fade_seconds) {
	return unheard ? 1 : engine_sound_volume(handle, volume, fade_seconds);
}

static void set_sound_position(uint32_t handle, const float* position) {
	if (!unheard) {
		engine_sound_position(handle, position);
	}
}

void audio_install(uintptr_t game_client_base) {
	(void)game_client_base;
	memset(loops, 0, sizeof(loops));
}

int audio_status(void) {
	return status;
}

static int to_volume(float level) {
	if (!(level > 0.0f)) {
		return 0;
	}
	int volume = (int)(level * 100.0f + 0.5f);
	return volume < 1 ? 1 : (volume > 100 ? 100 : volume);
}

static void refused(const char* name, uint32_t result, int quiet) {
	if (failures_logged < 8) {
		failures_logged += 1;
		log_line("audio: the game wouldn't play %s (result %u)", name, result);
	}
	// Refused in play before anything has played: the files aren't where the game looks, so say so once. The probe at the first menu only logs, in case the game's sound isn't up yet there.
	if (status == 0 && !quiet) {
		status = -1;
		log_line("audio: no cue has played, so the mod's sound folder is probably missing or not named in Default.archcfg (tools/install.py puts both in place)");
		speech_say("The game can't find the accessibility sounds, so they're off. Please send fear_access.log from the scripts folder.", 0);
	}
}

// Plays a file from the mod's folder; returns its handle when asked for one (FLAG_GET_HANDLE), else 1 if it played, and 0 if the engine refused it.
static uint32_t start_sound(const char* file, const float* position, int volume, float pitch, uint32_t flags) {
	uint8_t info[SOUND_INFO_BYTES + 0x40];
	char name[SOUND_INFO_NAME_CAPACITY];
	float outer = OUTER_RADIUS_CM;
	float inner = INNER_RADIUS_CM;
	float doppler = 0.0f;
	int16_t mix = MIX_INTERFACE;
	uint32_t handle = 0;
	uint32_t result = 0;
	flags |= FLAG_CLIENT | FLAG_CONTROL_VOLUME;
	if (fabsf(pitch - 1.0f) > 0.001f) {
		flags |= FLAG_CONTROL_PITCH;
	}
	memset(info, 0, sizeof(info));
	_snprintf(name, sizeof(name), "%s%s", SOUND_FOLDER, file);
	name[sizeof(name) - 1] = '\0';
	memcpy(info + SOUND_INFO_FLAGS, &flags, 4);
	memcpy(info + SOUND_INFO_NAME, name, strlen(name) + 1);
	info[SOUND_INFO_PRIORITY] = PRIORITY_PLAYER_HIGH;
	memcpy(info + SOUND_INFO_OUTER_RADIUS, &outer, 4);
	memcpy(info + SOUND_INFO_INNER_RADIUS, &inner, 4);
	info[SOUND_INFO_VOLUME] = (uint8_t)volume;
	memcpy(info + SOUND_INFO_PITCH, &pitch, 4);
	if (position != NULL) {
		memcpy(info + SOUND_INFO_POSITION, position, 12);
	}
	memcpy(info + SOUND_INFO_MIX_CHANNEL, &mix, 2);
	memcpy(info + SOUND_INFO_DOPPLER, &doppler, 4);
	if (unheard) {
		return unheard_sound(name, position, volume, flags);
	}
	if (!engine_sound_play(info, &handle, &result)) {
		// 0xFFFFFFFF: the engine itself wasn't reachable (the menus' hooks can run before the play hooks have found it), which says nothing about the files.
		if (result == 0xFFFFFFFFu) {
			if (!unreachable_logged) {
				unreachable_logged = 1;
				log_line("audio: the game's sound engine isn't reachable yet, so %s waits", name);
			}
			return 0;
		}
		// A hidden test run in which nothing has played yet: the game's sound is off there. With the file in place, the refusal isn't about the mod.
		if (hidden_run() && status != 1 && file_in_place(file)) {
			unheard = 1;
			log_line("audio: the engine refused %s (result %u), as it refuses every sound in a hidden test run, where the game's sound is off; the file is in the mod's sound folder, so nothing more is offered to the game's sound engine in this run", name, result);
			return unheard_sound(name, position, volume, flags);
		}
		refused(name, result, (flags & FLAG_3D) == 0);
		return 0;
	}
	if (status != 1) {
		log_line("audio: the game plays the mod's sounds (first was %s)", name);
	}
	status = 1;
	if (successes_logged < 12) {
		successes_logged += 1;
		if (position != NULL) {
			log_line("audio: played %s at %.0f %.0f %.0f, volume %d%s", name, position[0], position[1], position[2], volume, (flags & FLAG_LOOP) ? ", looping" : "");
		} else {
			log_line("audio: played %s without a place, volume %d", name, volume);
		}
	}
	if (flags & FLAG_GET_HANDLE) {
		// The handle that stays the sound's until it's killed is the one in the info (CClientSoundMgr::PlaySound returns that one, not the out argument).
		memcpy(&handle, info + SOUND_INFO_HANDLE, 4);
		return handle;
	}
	return 1;
}

void audio_probe(void) {
	float seconds = -1.0f;
	if (probed || !engine_ready()) {
		return;
	}
	probed = 1;
	uint32_t handle = start_sound(cue_files[CUE_WALL], NULL, 1, 1.0f, FLAG_LOCAL | FLAG_GET_HANDLE);
	if (handle == 0) {
		log_line("audio: probe: the game refused the mod's first sound file");
		return;
	}
	if (unheard) {
		log_line("audio: probe: can't be made in a hidden test run, where the game's sound is off; whether the game reads the mod's sound folder isn't known from this run");
		return;
	}
	if (engine_sound_duration(handle, &seconds) && seconds > 0.0f) {
		log_line("audio: probe: the game reads the mod's sound folder (%s%s is %.2f seconds long)", SOUND_FOLDER, cue_files[CUE_WALL], seconds);
	} else {
		log_line("audio: probe: the game accepted %s%s but gave no length for it (%.2f), so it may not have found the file", SOUND_FOLDER, cue_files[CUE_WALL], seconds);
	}
	kill_sound(handle);
}

// A point around the listener: angle from where the player faces (positive to the right), at ear height.
static int around(float angle, float distance, float* position) {
	float eye[3];
	float yaw = 0.0f;
	if (!nav_listener(eye, &yaw)) {
		return 0;
	}
	position[0] = eye[0] + sinf(yaw + angle) * distance;
	position[1] = eye[1];
	position[2] = eye[2] + cosf(yaw + angle) * distance;
	return 1;
}

// The Accessibility page's volumes, 0 to 100: movement sounds scale the walking cues as they are; wall sounds scale the constant ones, whose files hold twice the level that was tuned by ear on Nov 14, so the page's default of 50 is that level; and the aim sound has a level of its own, since it's heard at other moments and for another reason than either.
static float movement_scale(void) {
	return (float)settings.movement_sounds / 100.0f;
}

static float cue_scale(int cue) {
	return cue >= CUE_AIM_ON && cue <= CUE_AIM_LEVEL ? (float)settings.aim_sound / 100.0f : movement_scale();
}

static float wall_scale(void) {
	return (float)settings.wall_sounds / 100.0f;
}

void audio_play_at(int cue, const float* position, float volume, float pitch) {
	if (cue < 0 || cue >= CUE_COUNT) {
		return;
	}
	int level = to_volume(volume * cue_scale(cue));
	if (level == 0) {
		return;
	}
	start_sound(cue_files[cue], position, level, pitch, FLAG_3D | FLAG_REVERB);
}

void audio_play(int cue, float pan, float volume, float pitch) {
	float position[3];
	pan = pan < -1.0f ? -1.0f : (pan > 1.0f ? 1.0f : pan);
	if (around(pan * PI / 2.0f, AROUND_CM, position)) {
		audio_play_at(cue, position, volume, pitch);
	}
}

static void stop_loop(Loop* loop) {
	if (loop->handle != 0) {
		kill_sound(loop->handle);
		if (unheard && unheard_lines < UNHEARD_LINES) {
			unheard_lines += 1;
			log_line("audio: unheard: %s%s stopped", SOUND_FOLDER, loop_files[loop->sound]);
		}
	}
	loop->handle = 0;
	loop->volume = 0;
	loop->silent_since = 0;
}

void audio_loop(int index, int sound, float angle, float distance, float volume) {
	if (index < 0 || index >= LOOP_COUNT || sound < 0 || sound >= LOOP_SOUND_COUNT) {
		return;
	}
	Loop* loop = &loops[index];
	int level = to_volume(volume * wall_scale());
	DWORD now = GetTickCount();
	if (loop->handle != 0 && loop->sound != sound) {
		stop_loop(loop);
	}
	if (level == 0) {
		if (loop->handle != 0 && loop->volume != 0) {
			set_sound_volume(loop->handle, 0, FADE_SECONDS);
			loop->volume = 0;
			loop->silent_since = now;
		}
		return;
	}
	loop->angle = angle;
	loop->distance = distance;
	if (loop->handle == 0) {
		float position[3];
		if ((loop->retry_at != 0 && (int)(now - loop->retry_at) < 0) || !around(angle, distance, position)) {
			return;
		}
		loop->handle = start_sound(loop_files[sound], position, level, 1.0f, FLAG_3D | FLAG_REVERB | FLAG_LOOP | FLAG_GET_HANDLE | FLAG_FADE_CONTROL);
		if (loop->handle == 0) {
			loop->retry_at = (now + RETRY_MS) | 1u;
			return;
		}
		loop->retry_at = 0;
		loop->sound = sound;
		loop->volume = level;
		loop->silent_since = 0;
		memcpy(loop->position, position, sizeof(loop->position));
		return;
	}
	if (level != loop->volume) {
		// A glide rather than a step, since walls move closer ten times a second.
		if (!set_sound_volume(loop->handle, level, FADE_SECONDS)) {
			log_line("audio: a constant sound stopped answering, so it starts again");
			loop->handle = 0;
			loop->volume = 0;
			return;
		}
		loop->volume = level;
	}
	loop->silent_since = 0;
}

void audio_stop_loops(void) {
	for (int index = 0; index < LOOP_COUNT; index++) {
		stop_loop(&loops[index]);
	}
}

void audio_stop_loop(int index) {
	if (index >= 0 && index < LOOP_COUNT) {
		stop_loop(&loops[index]);
	}
}

void audio_tick(void) {
	DWORD now = GetTickCount();
	for (int index = 0; index < LOOP_COUNT; index++) {
		Loop* loop = &loops[index];
		if (loop->handle == 0) {
			continue;
		}
		if (loop->volume == 0 && loop->silent_since != 0 && now - loop->silent_since > SILENT_STOP_MS) {
			stop_loop(loop);
			continue;
		}
		// The listener moves every frame and the walls are measured ten times a second, so each constant sound is placed again every frame from its angle and distance: it stays beside the player instead of lagging behind as they turn.
		float position[3];
		if (!around(loop->angle, loop->distance, position)) {
			continue;
		}
		float dx = position[0] - loop->position[0];
		float dy = position[1] - loop->position[1];
		float dz = position[2] - loop->position[2];
		if (dx * dx + dy * dy + dz * dz > MOVED_CM * MOVED_CM) {
			set_sound_position(loop->handle, position);
			memcpy(loop->position, position, sizeof(loop->position));
		}
	}
}

void audio_world_exit(void) {
	int playing = 0;
	for (int index = 0; index < LOOP_COUNT; index++) {
		playing += loops[index].handle != 0;
	}
	audio_stop_loops();
	if (playing > 0) {
		log_line("audio: the level is ending, so %d constant sound%s stopped with it", playing, playing == 1 ? "" : "s");
	}
}
