// walls.c gives sounds for the space around the player, with nothing to press. Constant ones: a soft low hiss from a wall near your left or right, from that side, and a low hum from a wall ahead, each growing from silence at 2 metres to loudest at the wall, so open space is quiet. One-off ones while you walk: an air whoosh on the side where the space opens up (a doorway, a junction), a soft pop on the side where it closes in again, and a thump when you push forward against something and don't move. All of it falls silent in menus and scenes. The game's own sound engine plays them (audio.c), each from where the wall is.
//
// Rays: eight directions (ahead, the diagonals, the sides, behind), each looked along at three heights (the player's middle, chest and head), and one ray straight down, through the engine's IntersectSegment, ten times a second during free play. The nearest thing found at any height is the wall in that direction, since it stops a standing body. Solid world geometry and solid objects (doors, crates, boards) stop a ray; the player and other characters don't, as a filter looks past them. Level rays don't sense stairs, drops or things lower than the player's middle yet.
// The semicolon key speaks the distances ahead, right, behind, left and down, with the name of a thing the scanner knows ("ahead loose board 0.4 metres"), and logs every ray with what it hit. Its first press also checks left and right: "Left" with a click on the left, then "Right" with a click on the right.
// Bumping into something: the thump, and then the name of what is in the way if it's a thing and not a wall ("loose board, chest high", "door, locked", a person's name).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "audio.h"
#include "blocker.h"
#include "build_108.h"
#include "controls.h"
#include "engine.h"
#include "gui.h"
#include "hidden.h"
#include "log.h"
#include "memory.h"
#include "nav.h"
#include "speech.h"
#include "tips.h"
#include "walls.h"

#define KEY_SEMICOLON 0xBA
#define KEY_FORWARD 'W'
#define RAY_COUNT 8
#define RAY_LENGTH_CM 600.0f
#define DOWN_LENGTH_CM 400.0f
#define UPDATE_MS 100
#define MOVED_CM 5.0f
#define JUMP_CM 300.0f
#define SIDE_CLOSED_CM 200.0f
#define SIDE_OPEN_CM 350.0f
#define BLOCKED_MS 400

// Pushing forward counts as blocked when it makes less headway than this along the way the player faces. A run is 430 cm a second; sliding slowly sideways along what's in the way (Dec 28: 16 cm a second along the boards) is still being blocked.
#define STALLED_CM_PER_SECOND 60.0f
#define MAXIMUM_CUES_PER_UPDATE 2
#define MAXIMUM_EXCLUDED 256
#define MAXIMUM_LIST_SIZE 1024
#define LIST_CHARACTERS 11
#define LIST_USABLE 36
#define FLAGS_SOLID_WORLD_AND_OBJECTS 3
#define PI 3.14159265f

// Ray directions in degrees from facing, positive to the right, and how each is said.
static const float ray_degrees[RAY_COUNT] = { 0.0f, 45.0f, 90.0f, 135.0f, 180.0f, -135.0f, -90.0f, -45.0f };
static const wchar_t* const ray_names[RAY_COUNT] = { L"ahead", L"ahead right", L"right", L"behind right", L"behind", L"behind left", L"left", L"ahead left" };
#define RAY_AHEAD 0
#define RAY_RIGHT 2
#define RAY_BEHIND 4
#define RAY_LEFT 6

// Each direction is looked along at three heights over the player's middle (which is 90 cm over the floor): the middle itself, the chest and the head. On Dec 28 the middle rays passed under two boards still nailed across a way at chest and head height (135 and 180 cm over the floor), the mod said "ahead open", and the player walked into them. A height the ceiling doesn't leave room for is left out.
#define HEIGHT_COUNT 3
static const float ray_heights[HEIGHT_COUNT] = { 0.0f, 40.0f, 82.0f };
#define HEADROOM_MARGIN_CM 3.0f

// What stops the player is looked for this far ahead, characters included.
#define BLOCKER_REACH_CM 120.0f

typedef struct Excluded {
	uint32_t objects[MAXIMUM_EXCLUDED];
	int count;
} Excluded;

static uintptr_t game_client = 0;
static volatile LONG pending_key = 0;

