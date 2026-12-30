// nav.c helps the player get around: a scanner of nearby things (usable objects, pickups, people, ladders, boards to break), read nearest first with distance and direction, and a key that turns the player to face the picked one. Keys, in free play only: Page Down next, Page Up previous, Home turns you to face it and says it again.
//
// Usable objects are only those the game itself counts as usable (the usable user flag, the crosshair's own test); the game gives every prop an activate effect, shell casings included. Doors opened by a switch or a trigger are kept as doors. Locked ones say so.
// Names: doors, switches and characters from the level's own table (names.c, made by tools/make_level_names.py), matched by where the game made each thing; pickups by the game's own pickup name (what its pickup prompt says); otherwise the kind. Every key press logs the whole list (each entry's name and where it came from, its object, its live and stored positions, its distance and angle, its user flags).
// Positions come from the engine (ILTClient::GetObjectPos), called on the game thread with object handles read in the same frame from the game's live effect lists. Facing comes from the player camera's rotation; turning writes it, as the game's own Center View does. Offsets are checked against patch 1.08 by tools/gen_build_header.py.
// Home aims, not just turns: the view ends on the thing's middle, solved from the eye every frame until it holds still, and the line then spoken says what the view's own ray found: "clear shot", "in reach" (a melee hit lands), or what is in the way. Each scanner line says what is in the way too. Every shot is logged with what the view was on.
// After an aim on a thing to shoot or break, the aim sound says whether the view is still on it (aimcue.h): a soft tone while it is, beeps once it has left, so the game's kick at every shot can be heard and answered instead of taken away.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "aimcue.h"
#include "audio.h"
#include "build_108.h"
#include "engine.h"
#include "game.h"
#include "gui.h"
#include "keys.h"
#include "log.h"
#include "memory.h"
#include "names.h"
#include "nav.h"
#include "recoil.h"
#include "settings.h"
#include "speech.h"
#include "tips.h"
#include "walls.h"

#define KEY_PAGE_UP 0x21
#define KEY_PAGE_DOWN 0x22
#define KEY_HOME 0x24
#define MAXIMUM_ENTRIES 256
#define MAXIMUM_LIST_SIZE 1024
#define SCAN_RADIUS_CM 6000.0f
#define CENTIMETRES_PER_METRE 100.0f
#define ABOVE_BELOW_CM 200.0f
#define STANCE_HATE 2
#define PI 3.14159265f

// The proof instruments from build 0.0.5 (facing as you turn, arrow presses, the game's own target checked against a fresh scan), off now that those are proven; the target check also handed the engine a handle read from game memory, which a removed object could leave stale.
#define NAV_PROOF_LOGS 0

enum Kind { KIND_USABLE, KIND_PICKUP, KIND_ENEMY, KIND_PERSON, KIND_BODY, KIND_LADDER, KIND_DOOR, KIND_BREAKABLE };

static const wchar_t* const kind_names[] = { L"something to use", L"pickup", L"enemy", L"person", L"body", L"ladder", L"door", L"something breakable" };

// Boards and vent covers that block a way until broken aren't in any of the game's lists, so they come from the level's table. Each is checked with a short ray through where it stands: if nothing is there any more, it's been broken. Their entries get ids of their own, made from their place in the table.
#define BREAKABLE_PROBE_CM 60.0f

// Aiming with Home: the steepest the view is turned up or down.
#define MAXIMUM_PITCH 1.3f

// The game's list of characters (the SDK's SFX id), for following one that moves.
#define CHARACTER_LIST 11

// User flags from the SDK (ClientServerShared.h), beside the generator-checked usable flag: USRFLG_MOVEABLE, set on doors and other moving world models, and USRFLG_ATTACH_HIDE1SHOW3, on things attached to characters.
#define USER_FLAG_MOVEABLE 0x20
#define USER_FLAG_ATTACHMENT 0x4
#define BREAKABLE_ID 0xB0000000u
#define FLAGS_SOLID_WORLD_AND_OBJECTS 3

// How far a name in the level's table may be from where the game put the thing: characters spawn exactly at the table's point, while a door or switch is kept at its centre and the table has its pivot.
#define CHARACTER_MATCH_CM 50.0f
#define WORLD_MODEL_MATCH_CM 500.0f
#define NAME_CAPACITY 64
#define PICKUP_AMMO 2
#define PICKUP_MOD 3

// The effect lists scanned (their type ids are the SDK's SFX ids), the class each must hold, and what its entries are.
static const struct {
	int list;
	const char* class_name;
	int kind;
} scanned_lists[] = {
	{ 36, "CActivateObjectFX", KIND_USABLE },
	{ 10, "CPickupItemFX", KIND_PICKUP },
	{ 11, "CCharacterFX", KIND_PERSON },
	{ 27, "CLadderFX", KIND_LADDER },
};

typedef struct NavEntry {
	uint32_t object;
	int kind;
	int list;
	uintptr_t effect;
	float position[3];
	float stored[3];
	float distance_cm;
	float bearing;
	uint32_t user_flags;
	int locked;
	int usable;
	wchar_t name[NAME_CAPACITY];
	char name_source[64];

	// The door or switch in the level's table this entry took its name from (one thing per table entry), and how far it was.
	const char* claim;
	float claim_cm;
} NavEntry;

static uintptr_t game_client = 0;

static NavEntry entries[MAXIMUM_ENTRIES];
static int entry_count = 0;
static uint32_t selected_object = 0;
static volatile LONG pending_key = 0;

// Home aims at the picked thing, up or down as well as round, so a shot or a hit lands on it. The eye isn't a fixed point over the player's feet: the camera rides the head of the player's own body, so it swings forward and down as the view tilts down, back and up as it tilts up (30 cm and more each way), and round with the view as it turns. Angles worked out before a turn are therefore wrong after it: on Dec 28, Home pressed with the view tilted up left the aim 3 degrees off a board 8 metres away, and four presses from 40 cm gave four different aims. So the aim is solved afresh from the eye every frame while the view glides there (eased in and out, at up to AIM_DEGREES_PER_SECOND, written as the game's own Center View writes it), and the glide only ends once the view has stayed on the target for a moment. If the player turns the view themselves meanwhile, the glide stops and leaves them in charge.
#define AIM_DEGREES_PER_SECOND 300.0f
#define AIM_SLOWEST_DEGREES_PER_SECOND 12.0f
#define AIM_EASE_IN_SECONDS 0.12f
#define AIM_EASE_OUT_PER_SECOND 20.0f
#define AIM_THERE_DEGREES 0.05f
#define AIM_STEADY_SECONDS 0.1
#define AIM_LONGEST_SECONDS 1.5
#define AIM_TAKEN_OVER_DEGREES 1.0f
#define AIM_FAILED_DEGREES 2.0f
static int aiming = 0;
static uint32_t aim_object = 0;
static int aim_follows = 0;
static float aim_point[3];
static int aim_wrote = 0;
static float aim_written_yaw = 0.0f;
static float aim_written_pitch = 0.0f;
static double aim_started = 0.0;
static double aim_last = 0.0;
static double aim_steady_since = -1.0;
static int aim_frames = 0;

// An aim leaves the view tilted at the thing: 65 degrees down at a low board from a step away. The game's use key works on what the middle of the view is on, so a player who walked on with the view on the floor couldn't open the next door, and wouldn't know why. Once the player walks or turns away from an aim, the tilt the mod gave the view is eased back to level. A tilt the player set themselves is never touched.
#define LEVEL_AFTER_CM 40.0f
#define LEVEL_AFTER_DEGREES 8.0f
#define LEVEL_DEGREES_PER_SECOND 150.0f
#define LEVEL_OWN_DEGREES 1.5f
static int aimed = 0;
static float aimed_yaw = 0.0f;
static float aimed_pitch = 0.0f;
static float aimed_position[3];
static int levelling = 0;
static float level_written_pitch = 0.0f;
static double level_last = 0.0;

// With the game's kick back (steady aim off), a shot tilts the view too, and that isn't the player's own tilt: aimcue.h's aimcue_tilt decides whose a tilt was, from the last shot seen and how long the view has been off where the aim or the levelling left it.
static int shot_known = 0;
static DWORD shot_at = 0;
static int tilted = 0;
static DWORD tilted_since = 0;

// The aim sound ends when a new turn starts, and a shot can start it; both are further down.
static void tone_stop(const char* why);
static void tone_shot(void);

// A melee hit lands on what is within this of the eye: measured on Dec 28, a board 117 cm from the eye broke and one 137 cm away didn't (the game's own figure for an unarmed hit is 130).
#define MELEE_REACH_CM 115.0f

// Boards nailed one above another across a way are told apart by how high they sit over the floor under them (in the first level: 90, 135 and 180 cm), so each board keeps its word wherever the player stands.
#define BOARD_LOW_BELOW_CM 112.0f
#define BOARD_CHEST_BELOW_CM 158.0f
#define FLOOR_SEARCH_CM 400.0f
#define FEET_BELOW_POSITION_CM 90.0f

// When the picked board breaks, the next one of the same stack (within this of it) is picked in its place.
#define SAME_STACK_CM 160.0f
#define PICK_WATCH_MS 150

// Page Down and Page Up carry on through the list from the picked thing only while the player stays put and keeps at it. Once they've walked a few metres since the last scanner key, or left it alone for longer than any line takes to hear, the next press starts again at the nearest thing. Before that, a player who walked on and pressed Page Down for what was nearest got the thing after their old pick, with the door they wanted behind it in the list.
#define FRESH_AFTER_CM 300.0f
#define FRESH_AFTER_SECONDS 30.0
static int key_place_known = 0;
static float key_place[3];
static double key_time = 0.0;

static float logged_yaw = 1000.0f;
static DWORD logged_yaw_at = 0;
static uint32_t logged_target = 0;

// A scan made only to name something (what a ray hit) writes nothing to the log.
static int scan_logging = 1;