static DWORD last_update = 0;
static int initialized = 0;
static DWORD quiet_until = 0;
#define SETTLE_MS 1000
static float last_position[3];
static float distances[RAY_COUNT];
static uint32_t hit_objects[RAY_COUNT];
static float hit_points[RAY_COUNT][3];
static float hit_heights[RAY_COUNT];
static float headroom = 0.0f;
static float floor_distance = 0.0f;
static int side_open[2] = { -1, -1 };
static int blocked_played = 0;
static float previous_position[3];
static DWORD previous_update = 0;
static DWORD stalled_since = 0;
static DWORD last_ray_log = 0;
static int first_ray_logged = 0;
static int first_cue_logged = 0;
static int cues_this_update = 0;

// The sound check on the first semicolon press: what to do and when.
static int sound_check_stage = -1;
static DWORD sound_check_at = 0;
static int sound_check_done = 0;

static Excluded excluded;

static _Bool exclusion_filter(uint32_t object, void* user) {
	const Excluded* list = (const Excluded*)user;
	for (int index = 0; index < list->count; index++) {
		if (list->objects[index] == object) {
			return 0;
		}
	}
	return 1;
}

static uintptr_t effect_list(int list) {
	uint32_t shell = 0;
	if (!memory_read_u32(game_client + CLIENT_SHELL_GLOBAL, &shell) || shell == 0) {
		return 0;
	}
	return shell + SHELL_SFX_LISTS + (uintptr_t)list * SFX_LIST_BYTES;
}

// Whether an object is one of a list's effects' objects.
static int in_effect_list(int list_id, uint32_t object) {
	uintptr_t list = effect_list(list_id);
	uint32_t array = 0;
	uint32_t size = 0;
	if (list == 0 || object == 0 || !memory_read_u32(list + SFX_LIST_ARRAY, &array) || !memory_read_u32(list + SFX_LIST_SIZE, &size) || array == 0 || size > MAXIMUM_LIST_SIZE) {
		return 0;
	}
	for (uint32_t index = 0; index < size; index++) {
		uintptr_t effect = pointer_at(array, index);
		uint32_t effect_object = 0;
		if (effect != 0 && memory_read_u32(effect + SFX_SERVER_OBJECT, &effect_object) && effect_object == object) {
			return 1;
		}
	}
	return 0;
}

// The player's own object and every character's: rays look past them.
static void gather_excluded(uint32_t player_object) {
	uintptr_t list = effect_list(LIST_CHARACTERS);
	uint32_t array = 0;
	uint32_t size = 0;
	excluded.count = 0;
	excluded.objects[excluded.count++] = player_object;
	if (list == 0 || !memory_read_u32(list + SFX_LIST_ARRAY, &array) || !memory_read_u32(list + SFX_LIST_SIZE, &size) || array == 0 || size > MAXIMUM_LIST_SIZE) {
		return;
	}
	for (uint32_t index = 0; index < size && excluded.count < MAXIMUM_EXCLUDED; index++) {
		uintptr_t effect = pointer_at(array, index);
		uint32_t object = 0;
		if (effect != 0 && memory_read_u32(effect + SFX_SERVER_OBJECT, &object) && object != 0) {
			excluded.objects[excluded.count++] = object;
		}
	}
}

static float cast(const float* from, const float* direction, float length, uint32_t* object, float* point) {
	float to[3] = { from[0] + direction[0] * length, from[1] + direction[1] * length, from[2] + direction[2] * length };
	float hit[3];
	*object = 0;
	if (!engine_intersect(from, to, FLAGS_SOLID_WORLD_AND_OBJECTS, exclusion_filter, &excluded, hit, object)) {
		if (point) {
			memcpy(point, to, sizeof(to));
		}
		return length;
	}
	if (point) {
		memcpy(point, hit, sizeof(hit));
	}
	float dx = hit[0] - from[0];
	float dy = hit[1] - from[1];
	float dz = hit[2] - from[2];
	return sqrtf(dx * dx + dy * dy + dz * dz);
}

// Objects found wrapped around the player (the game's own movement object, which its body ray also looks past): most rays stop on one of them within a few centimetres.
#define MAXIMUM_SELF_OBJECTS 4
#define SELF_HIT_CM 40.0f
static uint32_t self_objects[MAXIMUM_SELF_OBJECTS];
static int self_object_count = 0;

// A ray for the rest of the mod (what the view is on, whether the way to a thing is clear): it looks past the player's own objects, and past every character too if asked.
int walls_cast(const float* from, const float* to, int past_characters, float* hit, uint32_t* object) {
	static Excluded list;
	uint32_t player_object = engine_client_object();
	list.count = 0;
	if (past_characters) {
		Excluded kept = excluded;
		gather_excluded(player_object);
		list = excluded;
		excluded = kept;
	} else if (player_object != 0) {
		list.objects[list.count++] = player_object;
	}
	for (int index = 0; index < self_object_count && list.count < MAXIMUM_EXCLUDED; index++) {
		list.objects[list.count++] = self_objects[index];
	}
	*object = 0;
	return engine_intersect(from, to, FLAGS_SOLID_WORLD_AND_OBJECTS, exclusion_filter, &list, hit, object);
}

static void cast_rays(const float* position, float yaw) {
	// How much room there is over the player's middle: the chest and head rays only go out where the ceiling leaves room for them (crouched in a vent, they'd start inside it).
	float up[3] = { 0.0f, 1.0f, 0.0f };
	uint32_t ceiling = 0;
	headroom = cast(position, up, ray_heights[HEIGHT_COUNT - 1] + HEADROOM_MARGIN_CM, &ceiling, NULL);

	// A crouched body is shorter. The player's middle is as far over the floor as the body reaches above it (90 cm standing, 61 crouched, measured), so a ray higher than that would go over the player's head and find things they pass under. The floor's distance is the last update's.
	float reach = floor_distance > 1.0f && floor_distance < headroom ? floor_distance : headroom;
	for (int ray = 0; ray < RAY_COUNT; ray++) {
		float angle = yaw + ray_degrees[ray] * PI / 180.0f;
		float direction[3] = { sinf(angle), 0.0f, cosf(angle) };
		distances[ray] = RAY_LENGTH_CM + 1.0f;
		for (int height = 0; height < HEIGHT_COUNT; height++) {
			if (height > 0 && ray_heights[height] > reach - HEADROOM_MARGIN_CM) {
				continue;
			}
			float from[3] = { position[0], position[1] + ray_heights[height], position[2] };
			float point[3];
			uint32_t object = 0;
			float distance = cast(from, direction, RAY_LENGTH_CM, &object, point);
			if (distance < distances[ray]) {
				distances[ray] = distance;
				hit_objects[ray] = object;
				hit_heights[ray] = ray_heights[height];
				memcpy(hit_points[ray], point, sizeof(point));
			}
		}
	}
}

// If five or more rays stop on the same object right at the player, it's the player's own: look past it from now on.
static int find_self_object(void) {
	for (int ray = 0; ray < RAY_COUNT; ray++) {
		uint32_t object = hit_objects[ray];
		int same = 0;
		if (object == 0 || distances[ray] > SELF_HIT_CM) {
			continue;
		}
		for (int other = 0; other < RAY_COUNT; other++) {
			if (hit_objects[other] == object && distances[other] <= SELF_HIT_CM) {
				same += 1;
			}
		}
		if (same >= 5 && self_object_count < MAXIMUM_SELF_OBJECTS) {
			self_objects[self_object_count++] = object;
			log_line("walls: %d rays stop on object %08X within %.0f cm, so it's taken as the player's own and looked past from now on", same, object, SELF_HIT_CM);
			return 1;
		}
	}
	return 0;
}

static void cast_all(const float* position, float yaw, uint32_t player_object) {
	gather_excluded(player_object);
	for (int index = 0; index < self_object_count && excluded.count < MAXIMUM_EXCLUDED; index++) {
		excluded.objects[excluded.count++] = self_objects[index];
	}
	cast_rays(position, yaw);
	if (find_self_object()) {
		excluded.objects[excluded.count < MAXIMUM_EXCLUDED ? excluded.count++ : MAXIMUM_EXCLUDED - 1] = self_objects[self_object_count - 1];
		cast_rays(position, yaw);
	}
	float down[3] = { 0.0f, -1.0f, 0.0f };
	uint32_t floor_object = 0;
	floor_distance = cast(position, down, DOWN_LENGTH_CM, &floor_object, NULL);
	if (!first_ray_logged) {
		first_ray_logged = 1;
		log_line("walls: first rays: ahead %.0f (object %08X), floor %.0f below the player's position", distances[RAY_AHEAD], hit_objects[RAY_AHEAD], floor_distance);
	}
}