static float wrap_angle(float angle) {
	while (angle > PI) {
		angle -= 2.0f * PI;
	}
	while (angle <= -PI) {
		angle += 2.0f * PI;
	}
	return angle;
}

static uintptr_t player_camera(void) {
	uint32_t player_manager = 0;
	uint32_t camera = 0;
	if (!memory_read_u32(game_client + PLAYER_MANAGER_GLOBAL, &player_manager) || player_manager == 0 || !memory_read_u32(player_manager + PLAYER_CAMERA, &camera)) {
		return 0;
	}
	return camera;
}

// The Hamilton product a * b, quaternions as x, y, z, w.
static void multiply(const float* a, const float* b, float* out) {
	out[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
	out[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
	out[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
	out[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}

// Which way the player faces: the yaw (radians, 0 along +Z, growing to the right) of the camera's rotation. can_turn says whether its world rotation is plain, so writing the local rotation sets the view directly.
static int read_facing(float* yaw, int* can_turn) {
	uintptr_t camera = player_camera();
	float local[4];
	float world[4];
	float view[4];
	if (camera == 0 || !memory_read(camera + CAMERA_LOCAL_ROTATION, local, sizeof(local)) || !memory_read(camera + CAMERA_WORLD_ROTATION, world, sizeof(world))) {
		return 0;
	}
	float length = local[0] * local[0] + local[1] * local[1] + local[2] * local[2] + local[3] * local[3];
	if (fabsf(length - 1.0f) > 0.02f) {
		return 0;
	}
	*can_turn = fabsf(world[0]) < 0.001f && fabsf(world[1]) < 0.001f && fabsf(world[2]) < 0.001f && fabsf(world[3] - 1.0f) < 0.001f;
	multiply(world, local, view);
	float forward_x = 2.0f * (view[0] * view[2] + view[3] * view[1]);
	float forward_z = 1.0f - 2.0f * (view[0] * view[0] + view[1] * view[1]);
	*yaw = atan2f(forward_x, forward_z);
	return 1;
}

// How far the view looks down (radians, positive down, as the game's LTRotation(pitch, yaw, 0) has it), from the same rotation as read_facing.
static int read_pitch(float* pitch) {
	uintptr_t camera = player_camera();
	float local[4];
	float world[4];
	float view[4];
	if (camera == 0 || !memory_read(camera + CAMERA_LOCAL_ROTATION, local, sizeof(local)) || !memory_read(camera + CAMERA_WORLD_ROTATION, world, sizeof(world))) {
		return 0;
	}
	multiply(world, local, view);
	float forward_x = 2.0f * (view[0] * view[2] + view[3] * view[1]);
	float forward_y = 2.0f * (view[1] * view[2] - view[3] * view[0]);
	float forward_z = 1.0f - 2.0f * (view[0] * view[0] + view[1] * view[1]);
	*pitch = atan2f(-forward_y, sqrtf(forward_x * forward_x + forward_z * forward_z));
	return 1;
}

// Where the player hears from: the camera's eye (the game moves its sound listener there every frame) and the way it faces.
int nav_listener(float* eye, float* yaw) {
	int can_turn = 0;
	uintptr_t camera = player_camera();
	return camera != 0 && memory_read(camera + CAMERA_POSITION, eye, 12) && read_facing(yaw, &can_turn);
}

// The view's rotation for a yaw and a pitch (positive looks down), as the game's own LTRotation(pitch, yaw, 0) builds it: yaw about Y, then pitch about the side axis.
static int write_view(uintptr_t camera, float yaw, float pitch) {
	float cy = cosf(yaw / 2.0f);
	float sy = sinf(yaw / 2.0f);
	float cp = cosf(pitch / 2.0f);
	float sp = sinf(pitch / 2.0f);
	float rotation[4] = { cy * sp, sy * cp, -sy * sp, cy * cp };
	return memory_write(camera + CAMERA_LOCAL_ROTATION, rotation, sizeof(rotation));
}

static int compare_entries(const void* left, const void* right) {
	float a = ((const NavEntry*)left)->distance_cm;
	float b = ((const NavEntry*)right)->distance_cm;
	return a < b ? -1 : (a > b ? 1 : 0);
}

static void copy_ascii(char* destination, const char* source, size_t capacity) {
	strncpy(destination, source, capacity - 1);
	destination[capacity - 1] = '\0';
}

// A name from the level's table for an entry, by where the game made it, with where it came from for the log.
static int name_from_table(NavEntry* entry, int kinds, float max_cm) {
	float gap = 0.0f;
	int kind = 0;
	const char* name = names_find(kinds, entry->stored, max_cm, &kind, &gap);
	if (!name) {
		return 0;
	}
	if (kind != NAME_CHARACTER) {
		entry->claim = name;
		entry->claim_cm = gap;
	}
	_snwprintf(entry->name, NAME_CAPACITY, L"%hs", name);
	entry->name[NAME_CAPACITY - 1] = L'\0';
	_snprintf(entry->name_source, sizeof(entry->name_source), "level table, %.0f cm off", gap);
	entry->name_source[sizeof(entry->name_source) - 1] = '\0';
	return 1;
}

// A character: the table's name for its spawn point if there is one, with enemy or dead put the way it reads: "enemy soldier", "Fettel, enemy", "dead soldier". A corpse or body is already dead.
static void name_character(NavEntry* entry) {
	wchar_t base[NAME_CAPACITY];
	if (!name_from_table(entry, NAME_CHARACTER, CHARACTER_MATCH_CM)) {
		copy_text(entry->name, kind_names[entry->kind], NAME_CAPACITY);
		return;
	}
	copy_text(base, entry->name, NAME_CAPACITY);
	int proper = base[0] >= L'A' && base[0] <= L'Z';
	int already_dead = wcscmp(base, L"corpse") == 0 || wcscmp(base, L"body") == 0;
	if (entry->kind == KIND_ENEMY) {
		_snwprintf(entry->name, NAME_CAPACITY, proper ? L"%ls, enemy" : L"enemy %ls", base);
	} else if (entry->kind == KIND_BODY && !already_dead) {
		_snwprintf(entry->name, NAME_CAPACITY, proper ? L"%ls, dead" : L"dead %ls", base);
	}
	entry->name[NAME_CAPACITY - 1] = L'\0';
}

static int flags_failure_logged = 0;

// What the usable gate drops near the player goes in the log with where the game made it, so a missing door can be found in the level file.
#define DROPPED_LOG_CM 1500.0f
#define SAME_THING_CM 150.0f

static void log_dropped(uint32_t object, const float* stored, const float* player, const char* why) {
	float dx = stored[0] - player[0];
	float dy = stored[1] - player[1];
	float dz = stored[2] - player[2];
	float distance = sqrtf(dx * dx + dy * dy + dz * dz);
	if (scan_logging && distance <= DROPPED_LOG_CM) {
		log_line("scan: dropped object %08X made at %.0f %.0f %.0f, %.1f m away: %s", object, stored[0], stored[1], stored[2], distance / CENTIMETRES_PER_METRE, why);
	}
}

// Each door or switch in the table names one thing: of several that matched the same entry (a door and the glass in it, a prop beside it), the nearest keeps the name. The others are "something to use" if they're usable, and dropped if not.
static void resolve_claims(const float* player) {
	const char* claims[MAXIMUM_ENTRIES];
	float claim_cm[MAXIMUM_ENTRIES];
	int loses[MAXIMUM_ENTRIES];
	for (int index = 0; index < entry_count; index++) {
		claims[index] = entries[index].claim;
		claim_cm[index] = entries[index].claim_cm;
	}
	names_resolve_claims(claims, claim_cm, entry_count, loses);
	int kept = 0;
	for (int index = 0; index < entry_count; index++) {
		NavEntry* entry = &entries[index];
		if (loses[index]) {
			if (!entry->usable) {
				log_dropped(entry->object, entry->stored, player, "not usable, and its door's name went to a nearer thing");
				continue;
			}

			// A door's glass and other parts share its activation, flag included, and sit at its centre: within a metre and a half of the one that kept the name, it's the same door.
			int same_thing = 0;
			for (int other = 0; other < entry_count; other++) {
				if (other != index && !loses[other] && claims[other] == claims[index]) {
					float dx = entries[other].stored[0] - entry->stored[0];
					float dy = entries[other].stored[1] - entry->stored[1];
					float dz = entries[other].stored[2] - entry->stored[2];
					same_thing = dx * dx + dy * dy + dz * dz < SAME_THING_CM * SAME_THING_CM;
					break;
				}
			}
			if (same_thing) {
				log_dropped(entry->object, entry->stored, player, "part of the same door or switch as a nearer thing");
				continue;
			}
			copy_text(entry->name, L"something to use", NAME_CAPACITY);
			copy_ascii(entry->name_source, "kind (its table name went to a nearer thing)", sizeof(entry->name_source));
			entry->kind = KIND_USABLE;
			entry->claim = NULL;
		}
		if (kept != index) {
			entries[kept] = *entry;
		}
		kept += 1;
	}
	entry_count = kept;
}

// Whether a board or vent cover still stands: a ray from 60 cm before it to 60 cm past it, along the line from the player, hits something (it, or anything round it, which counts as standing) or nothing at all (broken).
static int breakable_standing(const float* player, const float* position) {
	float dx = position[0] - player[0];
	float dy = position[1] - player[1];
	float dz = position[2] - player[2];
	float length = sqrtf(dx * dx + dy * dy + dz * dz);
	float hit[3];
	uint32_t object = 0;
	if (length < 1.0f) {
		return 1;
	}
	float step[3] = { dx / length * BREAKABLE_PROBE_CM, dy / length * BREAKABLE_PROBE_CM, dz / length * BREAKABLE_PROBE_CM };
	float from[3] = { position[0] - step[0], position[1] - step[1], position[2] - step[2] };
	float to[3] = { position[0] + step[0], position[1] + step[1], position[2] + step[2] };
	return engine_intersect(from, to, FLAGS_SOLID_WORLD_AND_OBJECTS, NULL, NULL, hit, &object);
}

static void add_breakables(const float* player, float yaw) {
	int kind = 0;
	float position[3];
	const char* name = NULL;
	int broken = 0;
	int added = 0;
	for (int index = 0; names_entry(index, &kind, position, &name) && entry_count < MAXIMUM_ENTRIES; index++) {
		if (kind != NAME_BREAKABLE) {
			continue;
		}
		float dx = position[0] - player[0];
		float dy = position[1] - player[1];
		float dz = position[2] - player[2];
		float distance = sqrtf(dx * dx + dy * dy + dz * dz);
		if (distance > SCAN_RADIUS_CM) {
			continue;
		}
		if (!breakable_standing(player, position)) {
			broken += 1;
			continue;
		}
		NavEntry* entry = &entries[entry_count];
		memset(entry, 0, sizeof(*entry));
		entry->object = BREAKABLE_ID | (uint32_t)index;
		entry->kind = KIND_BREAKABLE;
		memcpy(entry->position, position, sizeof(entry->position));
		memcpy(entry->stored, position, sizeof(entry->stored));
		entry->distance_cm = distance;
		entry->bearing = wrap_angle(atan2f(dx, dz) - yaw);
		_snwprintf(entry->name, NAME_CAPACITY, L"%hs", name);
		entry->name[NAME_CAPACITY - 1] = L'\0';
		copy_ascii(entry->name_source, "level table", sizeof(entry->name_source));
		entry_count += 1;
		added += 1;
	}
	if (scan_logging) {
		log_line("scan: breakable things from the level's table: %d standing, %d broken", added, broken);
	}
}

// Every live entry of the scanned lists within reach, nearest first. Returns how many lists could be read.
static int scan(const float* player, uint32_t player_object, float yaw) {
	uintptr_t shell = 0;
	uint32_t shell_pointer = 0;
	int lists_read = 0;
	entry_count = 0;
	if (!memory_read_u32(game_client + CLIENT_SHELL_GLOBAL, &shell_pointer) || shell_pointer == 0) {
		return 0;
	}
	shell = shell_pointer;
	for (size_t list_index = 0; list_index < sizeof(scanned_lists) / sizeof(scanned_lists[0]); list_index++) {
		uintptr_t list = shell + SHELL_SFX_LISTS + (uintptr_t)scanned_lists[list_index].list * SFX_LIST_BYTES;
		uint32_t array = 0;
		uint32_t size = 0;
		int kept = 0;
		int wrong_class = 0;
		int no_position = 0;
		int not_usable = 0;
		if (!memory_read_u32(list + SFX_LIST_ARRAY, &array) || !memory_read_u32(list + SFX_LIST_SIZE, &size)) {
			log_line("scan: list %d can't be read", scanned_lists[list_index].list);
			continue;
		}
		lists_read += 1;
		if (array == 0 || size > MAXIMUM_LIST_SIZE) {
			size = 0;
		}
		for (uint32_t index = 0; index < size && entry_count < MAXIMUM_ENTRIES; index++) {
			uintptr_t effect = pointer_at(array, index);
			uint32_t object = 0;
			char class_name[64];
			if (effect == 0 || !memory_read_u32(effect + SFX_SERVER_OBJECT, &object) || object == 0) {
				continue;
			}
			if (!rtti_class_name(effect, class_name, sizeof(class_name)) || strcmp(class_name, scanned_lists[list_index].class_name) != 0) {
				wrong_class += 1;
				continue;
			}
			NavEntry* entry = &entries[entry_count];
			entry->kind = scanned_lists[list_index].kind;
			entry->user_flags = 0;
			entry->locked = 0;
			entry->usable = 0;
			entry->claim = NULL;
			entry->claim_cm = 0.0f;
			entry->name[0] = L'\0';
			copy_ascii(entry->name_source, "kind", sizeof(entry->name_source));

			// Where the effect was made: a character's spawn point, a door's or switch's centre while closed. The name tables are matched against it.
			if (!memory_read(effect + SFX_LAST_SERVER_POSITION, entry->stored, sizeof(entry->stored))) {
				memset(entry->stored, 0, sizeof(entry->stored));
			}

			// The game gives every prop (shell casings, glow cones) an activate effect; only what has the usable flag is usable, the same test as the game's own crosshair. Doors opened by a switch or a trigger aren't usable but are still ways through, so the level's table keeps them as doors. A disabled one is locked (doors and switches are disabled while locked).
			if (entry->kind == KIND_USABLE) {
				uint8_t disabled = 0;
				int flags_known = engine_object_user_flags(object, &entry->user_flags);
				if (!flags_known && !flags_failure_logged) {
					flags_failure_logged = 1;
					log_line("scan: the engine didn't give an object's flags, so such things are kept as usable (this is logged once)");
				}
				int usable = !flags_known || (entry->user_flags & USER_FLAG_CAN_ACTIVATE);
				entry->usable = usable;

				// A door that isn't usable is still a door only if it moves and isn't something a character carries: the car door's flags are 0x21 (visible, moveable), while an attachment of Jankowski's that sat 1.3 m from a door was 0x24 (moveable, attachment) (Nov 14 log).
				int could_be_door = usable || ((entry->user_flags & USER_FLAG_MOVEABLE) && !(entry->user_flags & USER_FLAG_ATTACHMENT));
				if (!could_be_door || !name_from_table(entry, usable ? (NAME_DOOR | NAME_USABLE) : NAME_DOOR, WORLD_MODEL_MATCH_CM)) {
					if (!usable) {
						not_usable += 1;
						log_dropped(object, entry->stored, player, could_be_door ? "not usable, and no door in the level's table within 5 m" : "not usable, and doesn't move or is carried");
						continue;
					}
					copy_text(entry->name, L"something to use", NAME_CAPACITY);
				} else if (!usable) {
					entry->kind = KIND_DOOR;
				}
				memory_read_u8(effect + ACTIVATE_FX_DISABLED, &disabled);
				entry->locked = disabled != 0;
			}
			if (entry->kind == KIND_PICKUP) {
				uint32_t type = 0;
				if (engine_pickup_name(effect, entry->name, NAME_CAPACITY)) {
					copy_ascii(entry->name_source, "game", sizeof(entry->name_source));
				} else {
					memory_read_u32(effect + PICKUP_TYPE, &type);
					copy_text(entry->name, type == PICKUP_AMMO ? L"ammo" : (type == PICKUP_MOD ? L"weapon mod" : L"pickup"), NAME_CAPACITY);
				}
			}
			if (entry->kind == KIND_LADDER) {
				copy_text(entry->name, L"ladder", NAME_CAPACITY);
			}
			if (entry->kind == KIND_PERSON) {
				uint8_t is_player = 0;
				uint8_t is_dead = 0;
				uint32_t stance = 0;
				memory_read_u8(effect + CHARACTER_IS_PLAYER, &is_player);
				memory_read_u8(effect + CHARACTER_IS_DEAD, &is_dead);
				memory_read_u32(effect + CHARACTER_STANCE, &stance);
				if (is_player || object == player_object) {
					continue;
				}
				entry->kind = is_dead ? KIND_BODY : (stance == STANCE_HATE ? KIND_ENEMY : KIND_PERSON);
				name_character(entry);
			}
			if (!engine_object_position(object, entry->position)) {
				no_position += 1;
				continue;
			}
			float dx = entry->position[0] - player[0];
			float dy = entry->position[1] - player[1];
			float dz = entry->position[2] - player[2];
			entry->distance_cm = sqrtf(dx * dx + dy * dy + dz * dz);
			if (entry->distance_cm > SCAN_RADIUS_CM) {
				continue;
			}
			entry->object = object;
			entry->list = scanned_lists[list_index].list;
			entry->effect = effect;
			entry->bearing = wrap_angle(atan2f(dx, dz) - yaw);
			entry_count += 1;
			kept += 1;
		}
		if (scan_logging) {
			log_line("scan: list %d (%s) holds %u, kept %d, %d not usable, %d of another class, %d without a position", scanned_lists[list_index].list, scanned_lists[list_index].class_name, size, kept, not_usable, wrong_class, no_position);
		}
	}
	add_breakables(player, yaw);
	resolve_claims(player);
	qsort(entries, (size_t)entry_count, sizeof(NavEntry), compare_entries);
	return lists_read;
}

static int find_entry(uint32_t object) {
	for (int index = 0; index < entry_count; index++) {
		if (entries[index].object == object) {
			return index;
		}
	}
	return -1;
}

static const wchar_t* direction_words(float bearing) {
	float degrees = bearing * 180.0f / PI;
	if (degrees >= -22.5f && degrees < 22.5f) {
		return L"ahead";
	}
	if (degrees >= 22.5f && degrees < 67.5f) {
		return L"ahead right";
	}
	if (degrees >= 67.5f && degrees < 112.5f) {
		return L"right";
	}
	if (degrees >= 112.5f && degrees < 157.5f) {
		return L"behind right";
	}
	if (degrees < -22.5f && degrees >= -67.5f) {
		return L"ahead left";
	}
	if (degrees < -67.5f && degrees >= -112.5f) {
		return L"left";
	}
	if (degrees < -112.5f && degrees >= -157.5f) {
		return L"behind left";
	}
	return L"behind";
}

static double seconds_now(void) {
	static LARGE_INTEGER frequency;
	LARGE_INTEGER count;
	if (frequency.QuadPart == 0) {
		QueryPerformanceFrequency(&frequency);
	}
	QueryPerformanceCounter(&count);
	return (double)count.QuadPart / (double)frequency.QuadPart;
}

// How high a board sits over the floor under it, found once for each board with rays straight down that look past whatever isn't the level itself (the boards under it). -1 if no floor is found.
static float height_over_floor(uint32_t id, const float* position) {
	static struct {
		uint32_t id;
		float position[3];
		float height;
	} cache[16];
	static int next = 0;
	for (int index = 0; index < 16; index++) {
		if (cache[index].id == id && memcmp(cache[index].position, position, sizeof(cache[index].position)) == 0) {
			return cache[index].height;
		}
	}
	float height = -1.0f;
	uint32_t world = engine_main_world();
	float from[3] = { position[0], position[1], position[2] };
	float to[3] = { position[0], position[1] - FLOOR_SEARCH_CM, position[2] };
	for (int tries = 0; tries < 6 && from[1] > to[1] + 1.0f; tries++) {
		float hit[3];
		uint32_t object = 0;
		if (!engine_intersect(from, to, FLAGS_SOLID_WORLD_AND_OBJECTS, NULL, NULL, hit, &object)) {
			break;
		}
		if (object == 0 || object == world) {
			height = position[1] - hit[1];
			break;
		}
		from[1] = hit[1] - 25.0f;
	}
	cache[next].id = id;
	memcpy(cache[next].position, position, sizeof(cache[next].position));
	cache[next].height = height;
	next = (next + 1) % 16;
	return height;
}

static const wchar_t* height_word(const NavEntry* entry, const float* player) {
	float height = height_over_floor(entry->object, entry->position);
	if (height < 0.0f) {
		height = entry->position[1] - (player[1] - FEET_BELOW_POSITION_CM);
	}
	return height < BOARD_LOW_BELOW_CM ? L"low" : (height < BOARD_CHEST_BELOW_CM ? L"chest high" : L"head high");
}

// How far a ray's hit point may be from a board's or vent cover's place in the table and still be on it: boards are about a metre long and 20 cm tall, nailed 45 cm apart one above another.
#define BREAKABLE_HIT_ALONG_CM 100.0f
#define BREAKABLE_HIT_HEIGHT_CM 22.0f
#define DOOR_HIT_CM 130.0f
#define CHARACTER_HIT_CM 70.0f
#define SAME_PLACE_CM 25.0f
#define NAME_HIT_FRESH_MS 1000

// The entry of the last scan that a ray's hit belongs to: by its object, or a board or vent cover by where it stands (they have objects, but the game lists them nowhere). -1 for none.
static int entry_for_hit(uint32_t object, const float* point) {
	int index = find_entry(object);
	for (int other = 0; index < 0 && other < entry_count; other++) {
		if (entries[other].kind != KIND_BREAKABLE) {
			continue;
		}
		float dx = point[0] - entries[other].position[0];
		float dy = point[1] - entries[other].position[1];
		float dz = point[2] - entries[other].position[2];
		if (fabsf(dy) < BREAKABLE_HIT_HEIGHT_CM && dx * dx + dz * dz < BREAKABLE_HIT_ALONG_CM * BREAKABLE_HIT_ALONG_CM) {
			index = other;
		}
	}
	return index;
}

// What a ray hit, named from the last scan as it stands (no new scan).
static int name_hit_from_entries(uint32_t object, const float* point, wchar_t* name, size_t capacity) {
	if (object == 0 || object == engine_main_world()) {
		copy_text(name, L"wall", capacity);
		return NAV_HIT_LEVEL;
	}
	int index = entry_for_hit(object, point);
	if (index >= 0) {
		copy_text(name, entries[index].name[0] ? entries[index].name : kind_names[entries[index].kind], capacity);
		return NAV_HIT_THING;
	}

	// A door the game gave no effect of its own still stands in the level's table.
	const char* door = names_find(NAME_DOOR, point, DOOR_HIT_CM, NULL, NULL);
	if (door != NULL) {
		_snwprintf(name, capacity, L"%hs", door);
		name[capacity - 1] = L'\0';
		return NAV_HIT_THING;
	}
	copy_text(name, L"something solid", capacity);
	return NAV_HIT_OBJECT;
}

// What stands on the line from the eye toward a thing: the thing itself, or something in the way.
typedef struct Sight {
	int on_target;
	float distance_cm;
	uint32_t object;
	wchar_t blocker[NAME_CAPACITY];
} Sight;

// Looks from the eye toward an entry of the last scan. With no direction, along the straight line to it: is anything in the way? With the view's own direction, along that: is the view really on it? (An aim can pass between two boards.)
static void look(const NavEntry* entry, const float* eye, const float* direction, Sight* sight) {
	float dx = entry->position[0] - eye[0];
	float dy = entry->position[1] - eye[1];
	float dz = entry->position[2] - eye[2];
	float distance = sqrtf(dx * dx + dy * dy + dz * dz);
	float along[3] = { 0.0f, 0.0f, 1.0f };
	float length = distance + 5.0f;
	float hit[3];
	uint32_t object = 0;
	sight->on_target = 1;
	sight->distance_cm = distance;
	sight->object = 0;
	sight->blocker[0] = L'\0';
	if (direction != NULL) {
		memcpy(along, direction, sizeof(along));
		length = distance + 60.0f;
	} else if (distance < 1.0f) {
		return;
	} else {
		along[0] = dx / distance;
		along[1] = dy / distance;
		along[2] = dz / distance;
	}
	float to[3] = { eye[0] + along[0] * length, eye[1] + along[1] * length, eye[2] + along[2] * length };
	if (!walls_cast(eye, to, 0, hit, &object)) {
		// Nothing solid on the line. A board is solid, so a view that finds nothing has missed it.
		sight->on_target = !(direction != NULL && entry->kind == KIND_BREAKABLE);
		return;
	}
	float hx = hit[0] - eye[0];
	float hy = hit[1] - eye[1];
	float hz = hit[2] - eye[2];
	float hit_distance = sqrtf(hx * hx + hy * hy + hz * hz);
	float ox = hit[0] - entry->position[0];
	float oy = hit[1] - entry->position[1];
	float oz = hit[2] - entry->position[2];
	uint32_t world = engine_main_world();
	int level = object == 0 || object == world;
	int on = object != 0 && object == entry->object;
	if (!on && entry->kind == KIND_BREAKABLE) {
		on = !level && fabsf(oy) < BREAKABLE_HIT_HEIGHT_CM && ox * ox + oz * oz < BREAKABLE_HIT_ALONG_CM * BREAKABLE_HIT_ALONG_CM;
	} else if (!on && (entry->kind == KIND_ENEMY || entry->kind == KIND_PERSON || entry->kind == KIND_BODY)) {
		on = !level && ox * ox + oy * oy + oz * oz < CHARACTER_HIT_CM * CHARACTER_HIT_CM;
	} else if (!on) {
		// Anything else: the line got as far as the thing's own place (a pickup lying on the floor, a switch on a wall).
		on = hit_distance >= distance - SAME_PLACE_CM;
	}
	sight->distance_cm = hit_distance;
	sight->object = object;
	if (on) {
		return;
	}
	sight->on_target = 0;
	if (level) {
		// The level itself: a floor or a ceiling when the line runs steeply down or up, else a wall.
		float steep = hit_distance > 1.0f ? hy / hit_distance : 0.0f;
		copy_text(sight->blocker, steep < -0.5f ? L"floor" : (steep > 0.5f ? L"ceiling" : L"wall"), NAME_CAPACITY);
	} else {
		name_hit_from_entries(object, hit, sight->blocker, NAME_CAPACITY);
	}
}

// What the line of sight means for the player: what is in the way, and, once the player faces a thing to break or an enemy, whether a hit or a shot would land.
static void verdict_words(const NavEntry* entry, const Sight* sight, int faced, wchar_t* words, size_t capacity) {
	int loaded = 0;
	int reserve = 0;
	words[0] = L'\0';
	if (!sight->on_target) {
		if (sight->blocker[0]) {
			_snwprintf(words, capacity, L"%ls in the way", sight->blocker);
			words[capacity - 1] = L'\0';
		} else {
			copy_text(words, L"not in line", capacity);
		}
		return;
	}
	if (!faced || (entry->kind != KIND_ENEMY && entry->kind != KIND_BREAKABLE)) {
		return;
	}
	if (sight->distance_cm <= MELEE_REACH_CM) {
		copy_text(words, L"in reach", capacity);
	} else if (game_ammo(&loaded, &reserve) && loaded + reserve > 0) {
		copy_text(words, L"clear shot", capacity);
	} else {
		copy_text(words, L"out of reach", capacity);
	}
}

// "door, locked, 4 metres, ahead left, wall in the way, 2 of 9"
static void describe_entry(int index, const float* player, const wchar_t* verdict, int with_count, wchar_t* text, size_t capacity) {
	const NavEntry* entry = &entries[index];
	wchar_t part[64];
	int metres = (int)(entry->distance_cm / CENTIMETRES_PER_METRE + 0.5f);
	text[0] = L'\0';
	append_part(text, capacity, entry->name[0] ? entry->name : kind_names[entry->kind]);
	// A door no one opens by hand (a switch or the story opens it) says so, since F does nothing on it.
	if (entry->kind == KIND_DOOR) {
		append_part(text, capacity, L"opened elsewhere");
	} else if (entry->kind == KIND_BREAKABLE) {
		append_part(text, capacity, L"breakable");
		append_part(text, capacity, height_word(entry, player));
	} else if (entry->locked) {
		append_part(text, capacity, L"locked");
	}
	if (metres < 1) {
		append_part(text, capacity, L"under a metre");
	} else {
		_snwprintf(part, 64, metres == 1 ? L"%d metre" : L"%d metres", metres);
		part[63] = L'\0';
		append_part(text, capacity, part);
	}
	append_part(text, capacity, direction_words(entry->bearing));
	float rise = entry->position[1] - player[1];
	if (rise > ABOVE_BELOW_CM) {
		append_part(text, capacity, L"above");
	} else if (rise < -ABOVE_BELOW_CM) {
		append_part(text, capacity, L"below");
	}
	if (verdict != NULL && verdict[0]) {
		append_part(text, capacity, verdict);
	}
	if (with_count) {
		_snwprintf(part, 64, L"%d of %d", index + 1, entry_count);
		part[63] = L'\0';
		append_part(text, capacity, part);
	}
}

// An entry as the scanner's keys say it: with what is in the way, if anything is, looking from the eye.
static void describe_from_eye(int index, const float* player, int with_count, wchar_t* text, size_t capacity) {
	float eye[3];
	float yaw = 0.0f;
	float pitch = 0.0f;
	wchar_t verdict[NAME_CAPACITY + 16];
	verdict[0] = L'\0';
	if (nav_view(eye, &yaw, &pitch)) {
		Sight sight;
		look(&entries[index], eye, NULL, &sight);
		verdict_words(&entries[index], &sight, 0, verdict, NAME_CAPACITY + 16);
	}
	describe_entry(index, player, verdict, with_count, text, capacity);
}

static void log_entries(const float* player, float yaw) {
	log_line("scan: player at %.0f %.0f %.0f, facing %d degrees, %d entries", player[0], player[1], player[2], (int)(yaw * 180.0f / PI), entry_count);
	for (int index = 0; index < entry_count; index++) {
		const NavEntry* entry = &entries[index];
		log_line("  %d. %ls (%ls, name from %s), list %d, object %08X, at %.0f %.0f %.0f (stored %.0f %.0f %.0f), %.1f m, %d degrees, user flags %08X%s", index + 1, entry->name, kind_names[entry->kind], entry->name_source, entry->list, entry->object, entry->position[0], entry->position[1], entry->position[2], entry->stored[0], entry->stored[1], entry->stored[2], entry->distance_cm / CENTIMETRES_PER_METRE, (int)(entry->bearing * 180.0f / PI), entry->user_flags, entry->locked ? ", locked" : "");
	}
}

static int player_position(float* position, uint32_t* player_object) {
	*player_object = engine_client_object();
	return *player_object != 0 && engine_object_position(*player_object, position);
}

int nav_player_pose(float* position, float* yaw, uint32_t* player_object) {
	int can_turn = 0;
	return player_position(position, player_object) && read_facing(yaw, &can_turn);
}

// A scan made for the mod's own use (after a turn, when a board breaks, to name what a ray hit): the lists aren't written to the log again.
static int quiet_scan(const float* player, uint32_t player_object, float yaw) {
	scan_logging = 0;
	int lists = scan(player, player_object, yaw);
	scan_logging = 1;
	return lists;
}

// The game's own target (what the crosshair is on), checked against a fresh scan when it changes: the log can then prove distances, units, facing and which lists hold doors. The game measures from the eye to the surface hit, the scan from origin to origin, so a metre or so apart is expected.
static void check_target(void) {
	uint32_t player_manager = 0;
	uint32_t target_manager = 0;
	uint32_t target = 0;
	uint32_t player_object = 0;
	float range = 0.0f;
	float player[3];
	float target_position[3];
	float yaw = 0.0f;
	int can_turn = 0;
	if (!memory_read_u32(game_client + PLAYER_MANAGER_GLOBAL, &player_manager) || player_manager == 0 || !memory_read_u32(player_manager + PLAYER_TARGET_MANAGER, &target_manager) || target_manager == 0) {
		return;
	}
	if (!memory_read_u32(target_manager + TARGET_OBJECT, &target) || target == logged_target) {
		return;
	}
	logged_target = target;
	if (target == 0 || !player_position(player, &player_object) || !read_facing(&yaw, &can_turn) || !engine_object_position(target, target_position)) {
		return;
	}
	memory_read(target_manager + TARGET_RANGE, &range, sizeof(range));
	float dx = target_position[0] - player[0];
	float dy = target_position[1] - player[1];
	float dz = target_position[2] - player[2];
	float distance = sqrtf(dx * dx + dy * dy + dz * dz);
	int bearing = (int)(wrap_angle(atan2f(dx, dz) - yaw) * 180.0f / PI);
	uint32_t keep_selected = selected_object;
	scan(player, player_object, yaw);
	selected_object = keep_selected;
	int index = find_entry(target);
	if (index >= 0) {
		log_line("game target %08X: game range %.0f, live distance %.0f, %d degrees off facing; it's scan entry %d (%ls, list %d)", target, range, distance, bearing, index + 1, kind_names[entries[index].kind], entries[index].list);
	} else {
		log_line("game target %08X: game range %.0f, live distance %.0f, %d degrees off facing; it's in none of the scanned lists", target, range, distance, bearing);
	}
}

// Home: start turning the view onto an entry of the scan just made.
static void aim_start(int index, float yaw) {
	float pitch = 0.0f;
	read_pitch(&pitch);
	aim_object = entries[index].object;
	aim_follows = entries[index].kind == KIND_ENEMY || entries[index].kind == KIND_PERSON;
	memcpy(aim_point, entries[index].position, sizeof(aim_point));
	aiming = 1;
	aim_wrote = 0;
	aim_frames = 0;
	aim_steady_since = -1.0;
	aim_started = seconds_now();
	aim_last = aim_started;
	aimed = 0;
	levelling = 0;
	tilted = 0;
	tone_stop("a new turn starts");
	log_line("turn: toward entry %d, object %08X at %.0f %.0f %.0f, from %.1f degrees round and %.1f down", index + 1, aim_object, aim_point[0], aim_point[1], aim_point[2], yaw * 180.0f / PI, pitch * 180.0f / PI);
}

static void handle_key(int key) {
	float player[3];
	float yaw = 0.0f;
	int can_turn = 0;
	uint32_t player_object = 0;
	wchar_t text[TEXT_CAPACITY];
	if (!player_position(player, &player_object) || !read_facing(&yaw, &can_turn)) {
		speech_say("Can't tell where you are yet.", 1);
		return;
	}
	// How far the player has walked, and how long it's been, since the last scanner key. The engine's clock can't run backwards, but a time in the future would count as old all the same.
	double now = seconds_now();
	float moved = 0.0f;
	double waited = 0.0;
	int fresh = 1;
	if (key_place_known) {
		float mx = player[0] - key_place[0];
		float my = player[1] - key_place[1];
		float mz = player[2] - key_place[2];
		moved = sqrtf(mx * mx + my * my + mz * mz);
		waited = now - key_time;
		fresh = moved > FRESH_AFTER_CM || waited > FRESH_AFTER_SECONDS || waited < 0.0;
	}
	key_place_known = 1;
	memcpy(key_place, player, sizeof(key_place));
	key_time = now;
	if (scan(player, player_object, yaw) == 0) {
		speech_say("Can't read what's around you yet.", 1);
		return;
	}
	if (entry_count == 0) {
		selected_object = 0;
		speech_say("Nothing nearby.", 1);
		return;
	}
	int index = find_entry(selected_object);
	if (key != KEY_HOME && index >= 0 && fresh) {
		log_line("scan: starting again at the nearest thing (%.1f m walked and %.0f s gone since the last scanner key)", moved / CENTIMETRES_PER_METRE, waited);
		index = -1;
	}
	if (key == KEY_PAGE_DOWN) {
		index = index < 0 ? 0 : (index + 1) % entry_count;
	} else if (key == KEY_PAGE_UP) {
		index = index < 0 ? 0 : (index + entry_count - 1) % entry_count;
	} else if (index < 0) {
		keys_say("Nothing picked. |AccessNextThing| picks the nearest thing.", 1);
		return;
	}
	selected_object = entries[index].object;
	log_entries(player, yaw);
	if (key != KEY_HOME) {
		describe_from_eye(index, player, 1, text, TEXT_CAPACITY);
		log_line("scan: selected entry %d, object %08X", index + 1, selected_object);
		speech_say_wide(text, 1);
		return;
	}
	if (!can_turn || player_camera() == 0) {
		describe_from_eye(index, player, 1, text, TEXT_CAPACITY);
		log_line("turn: refused (the camera's world rotation isn't plain, or no camera)");
		speech_say("Can't turn you here.", 1);
		speech_say_wide(text, 0);
		return;
	}
	aim_start(index, yaw);
}

// Where a character is now, and whether it has died. The engine is asked only if the character is still in the game's own list this frame: a handle kept from an earlier frame may be a removed object's.
static int character_state(uint32_t object, float* position, int* dead) {
	uint32_t shell = 0;
	uint32_t array = 0;
	uint32_t size = 0;
	if (!memory_read_u32(game_client + CLIENT_SHELL_GLOBAL, &shell) || shell == 0) {
		return 0;
	}
	uintptr_t list = shell + SHELL_SFX_LISTS + (uintptr_t)CHARACTER_LIST * SFX_LIST_BYTES;
	if (!memory_read_u32(list + SFX_LIST_ARRAY, &array) || !memory_read_u32(list + SFX_LIST_SIZE, &size) || array == 0 || size > MAXIMUM_LIST_SIZE) {
		return 0;
	}
	for (uint32_t index = 0; index < size; index++) {
		uintptr_t effect = pointer_at(array, index);
		uint32_t effect_object = 0;
		if (effect != 0 && memory_read_u32(effect + SFX_SERVER_OBJECT, &effect_object) && effect_object == object) {
			uint8_t is_dead = 0;
			memory_read_u8(effect + CHARACTER_IS_DEAD, &is_dead);
			*dead = is_dead != 0;
			return engine_object_position(object, position);
		}
	}
	return 0;
}

static int character_position(uint32_t object, float* position) {
	int dead = 0;
	return character_state(object, position, &dead);
}

// The aim sound: what aimcue.h describes, fed from here. It has a state of its own, apart from `aimed`, which is dropped as soon as the view tilts a degree and a half: the very moment this sound is for. While a session is live, only the thing's own place is read again and one ray is cast along the view, a few times a second; the lists are never scanned for it. Its level is its own setting (Aim sound on the Accessibility page), not the walls' or the movement cues'.
#define TONE_LOOK_MS 50
#define TONE_START_DEGREES 15.0f
#define TONE_SHOT_SCAN_MS 1000
#define TONE_LOG_LINES 24

// A view line that passes this close to an enemy's middle is on them when nothing solid is found nearer (look() alone takes a line that finds nothing at all for a clear one).
#define TONE_CHARACTER_CM 40.0f
static AimCue tone;
static NavEntry tone_entry;
static Sight tone_sight;
static int tone_on = 0;
static int tone_looked = 0;
static DWORD tone_looked_at = 0;
static DWORD tone_started_at = 0;
static int tone_counts[AIM_SOUND_COUNT];
static int tone_lines = 0;

static void tone_log_end(const char* why) {
	log_line("aim sound: ended after %.1f s (%s): the tone %d times, beeps %d rising, %d falling, %d flat", (double)(GetTickCount() - tone_started_at) / 1000.0, why, tone_counts[AIM_SOUND_ON], tone_counts[AIM_SOUND_UP], tone_counts[AIM_SOUND_DOWN], tone_counts[AIM_SOUND_LEVEL]);
}

static void tone_stop(const char* why) {
	if (!tone.live) {
		return;
	}
	aimcue_stop(&tone);
	tone_log_end(why);
}

// Only for what a player shoots or breaks: an enemy, a board, a vent cover.
static void tone_start(const NavEntry* entry, const char* why) {
	if (settings.aim_sound <= 0 || (entry->kind != KIND_ENEMY && entry->kind != KIND_BREAKABLE)) {
		return;
	}
	tone_stop("another one starts");
	tone_entry = *entry;
	tone_on = 0;
	tone_looked = 0;
	tone_lines = 0;
	memset(tone_counts, 0, sizeof(tone_counts));
	tone_started_at = GetTickCount();
	aimcue_start(&tone, tone_started_at);
	log_line("aim sound: started on %ls (object %08X): %s", entry->name[0] ? entry->name : kind_names[entry->kind], entry->object, why);
}

// A shot: the aim sound has a reason to go on. If none is live, a shot fired with the view near the picked thing starts one, so a player who aims by hand is told as well. That needs the picked thing as it is now, so the lists are read again, at most once a second however fast the weapon fires.
static void tone_shot(void) {
	static int scanned = 0;
	static DWORD scanned_at = 0;
	float player[3];
	float yaw = 0.0f;
	float off = -1.0f;
	float miss = -1.0f;
	uint32_t player_object = 0;
	DWORD now = GetTickCount();
	if (tone.live) {
		aimcue_renew(&tone, now);
		return;
	}
	if (settings.aim_sound <= 0 || selected_object == 0 || aiming || (scanned && now - scanned_at < TONE_SHOT_SCAN_MS)) {
		return;
	}
	scanned = 1;
	scanned_at = now;
	if (!nav_player_pose(player, &yaw, &player_object) || quiet_scan(player, player_object, yaw) == 0) {
		return;
	}
	nav_picked(&off, &miss);
	int index = find_entry(selected_object);
	if (index >= 0 && off >= 0.0f && off <= TONE_START_DEGREES) {
		tone_start(&entries[index], "a shot with the view near the picked thing");
	}
}

// Once a frame while the aim sound is live: where the thing is against the view now, and the sound for that if one is due.
static void tone_step(void) {
	float eye[3];
	float yaw = 0.0f;
	float pitch = 0.0f;
	if (!tone.live) {
		return;
	}
	if (settings.aim_sound <= 0) {
		tone_stop("the aim sound was turned off");
		return;
	}
	if (selected_object != tone_entry.object) {
		tone_stop("the thing is no longer the one picked");
		return;
	}
	if (!nav_view(eye, &yaw, &pitch)) {
		tone_stop("the view can't be read");
		return;
	}
	DWORD now = GetTickCount();
	int look_now = !tone_looked || now - tone_looked_at >= TONE_LOOK_MS;

	// An enemy moves, and may die or leave: where it is now comes from the game's own list. A board stays where the level's table has it, and the scanner's own watch says when it breaks and picks the next one.
	if (look_now && tone_entry.kind == KIND_ENEMY) {
		int dead = 0;
		if (!character_state(tone_entry.object, tone_entry.position, &dead)) {
			tone_stop("the enemy is gone");
			return;
		}
		if (dead) {
			tone_stop("the enemy is dead");
			return;
		}
	}
	float dx = tone_entry.position[0] - eye[0];
	float dy = tone_entry.position[1] - eye[1];
	float dz = tone_entry.position[2] - eye[2];
	float flat = sqrtf(dx * dx + dz * dz);
	float distance = sqrtf(dx * dx + dy * dy + dz * dz);
	if (distance < 1.0f) {
		tone_stop("the thing is where the eye is");
		return;
	}
	float direction[3] = { sinf(yaw) * cosf(pitch), -sinf(pitch), cosf(yaw) * cosf(pitch) };
	float along = dx * direction[0] + dy * direction[1] + dz * direction[2];
	float across = sqrtf(fmaxf(0.0f, distance * distance - along * along));
	AimCueInput input;
	AimCueOutput output;

	// To the right of the view, and above it (the view's tilt is positive downward, so a view tilted further down than the thing has it above).
	input.side_degrees = flat > 3.0f ? wrap_angle(atan2f(dx, dz) - yaw) * 180.0f / PI : 0.0f;
	input.rise_degrees = (pitch - atan2f(-dy, flat)) * 180.0f / PI;
	input.off_degrees = atan2f(across, along) * 180.0f / PI;
	if (look_now) {
		int was_on = tone_on;
		look(&tone_entry, eye, direction, &tone_sight);
		tone_on = tone_sight.on_target && (tone_entry.kind != KIND_ENEMY || tone_sight.object == tone_entry.object || across <= TONE_CHARACTER_CM);

		// A board that has just broken leaves the view's line on nothing. That would read as the view having left it, and a beep would come at the very moment the shot did its work (the first run in the game, Dec 29, had one). The scanner's own watch says Broken a moment later; the aim sound has nothing more to tell.
		if (!tone_on && tone_entry.kind == KIND_BREAKABLE) {
			float player[3];
			uint32_t player_object = 0;
			if (player_position(player, &player_object) && !breakable_standing(player, tone_entry.position)) {
				tone_stop("the thing broke");
				return;
			}
		}
		if ((!tone_looked || tone_on != was_on) && tone_lines < TONE_LOG_LINES) {
			tone_lines += 1;
			log_line("aim sound: the view is %s: %.2f degrees from its middle, which is %.2f to the right and %.2f up; the view's line %s %ls at %.0f cm (object %08X)%s", tone_on ? "on it" : "off it", input.off_degrees, input.side_degrees, input.rise_degrees, tone_sight.on_target ? "gets to" : "stops on", tone_sight.on_target ? (tone_entry.name[0] ? tone_entry.name : kind_names[tone_entry.kind]) : (tone_sight.blocker[0] ? tone_sight.blocker : L"nothing"), tone_sight.distance_cm, tone_sight.object, tone_lines == TONE_LOG_LINES ? " (the last such line for this one)" : "");
		}
		tone_looked = 1;
		tone_looked_at = now;
	}
	input.on_target = tone_on;
	aimcue_step(&tone, &input, now, &output);
	if (output.ended != AIM_END_NONE) {
		tone_log_end(output.ended == AIM_END_AWAY ? "the view was turned well away" : "nothing more to tell");
		return;
	}
	if (output.sound == AIM_SOUND_NONE) {
		return;
	}
	tone_counts[output.sound] += 1;
	if (output.sound == AIM_SOUND_ON) {
		audio_play(CUE_AIM_ON, 0.0f, NAV_AIM_TONE_LEVEL, 1.0f);
		if (tone_counts[AIM_SOUND_ON] == 1) {
			tips_later("aim_on", "A soft tone after |AccessFaceThing| means your view is on the thing you picked. If your view leaves it, short beeps take the tone's place.");
		}
		return;
	}
	audio_play(output.sound == AIM_SOUND_UP ? CUE_AIM_UP : (output.sound == AIM_SOUND_DOWN ? CUE_AIM_DOWN : CUE_AIM_LEVEL), output.pan_degrees / 90.0f, NAV_AIM_BEEP_LEVEL, 1.0f);
	if (tone_counts[AIM_SOUND_UP] + tone_counts[AIM_SOUND_DOWN] + tone_counts[AIM_SOUND_LEVEL] == 1) {
		tips_later("aim_off", "Short beeps mean your view has left the thing you picked. A rising beep means it is above your view, a falling beep means it is below, and a flat beep means it is level with it. They come from the side it is on, and faster as your view gets closer. |AccessFaceThing| aims at it again.");
	}
}

// The turn is over: say what the view is on now. The words come from a ray along the view itself, so they're true of where a shot would go, whatever the angles say.
static void aim_finish(int settled, double seconds) {
	float player[3];
	float eye[3];
	float yaw = 0.0f;
	float pitch = 0.0f;
	uint32_t player_object = 0;
	wchar_t text[TEXT_CAPACITY];
	wchar_t verdict[NAME_CAPACITY + 16];
	Sight sight;
	if (!player_position(player, &player_object) || !nav_view(eye, &yaw, &pitch) || quiet_scan(player, player_object, yaw) == 0) {
		return;
	}
	int index = find_entry(aim_object);
	if (index < 0) {
		log_line("turn: the thing is no longer there");
		speech_say("It's gone.", 1);
		return;
	}
	float direction[3] = { sinf(yaw) * cosf(pitch), -sinf(pitch), cosf(yaw) * cosf(pitch) };
	float dx = entries[index].position[0] - eye[0];
	float dy = entries[index].position[1] - eye[1];
	float dz = entries[index].position[2] - eye[2];
	float along = dx * direction[0] + dy * direction[1] + dz * direction[2];
	float across = sqrtf(fmaxf(0.0f, dx * dx + dy * dy + dz * dz - along * along));
	float off = atan2f(across, along) * 180.0f / PI;
	if (!settled && off > AIM_FAILED_DEGREES) {
		log_line("turn: didn't take: after %.0f ms and %d frames the view is %.1f degrees round and %.1f down, %.1f degrees off the thing", seconds * 1000.0, aim_frames, yaw * 180.0f / PI, pitch * 180.0f / PI, off);
		speech_say("Couldn't turn you.", 1);
		return;
	}
	look(&entries[index], eye, direction, &sight);
	verdict_words(&entries[index], &sight, 1, verdict, NAME_CAPACITY + 16);
	describe_entry(index, player, verdict, 0, text, TEXT_CAPACITY);
	log_line("turn: done in %.0f ms and %d frames%s: the view is %.1f degrees round and %.1f down from the eye at %.0f %.0f %.0f, %.2f degrees (%.0f cm) off the thing's middle; its line %s %ls at %.0f cm (object %08X)", seconds * 1000.0, aim_frames, settled ? "" : " (not steady yet)", yaw * 180.0f / PI, pitch * 180.0f / PI, eye[0], eye[1], eye[2], off, across, sight.on_target ? "is on it:" : "stops on", sight.on_target ? (entries[index].name[0] ? entries[index].name : kind_names[entries[index].kind]) : (sight.blocker[0] ? sight.blocker : L"nothing"), sight.distance_cm, sight.object);
	speech_say_wide(text, 1);
	aimed = 1;
	aimed_yaw = yaw;
	aimed_pitch = pitch;
	memcpy(aimed_position, player, sizeof(aimed_position));
	tilted = 0;
	if (sight.on_target) {
		tone_start(&entries[index], "a turn ended on it");
	}
}

// One frame of an aim: solve it from where the eye is now, and move the view part of the way.
static void aim_step(void) {
	float eye[3];
	float yaw = 0.0f;
	float pitch = 0.0f;
	int can_turn = 0;
	uintptr_t camera = player_camera();
	if (camera == 0 || !memory_read(camera + CAMERA_POSITION, eye, sizeof(eye)) || !read_facing(&yaw, &can_turn) || !can_turn || !read_pitch(&pitch)) {
		aiming = 0;
		log_line("turn: stopped (the camera can't be turned here any more)");
		return;
	}
	float taken_over = AIM_TAKEN_OVER_DEGREES * PI / 180.0f;

	// With the game's kick back, a shot fired during the turn moves the view too; that isn't the player taking over, and the turn goes on from where the kick left the view.
	int kicked = !settings.steady_aim && shot_known && GetTickCount() - shot_at <= AIM_KICK_AFTER_SHOT_MS;
	if (aim_wrote && !kicked && (fabsf(wrap_angle(yaw - aim_written_yaw)) > taken_over || fabsf(pitch - aim_written_pitch) > taken_over)) {
		aiming = 0;
		log_line("turn: the player turned the view, so the turn stopped at %.1f degrees round and %.1f down, and the tilt is eased back to level from there", yaw * 180.0f / PI, pitch * 180.0f / PI);

		// Whatever tilt the turn had got to is eased back to level, as after a finished aim.
		levelling = 1;
		level_written_pitch = pitch;
		level_last = seconds_now();
		tilted = 0;
		return;
	}
	double now = seconds_now();
	if (aim_follows && !character_position(aim_object, aim_point)) {
		aiming = 0;
		aim_finish(0, now - aim_started);
		return;
	}
	float dx = aim_point[0] - eye[0];
	float dy = aim_point[1] - eye[1];
	float dz = aim_point[2] - eye[2];
	float flat = sqrtf(dx * dx + dz * dz);

	// Right over or under the eye there is no way round to turn to; only the tilt is set.
	float target_yaw = flat > 3.0f ? atan2f(dx, dz) : yaw;
	float target_pitch = atan2f(-dy, flat);
	if (target_pitch > MAXIMUM_PITCH) {
		target_pitch = MAXIMUM_PITCH;
	} else if (target_pitch < -MAXIMUM_PITCH) {
		target_pitch = -MAXIMUM_PITCH;
	}
	float yaw_left = wrap_angle(target_yaw - yaw);
	float pitch_left = target_pitch - pitch;
	float left = sqrtf(yaw_left * yaw_left + pitch_left * pitch_left) * 180.0f / PI;
	float elapsed = (float)(now - aim_last);
	elapsed = elapsed < 0.002f ? 0.002f : (elapsed > 0.05f ? 0.05f : elapsed);
	aim_last = now;
	float share = 1.0f;
	if (left <= AIM_THERE_DEGREES) {
		if (aim_steady_since < 0.0) {
			aim_steady_since = now;
		}
	} else {
		aim_steady_since = -1.0;
		float ramp = fminf(1.0f, ((float)(now - aim_started) + elapsed) / AIM_EASE_IN_SECONDS);
		float fastest = AIM_DEGREES_PER_SECOND * ramp * elapsed;
		float eased = left * fminf(1.0f, AIM_EASE_OUT_PER_SECOND * elapsed);
		float step = fminf(fastest, fmaxf(eased, AIM_SLOWEST_DEGREES_PER_SECOND * elapsed));
		share = step >= left ? 1.0f : step / left;
	}
	float new_yaw = wrap_angle(yaw + yaw_left * share);
	float new_pitch = pitch + pitch_left * share;
	if (!write_view(camera, new_yaw, new_pitch)) {
		aiming = 0;
		log_line("turn: couldn't write the camera's rotation");
		speech_say("Can't turn you here.", 1);
		return;
	}
	aim_wrote = 1;
	aim_written_yaw = new_yaw;
	aim_written_pitch = new_pitch;
	aim_frames += 1;
	int steady = aim_steady_since >= 0.0 && now - aim_steady_since >= AIM_STEADY_SECONDS;
	if (steady || now - aim_started > AIM_LONGEST_SECONDS) {
		aiming = 0;
		aim_finish(steady, now - aim_started);
	}
}

// After an aim: once the player walks or turns away, ease the tilt the aim left back to level.
static void level_step(void) {
	float player[3];
	float eye[3];
	float yaw = 0.0f;
	float pitch = 0.0f;
	uint32_t player_object = 0;
	uintptr_t camera = player_camera();
	if (!aimed && !levelling) {
		return;
	}
	if (camera == 0 || !nav_view(eye, &yaw, &pitch) || !player_position(player, &player_object)) {
		aimed = 0;
		levelling = 0;
		return;
	}
	double now = seconds_now();
	DWORD now_ms = GetTickCount();
	float own = LEVEL_OWN_DEGREES * PI / 180.0f;

	// Has the view's tilt left where the aim, or the levelling, put it, and whose doing was that? With steady aim on, the answer is what it always was: the player's own, at once. With the game's kick back, a shot's kick is taken for where the view was left, and a tilt with no shot known yet waits a moment for one (aimcue.h).
	int away = fabsf(pitch - (levelling ? level_written_pitch : aimed_pitch)) > own;
	if (!away) {
		tilted = 0;
	} else if (!tilted) {
		tilted = 1;
		tilted_since = now_ms;
	}
	int whose = aimcue_tilt(away, away ? now_ms - tilted_since : 0, shot_known, now_ms - shot_at, !settings.steady_aim);
	if (whose == AIM_TILT_WAIT) {
		return;
	}
	if (whose == AIM_TILT_KICK) {
		tilted = 0;
		if (levelling) {
			level_written_pitch = pitch;
		} else {
			aimed_yaw = yaw;
			aimed_pitch = pitch;
		}
	}
	if (!levelling) {
		if (whose == AIM_TILT_OWN) {
			aimed = 0;
			tilted = 0;
			return;
		}
		float dx = player[0] - aimed_position[0];
		float dz = player[2] - aimed_position[2];
		if (dx * dx + dz * dz < LEVEL_AFTER_CM * LEVEL_AFTER_CM && fabsf(wrap_angle(yaw - aimed_yaw)) < LEVEL_AFTER_DEGREES * PI / 180.0f) {
			return;
		}
		aimed = 0;
		if (fabsf(pitch) < 0.5f * PI / 180.0f) {
			return;
		}
		levelling = 1;
		level_written_pitch = pitch;
		level_last = now;
		log_line("turn: the player moved on from the aim, so the view is levelled from %.1f degrees down", pitch * 180.0f / PI);

		// The mod itself is turning the view off the thing now, so the aim sound has nothing more to say about it.
		tone_stop("the player moved on, and the view is levelled");
	} else if (whose == AIM_TILT_OWN) {
		levelling = 0;
		tilted = 0;
		log_line("turn: the player tilted the view, so the levelling stopped at %.1f degrees down", pitch * 180.0f / PI);
		return;
	}
	float elapsed = (float)(now - level_last);
	elapsed = elapsed < 0.002f ? 0.002f : (elapsed > 0.05f ? 0.05f : elapsed);
	level_last = now;
	float left = fabsf(pitch) * 180.0f / PI;
	float step = fminf(LEVEL_DEGREES_PER_SECOND * elapsed, fmaxf(left * fminf(1.0f, 10.0f * elapsed), AIM_SLOWEST_DEGREES_PER_SECOND * elapsed));
	float new_pitch = step >= left ? 0.0f : pitch - copysignf(step * PI / 180.0f, pitch);
	if (!write_view(camera, yaw, new_pitch)) {
		levelling = 0;
		return;
	}
	level_written_pitch = new_pitch;
	if (new_pitch == 0.0f) {
		levelling = 0;
		log_line("turn: the view is level again");
	}
}

// Every shot goes in the log with what the view was on as it left and how far that was from the picked thing: the first time somebody shot at things, ten shots were lost and the log couldn't say why.
static void watch_shots(void) {
	static int last_loaded = -1;
	int loaded = -1;
	int reserve = -1;
	if (!game_ammo(&loaded, &reserve)) {
		last_loaded = -1;
		return;
	}
	int fired = last_loaded >= 0 && loaded < last_loaded && last_loaded - loaded <= 3;
	int before = last_loaded;
	last_loaded = loaded;
	if (!fired) {
		return;
	}
	shot_known = 1;
	shot_at = GetTickCount();
	float eye[3];
	float yaw = 0.0f;
	float pitch = 0.0f;
	if (!nav_view(eye, &yaw, &pitch)) {
		log_line("shot: ammo %d to %d", before, loaded);
		return;
	}
	float direction[3] = { sinf(yaw) * cosf(pitch), -sinf(pitch), cosf(yaw) * cosf(pitch) };
	float to[3] = { eye[0] + direction[0] * SCAN_RADIUS_CM, eye[1] + direction[1] * SCAN_RADIUS_CM, eye[2] + direction[2] * SCAN_RADIUS_CM };
	float hit[3];
	uint32_t object = 0;
	wchar_t name[NAME_CAPACITY] = L"nothing";
	float distance = -1.0f;
	if (walls_cast(eye, to, 0, hit, &object)) {
		float hx = hit[0] - eye[0];
		float hy = hit[1] - eye[1];
		float hz = hit[2] - eye[2];
		distance = sqrtf(hx * hx + hy * hy + hz * hz);
		name_hit_from_entries(object, hit, name, NAME_CAPACITY);
	}
	float off = -1.0f;
	float miss = -1.0f;
	float recoil = -1.0f;
	char pick[96] = "nothing is picked";
	uint32_t picked = nav_picked(&off, &miss);
	if (picked != 0 && off >= 0.0f) {
		_snprintf(pick, sizeof(pick), "the picked thing %08X is %.2f degrees (%.0f cm) off that line", picked, off, miss);
	} else if (picked != 0) {
		_snprintf(pick, sizeof(pick), "the picked thing %08X isn't in the last scan", picked);
	}
	pick[sizeof(pick) - 1] = '\0';
	recoil_value(&recoil);
	log_line("shot: ammo %d to %d; the view is %.1f degrees round and %.1f down, on %ls at %.0f cm (object %08X); %s; the game's recoil value is %.2f; steady aim is %s, and the aim sound %s", before, loaded, yaw * 180.0f / PI, pitch * 180.0f / PI, name, distance, object, pick, recoil, settings.steady_aim ? "on" : "off", tone.live ? (tone_on ? "has the view on its thing" : "has the view off its thing") : "isn't sounding");
	tone_shot();
}

// The picked board is watched: when it breaks, the mod says so and picks the next board of the same stack, so the player needn't find it in the list again.
static void watch_pick(void) {
	static DWORD last = 0;
	DWORD now = GetTickCount();
	int kind = 0;
	float position[3];
	float player[3];
	float yaw = 0.0f;
	int can_turn = 0;
	uint32_t player_object = 0;
	const char* name = NULL;
	wchar_t text[TEXT_CAPACITY];
	wchar_t described[TEXT_CAPACITY];
	if ((selected_object & 0xF0000000u) != BREAKABLE_ID || now - last < PICK_WATCH_MS) {
		return;
	}
	last = now;
	if (!names_entry((int)(selected_object & 0x0FFFFFFFu), &kind, position, &name) || kind != NAME_BREAKABLE) {
		return;
	}
	if (!player_position(player, &player_object) || !read_facing(&yaw, &can_turn) || breakable_standing(player, position)) {
		return;
	}
	uint32_t broken = selected_object;
	selected_object = 0;
	if (aiming && aim_object == broken) {
		aiming = 0;
	}
	copy_text(text, L"Broken.", TEXT_CAPACITY);
	int next = -1;
	if (quiet_scan(player, player_object, yaw) != 0) {
		float nearest = SAME_STACK_CM;
		for (int index = 0; index < entry_count; index++) {
			if (entries[index].kind != KIND_BREAKABLE) {
				continue;
			}
			float dx = entries[index].position[0] - position[0];
			float dy = entries[index].position[1] - position[1];
			float dz = entries[index].position[2] - position[2];
			float gap = sqrtf(dx * dx + dy * dy + dz * dz);
			if (gap < nearest) {
				nearest = gap;
				next = index;
			}
		}
	}
	if (next >= 0) {
		selected_object = entries[next].object;
		describe_from_eye(next, player, 0, described, TEXT_CAPACITY);
		_snwprintf(text, TEXT_CAPACITY, L"Broken. Next: %ls", described);
		text[TEXT_CAPACITY - 1] = L'\0';
		log_line("scan: the picked thing %08X broke; the next of its stack, %08X, is picked", broken, selected_object);
	} else {
		log_line("scan: the picked thing %08X broke; nothing else of its stack stands", broken);
	}
	speech_say_wide(text, 1);
}

int nav_key(int key) {
	if (key != KEY_PAGE_DOWN && key != KEY_PAGE_UP && key != KEY_HOME) {
		return 0;
	}

	// One step for each press. A held key's repeats never get here: the keyboard path (game.c) passes a key on once per press, and bound actions and the test channel are one call per press already.
	InterlockedExchange(&pending_key, key);
	return 1;
}

void nav_tick(int free_to_move) {
	float yaw = 0.0f;
	int can_turn = 0;
	LONG key = InterlockedExchange(&pending_key, 0);
	if (!free_to_move) {
		aiming = 0;
		aimed = 0;
		levelling = 0;
		tilted = 0;
		tone_stop("play isn't free");
		return;
	}

	// Facing, logged as the player turns, so a test shows which way the yaw grows.
	DWORD now = GetTickCount();
	if (NAV_PROOF_LOGS && read_facing(&yaw, &can_turn) && now - logged_yaw_at > 300 && (logged_yaw > 100.0f || fabsf(wrap_angle(yaw - logged_yaw)) > 15.0f * PI / 180.0f)) {
		logged_yaw = yaw;
		logged_yaw_at = now;
		log_line("facing %d degrees", (int)(yaw * 180.0f / PI));
	}
	if (NAV_PROOF_LOGS) {
		check_target();
	}
	watch_shots();
	watch_pick();
	if (aiming) {
		aim_step();
	} else {
		level_step();
	}
	if (key != 0) {
		handle_key((int)key);
		if (aiming) {
			aim_step();
		}
	}
	tone_step();
}

int nav_view(float* eye, float* yaw, float* pitch) {
	int can_turn = 0;
	uintptr_t camera = player_camera();
	return camera != 0 && memory_read(camera + CAMERA_POSITION, eye, 12) && read_facing(yaw, &can_turn) && read_pitch(pitch);
}

int nav_set_view(float yaw, float pitch) {
	uintptr_t camera = player_camera();
	aiming = 0;
	aimed = 0;
	levelling = 0;
	return camera != 0 && write_view(camera, wrap_angle(yaw), pitch);
}

int nav_name_hit(uint32_t object, const float* point, wchar_t* name, size_t capacity) {
	static uint32_t cached_object = 0;
	static DWORD cached_at = 0;
	static int cached_kind = 0;
	static wchar_t cached_name[NAME_CAPACITY];
	float player[3];
	float yaw = 0.0f;
	uint32_t player_object = 0;
	DWORD now = GetTickCount();
	if (object == 0 || object == engine_main_world()) {
		copy_text(name, L"wall", capacity);
		return NAV_HIT_LEVEL;
	}
	if (object == cached_object && now - cached_at < NAME_HIT_FRESH_MS) {
		copy_text(name, cached_name, capacity);
		return cached_kind;
	}
	if (nav_player_pose(player, &yaw, &player_object)) {
		quiet_scan(player, player_object, yaw);
	}
	int kind = name_hit_from_entries(object, point, name, capacity);
	cached_object = object;
	cached_at = now;
	cached_kind = kind;
	copy_text(cached_name, name, NAME_CAPACITY);
	return kind;
}

int nav_describe_hit(uint32_t object, const float* point, wchar_t* text, size_t capacity) {
	float player[3];
	float yaw = 0.0f;
	uint32_t player_object = 0;
	if (object == 0 || object == engine_main_world() || !nav_player_pose(player, &yaw, &player_object)) {
		return nav_name_hit(object, point, text, capacity);
	}
	quiet_scan(player, player_object, yaw);
	int index = entry_for_hit(object, point);
	if (index < 0) {
		return name_hit_from_entries(object, point, text, capacity);
	}
	const NavEntry* entry = &entries[index];
	text[0] = L'\0';
	append_part(text, capacity, entry->name[0] ? entry->name : kind_names[entry->kind]);
	if (entry->kind == KIND_BREAKABLE) {
		append_part(text, capacity, height_word(entry, player));
	} else if (entry->locked) {
		append_part(text, capacity, L"locked");
	}
	return NAV_HIT_THING;
}

uint32_t nav_picked(float* off_degrees, float* miss_cm) {
	float eye[3];
	float yaw = 0.0f;
	float pitch = 0.0f;
	*off_degrees = -1.0f;
	*miss_cm = -1.0f;
	int index = find_entry(selected_object);
	if (selected_object == 0 || index < 0 || !nav_view(eye, &yaw, &pitch)) {
		return selected_object;
	}
	float direction[3] = { sinf(yaw) * cosf(pitch), -sinf(pitch), cosf(yaw) * cosf(pitch) };
	float dx = entries[index].position[0] - eye[0];
	float dy = entries[index].position[1] - eye[1];
	float dz = entries[index].position[2] - eye[2];
	float along = dx * direction[0] + dy * direction[1] + dz * direction[2];
	float across = sqrtf(fmaxf(0.0f, dx * dx + dy * dy + dz * dz - along * along));
	*off_degrees = atan2f(across, along) * 180.0f / PI;
	*miss_cm = across;
	return selected_object;
}

void nav_install(uintptr_t game_client_base) {
	game_client = game_client_base;
	engine_install(game_client_base);
}