static int cue(int which, float pan, float volume, float pitch, const char* why) {
	if (cues_this_update >= MAXIMUM_CUES_PER_UPDATE) {
		return 0;
	}
	cues_this_update += 1;
	audio_play(which, pan, volume, pitch);
	if (!first_cue_logged) {
		first_cue_logged = 1;
		log_line("walls: first cue played");
	}
	log_line("walls cue: %s", why);
	return 1;
}

// The constant sounds (a wall should sound all the time, not only when you walk into it): each side's wall as a soft hiss from that side, a wall ahead as a low hum. Each grows from silence at 2 metres to its loudest at the wall, by the square of how near it is, so far walls stay faint. A side counts its diagonals too, by how far they reach sideways.
// They were tuned by ear on Nov 14: at first too loud, then the hum too quiet. Their loudest levels (0.16 for the hiss, 0.25 for the hum, against a full-scale sound) are now in the sound files themselves (tools/make_sounds.py), so the game's 0 to 100 volume steps cover the whole way from silence to a wall right there. Since build 0.0.17 the game's sound engine plays them, from where each wall is, which no longer lets the hum's pitch rise as it nears; it grows louder instead.
#define PRESENCE_RANGE_CM 200.0f
#define DIAGONAL 0.7071f
#define TIP_PRESENCE 0.25f
#define NEAREST_PLACE_CM 25.0f

static float presence(float distance) {
	if (distance >= PRESENCE_RANGE_CM) {
		return 0.0f;
	}
	float nearness = 1.0f - distance / PRESENCE_RANGE_CM;
	return nearness * nearness;
}

// Each sound comes from the wall's side at the wall's distance (never closer than a hand's width, so it doesn't sit inside the head), placed again every frame around the listener by audio.c.
static void set_presence(void) {
	float left = fminf(distances[RAY_LEFT], fminf(distances[RAY_LEFT + 1], distances[RAY_LEFT - 1]) * DIAGONAL);
	float right = fminf(distances[RAY_RIGHT], fminf(distances[RAY_RIGHT - 1], distances[RAY_RIGHT + 1]) * DIAGONAL);
	float ahead = distances[RAY_AHEAD];
	audio_loop(LOOP_LEFT, SOUND_HISS, -PI / 2.0f, fmaxf(left, NEAREST_PLACE_CM), presence(left));
	audio_loop(LOOP_RIGHT, SOUND_HISS, PI / 2.0f, fmaxf(right, NEAREST_PLACE_CM), presence(right));
	audio_loop(LOOP_AHEAD, SOUND_HUM, 0.0f, fmaxf(ahead, NEAREST_PLACE_CM), presence(ahead));
	if (audio_status() == 1 && fmaxf(presence(left), presence(right)) > TIP_PRESENCE) {
		tips_later("wall_side", "The soft hiss on one side is a wall beside you. It gets louder as you get closer.");
	}
	if (audio_status() == 1 && presence(ahead) > TIP_PRESENCE) {
		tips_later("wall_ahead", "The low hum is a wall ahead. It gets louder as you get closer.");
	}
}

static void silence_presence(void) {
	audio_loop(LOOP_LEFT, SOUND_HISS, -PI / 2.0f, PRESENCE_RANGE_CM, 0.0f);
	audio_loop(LOOP_RIGHT, SOUND_HISS, PI / 2.0f, PRESENCE_RANGE_CM, 0.0f);
	audio_loop(LOOP_AHEAD, SOUND_HUM, 0.0f, PRESENCE_RANGE_CM, 0.0f);
}

// What changed at the sides since the last update, as one-off sounds: a whoosh where the space opens, a soft pop where it closes in. Called only while the player is moving; standing or turning only refreshes the state.
static void sound_changes(int moved) {
	const int side_rays[2] = { RAY_LEFT, RAY_RIGHT };
	const float side_pan[2] = { -0.9f, 0.9f };
	for (int side = 0; side < 2; side++) {
		float distance = distances[side_rays[side]];
		int open = side_open[side];
		if (distance < SIDE_CLOSED_CM) {
			open = 0;
		} else if (distance > SIDE_OPEN_CM) {
			open = 1;
		}
		if (moved && side_open[side] == 0 && open == 1) {
			if (cue(CUE_OPENING, side_pan[side], 0.7f, 1.0f, side == 0 ? "opening on the left" : "opening on the right")) {
				tips_later("opening", "A whoosh on one side means the space opens up there, like a doorway.");
			}
		} else if (moved && side_open[side] == 1 && open == 0) {
			if (cue(CUE_CLOSING, side_pan[side], 0.6f, 1.0f, side == 0 ? "closing in on the left" : "closing in on the right")) {
				tips_later("closing", "A soft pop on one side means a wall closes in again there.");
			}
		}
		side_open[side] = open;
	}
}

static void distance_words(float distance, wchar_t* text, size_t capacity) {
	if (distance >= RAY_LENGTH_CM - 1.0f) {
		_snwprintf(text, capacity, L"open");
	} else if (distance < 300.0f) {
		_snwprintf(text, capacity, L"%.1f metres", distance / 100.0f);
	} else {
		_snwprintf(text, capacity, L"%d metres", (int)(distance / 100.0f + 0.5f));
	}
	text[capacity - 1] = L'\0';
}

// The semicolon key: distances ahead, right, behind, left and down, every ray logged with what it hit.
static void speak_surroundings(void) {
	static const int spoken[4] = { RAY_AHEAD, RAY_RIGHT, RAY_BEHIND, RAY_LEFT };
	wchar_t text[TEXT_CAPACITY];
	wchar_t part[64];
	wchar_t distance[32];
	text[0] = L'\0';
	for (int index = 0; index < 4; index++) {
		int ray = spoken[index];
		wchar_t name[48];
		distance_words(distances[ray], distance, 32);

		// A thing the scanner knows is named: "ahead loose board 0.4 metres". A plain wall is just its distance.
		if (distances[ray] < RAY_LENGTH_CM - 1.0f && nav_name_hit(hit_objects[ray], hit_points[ray], name, 48) == NAV_HIT_THING) {
			_snwprintf(part, 64, L"%ls %ls %ls", ray_names[ray], name, distance);
		} else {
			_snwprintf(part, 64, L"%ls %ls", ray_names[ray], distance);
		}
		part[63] = L'\0';
		append_part(text, TEXT_CAPACITY, part);
	}
	if (floor_distance < DOWN_LENGTH_CM - 1.0f) {
		_snwprintf(part, 64, L"floor %.1f metres down", floor_distance / 100.0f);
	} else {
		_snwprintf(part, 64, L"no floor within %d metres", (int)(DOWN_LENGTH_CM / 100.0f));
	}
	part[63] = L'\0';
	append_part(text, TEXT_CAPACITY, part);
	speech_say_wide(text, 1);
	for (int ray = 0; ray < RAY_COUNT; ray++) {
		const char* what = hit_objects[ray] == 0 ? "nothing" : (hit_objects[ray] == engine_main_world() ? "the level" : (in_effect_list(LIST_USABLE, hit_objects[ray]) ? "a usable object" : (in_effect_list(LIST_CHARACTERS, hit_objects[ray]) ? "a character" : "another object")));
		log_line("  ray %ls: %.0f, hit object %08X (%s), found %.0f cm over the middle", ray_names[ray], distances[ray], hit_objects[ray], what, hit_heights[ray]);
	}
	log_line("  ray down: %.0f; room over the middle: %.0f", floor_distance, headroom);
}

// Nothing ahead at the middle, chest or head, yet the player is stopped: more rays go out lower down and in the gaps between those three (blocker.c says where, and what the answer means). A thing only the low ones find is "something low"; before that there was the thump and no word for it.
static void say_hidden_blocker(const float* position, const float* direction) {
	BlockerProbe probes[BLOCKER_MAXIMUM_PROBES];
	float found[BLOCKER_MAXIMUM_PROBES];
	float points[BLOCKER_MAXIMUM_PROBES][3];
	uint32_t objects[BLOCKER_MAXIMUM_PROBES];
	wchar_t name[96];
	int which = -1;

	// The floor's distance is the last update's (a tenth of a second old at most).
	float middle = blocker_middle(floor_distance);
	int count = blocker_probes(middle, headroom, probes, BLOCKER_MAXIMUM_PROBES);
	for (int probe = 0; probe < count; probe++) {
		float from[3] = { position[0], position[1] - middle + probes[probe].height, position[2] };
		float to[3] = { from[0] + direction[0] * BLOCKER_LOW_REACH_CM, from[1], from[2] + direction[2] * BLOCKER_LOW_REACH_CM };
		found[probe] = -1.0f;
		objects[probe] = 0;
		if (walls_cast(from, to, 0, points[probe], &objects[probe])) {
			float dx = points[probe][0] - from[0];
			float dz = points[probe][2] - from[2];
			found[probe] = sqrtf(dx * dx + dz * dz);
		}
	}
	int verdict = blocker_verdict(probes, found, count, &which);
	if (verdict == BLOCKER_NOTHING || which < 0) {
		log_line("walls: blocked, with nothing found ahead: not within %.0f cm at the middle, chest or head, nor within %.0f cm at %d more heights from %.0f cm over the floor up (the middle is %.0f cm over it)", BLOCKER_REACH_CM, BLOCKER_LOW_REACH_CM, count, count > 0 ? probes[0].height : 0.0f, middle);
		return;
	}
	int kind = nav_describe_hit(objects[which], points[which], name, 96);
	log_line("walls: blocked by %ls (object %08X), %.0f cm ahead and %.0f cm over the floor, which the middle, chest and head rays miss: %s", name, objects[which], found[which], probes[which].height, verdict == BLOCKER_LOW ? "something low" : "something in the way");
	if (kind == NAV_HIT_THING) {
		speech_say_wide(name, 0);
	} else if (verdict == BLOCKER_LOW) {
		speech_say("Something low.", 0);
		tips_later("something_low", "Something low means a thing that only comes up to your legs or waist is stopping you. You may be able to jump onto it or over it with |Jump|, or walk round it.");
	} else {
		speech_say("Something in the way.", 0);
	}
}

// What stops the player: the nearest thing within a step ahead at any of the heights, characters included (the walls' own rays look past them). A wall isn't said, since the hum is the wall; a thing is, by the name the scanner gives it, after the thump.
static void say_blocker(const float* position, float yaw) {
	float direction[3] = { sinf(yaw), 0.0f, cosf(yaw) };
	float nearest = BLOCKER_REACH_CM + 1.0f;
	float nearest_point[3] = { 0.0f, 0.0f, 0.0f };
	float nearest_height = 0.0f;
	uint32_t nearest_object = 0;
	wchar_t name[96];
	for (int height = 0; height < HEIGHT_COUNT; height++) {
		if (height > 0 && ray_heights[height] > headroom - HEADROOM_MARGIN_CM) {
			continue;
		}
		float from[3] = { position[0], position[1] + ray_heights[height], position[2] };
		float to[3] = { from[0] + direction[0] * BLOCKER_REACH_CM, from[1], from[2] + direction[2] * BLOCKER_REACH_CM };
		float hit[3];
		uint32_t object = 0;
		if (!walls_cast(from, to, 0, hit, &object)) {
			continue;
		}
		float dx = hit[0] - from[0];
		float dz = hit[2] - from[2];
		float distance = sqrtf(dx * dx + dz * dz);
		if (distance < nearest) {
			nearest = distance;
			nearest_object = object;
			nearest_height = ray_heights[height];
			memcpy(nearest_point, hit, sizeof(hit));
		}
	}
	if (nearest > BLOCKER_REACH_CM) {
		say_hidden_blocker(position, direction);
		return;
	}
	int kind = nav_describe_hit(nearest_object, nearest_point, name, 96);
	log_line("walls: blocked by %ls (object %08X), %.0f cm ahead, %.0f cm over the middle", name, nearest_object, nearest, nearest_height);
	if (kind == NAV_HIT_THING) {
		speech_say_wide(name, 0);
	}
}

static void run_sound_check(DWORD now) {
	if (sound_check_stage < 0 || now < sound_check_at) {
		return;
	}
	switch (sound_check_stage) {
	case 0:
		speech_say("Sound check. Left.", 1);
		sound_check_at = now + 1400;
		break;
	case 1:
		audio_play(CUE_WALL, -1.0f, 1.0f, 1.0f);
		sound_check_at = now + 700;
		break;
	case 2:
		speech_say("Right.", 1);
		sound_check_at = now + 900;
		break;
	case 3:
		audio_play(CUE_WALL, 1.0f, 1.0f, 1.0f);
		sound_check_at = now + 800;
		break;
	default:
		sound_check_stage = -1;
		speak_surroundings();
		return;
	}
	sound_check_stage += 1;
}

int walls_key(int key) {
	if (key != KEY_SEMICOLON) {
		return 0;
	}
	InterlockedExchange(&pending_key, key);
	return 1;
}

void walls_tick(int free_to_move) {
	float position[3];
	float yaw = 0.0f;
	uint32_t player_object = 0;
	DWORD now = GetTickCount();
	LONG key = InterlockedExchange(&pending_key, 0);
	if (!free_to_move) {
		if (initialized) {
			silence_presence();
		}
		initialized = 0;

		// A sound check cut short runs again on the next semicolon.
		if (sound_check_stage >= 0) {
			sound_check_done = 0;
		}
		sound_check_stage = -1;

		// Objects taken as the player's own are found again when play carries on, so a wrong guess (a lift or vent around the player) doesn't last.
		self_object_count = 0;
		return;
	}

	run_sound_check(now);
	if (now - last_update < UPDATE_MS && key == 0) {
		return;
	}
	last_update = now;
	if (!nav_player_pose(position, &yaw, &player_object)) {
		return;
	}
	cast_all(position, yaw, player_object);

	// For a second after play becomes free (a load, a scene, a menu, the help), the walls stay silent: the first rays after a scene can come from where the scene left the player (Nov 14: walls 9 to 20 cm away all round for a second), which sounded as a burst.
	if (!initialized) {
		quiet_until = now + SETTLE_MS;
	}
	int settling = (int)(quiet_until - now) > 0;
	if (settling) {
		silence_presence();
	} else {
		set_presence();
	}
	cues_this_update = 0;
	float dx = position[0] - last_position[0];
	float dz = position[2] - last_position[2];
	float moved_by = sqrtf(dx * dx + dz * dz);

	// Headway since the last update along the way the player faces, in centimetres a second.
	float seconds = (float)(now - previous_update) / 1000.0f;
	float headway = seconds > 0.02f && seconds < 1.0f ? ((position[0] - previous_position[0]) * sinf(yaw) + (position[2] - previous_position[2]) * cosf(yaw)) / seconds : -1.0f;
	if (seconds > 0.02f) {
		memcpy(previous_position, position, sizeof(previous_position));
		previous_update = now;
	}

	// After a load, a teleport or a scene, take the space as it is, silently.
	if (!initialized || moved_by > JUMP_CM || settling) {
		initialized = 1;
		side_open[0] = distances[RAY_LEFT] > SIDE_OPEN_CM;
		side_open[1] = distances[RAY_RIGHT] > SIDE_OPEN_CM;
		memcpy(last_position, position, sizeof(last_position));
		blocked_played = 0;
		stalled_since = 0;
	} else {
		int moved = moved_by > MOVED_CM;
		sound_changes(moved);
		if (moved) {
			memcpy(last_position, position, sizeof(last_position));
			}

		// Pushing forward without moving: one thump until you move again or let go, then the name of what is in the way if it has one. Forward is read through the player's own binding for it; only if that can't be read, as the W key.
		int pushing = controls_game_command(GAME_COMMAND_FORWARD);
		if (pushing < 0) {
			pushing = hidden_key_down_now(KEY_FORWARD);
		}
		if (!pushing || headway > STALLED_CM_PER_SECOND) {
			blocked_played = 0;
			stalled_since = 0;
		} else if (headway >= -STALLED_CM_PER_SECOND) {
			if (stalled_since == 0) {
				stalled_since = now;
			}
			if (!blocked_played && now - stalled_since > BLOCKED_MS) {
				blocked_played = 1;
				if (cue(CUE_BLOCKED, 0.0f, 0.9f, 1.0f, "blocked")) {
					tips_later("blocked", "A thump means something is stopping you. If it's a thing and not a wall, its name is said.");
				}
				say_blocker(position, yaw);
			}
		}
		if (moved && now - last_ray_log > 1000) {
			last_ray_log = now;
			log_line("walls: ahead %.0f, ahead right %.0f, right %.0f, behind right %.0f, behind %.0f, behind left %.0f, left %.0f, ahead left %.0f, down %.0f", distances[0], distances[1], distances[2], distances[3], distances[4], distances[5], distances[6], distances[7], floor_distance);
		}
	}
	if (key == KEY_SEMICOLON) {
		if (!sound_check_done && audio_status() >= 0) {
			sound_check_done = 1;
			sound_check_stage = 0;
			sound_check_at = now;
			run_sound_check(now);
		} else if (sound_check_stage < 0) {
			speak_surroundings();
		}
	}
}

void walls_install(uintptr_t game_client_base) {
	game_client = game_client_base;
}
