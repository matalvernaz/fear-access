// game.c reads the game during play: Escape's game menu and the mission screen (M), popups, the text the game puts on screen (tutorial hints, chapter titles, new objectives), its messages (saving, checkpoints, a raised maximum), the name of what's in front of the player that can be used, the pickup prompt, and health, armour and ammo on the apostrophe key. Story scenes are noticed and logged, and keep the use and pickup prompts quiet.
//
// Two vtable entries are swapped: CHUDMgr::Update, which runs once a frame during play (story scenes and in-game menus included), and CInterfaceMgr::OnKeyDown, which sees every key the game window gets. Everything else is read from memory once a frame through memory.c, so a bad pointer only fails a read.
// Where each value lives was found in patch 1.08's GameClient.dll and checked against its code by tools/gen_build_header.py. This first version also logs what each reader sees, so one test shows which of them hold up.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <wchar.h>

#include "audio.h"
#include "build_108.h"
#include "controls.h"
#include "dev.h"
#include "recoil.h"
#include "scenes.h"
#include "engine.h"
#include "game.h"
#include "gui.h"
#include "help.h"
#include "hidden.h"
#include "log.h"
#include "memory.h"
#include "menus.h"
#include "names.h"
#include "nav.h"
#include "speech.h"
#include "tips.h"
#include "walls.h"

#define GAME_STATE_PLAYING 1
#define GAME_STATE_MENU 5
#define GAME_STATE_SCREEN 6
#define STATUS_KEY 0xDE
#define TARGET_SETTLE_MS 150
#define MAXIMUM_ORDERS 8
#define MAXIMUM_LINES 16
#define MAXIMUM_SHOWN_LINES 32
#define MAXIMUM_HUD_ITEMS 128
#define MAXIMUM_HOOKED_MENUS 8

typedef void (__attribute__((thiscall)) *HUDUpdateFunction)(void* hud);
typedef _Bool (__attribute__((thiscall)) *KeyDownFunction)(void* interface_manager, int key, int repeat);
typedef void (__attribute__((thiscall)) *KeyUpFunction)(void* shell, int key);
typedef void (__attribute__((thiscall)) *ExitWorldFunction)(void* shell);
typedef void (__attribute__((thiscall)) *MenuRenderFunction)(void* menu);

static uintptr_t game_client = 0;
static HUDUpdateFunction original_hud_update = NULL;
static KeyDownFunction original_key_down = NULL;
static KeyUpFunction original_key_up = NULL;
static ExitWorldFunction original_exit_world = NULL;

// Each in-game menu class's vtable and its own Render.
typedef struct HookedMenu {
	uintptr_t vtable;
	MenuRenderFunction original_render;
} HookedMenu;

static HookedMenu hooked_menus[MAXIMUM_HOOKED_MENUS];
static volatile LONG hooked_menu_count = 0;

// The two in-game menu managers (Escape's game menu and M's mission screen are the user menus), the menu each had open, and what was last said for it.
typedef struct MenuWatch {
	uint32_t offset;
	uintptr_t menu;
	wchar_t item[TEXT_CAPACITY];
} MenuWatch;

static MenuWatch menu_watches[2] = { { INTERFACE_USER_MENUS, 0, { 0 } }, { INTERFACE_SYSTEM_MENUS, 0, { 0 } } };

static int story_mode = -1;
static int may_move = -1;
static int carried = -1;
static int animated = -1;
static Scenes scenes = { -1, -1, 0 };
static int key_up_hooked = 0;

// The on-screen text lines showing last frame: which text object, and a hash of its text.
typedef struct ShownLine {
	uintptr_t line;
	uint32_t hash;
} ShownLine;

static ShownLine shown_lines[MAXIMUM_SHOWN_LINES];
static int shown_line_count = 0;
static int messages_ready = 0;
static uintptr_t last_message = 0;
static uint32_t last_message_count = 0;
static wchar_t target_candidate[TARGET_TEXT_LENGTH + 1];
static DWORD target_since = 0;
static wchar_t target_spoken[TARGET_TEXT_LENGTH + 1];
static uintptr_t swap_item = 0;
static uintptr_t ammo_item = 0;
static wchar_t swap_text[TEXT_CAPACITY];
static int health_seen = -1;
static int armour_seen = -1;

static uintptr_t player_manager(void) {
	uint32_t player = 0;
	if (!memory_read_u32(game_client + PLAYER_MANAGER_GLOBAL, &player)) {
		return 0;
	}
	return player;
}

// A HUD item has no global of its own, so it's found among the HUD manager's items by its vtable, and kept while that still matches.
static uintptr_t hud_item(uintptr_t* cached, uint32_t vtable_offset) {
	uint32_t vtable = 0;
	uint32_t first = 0;
	uint32_t count = 0;
	if (*cached != 0 && memory_read_u32(*cached, &vtable) && vtable == game_client + vtable_offset) {
		return *cached;
	}
	*cached = 0;
	uintptr_t manager = menus_interface_manager();
	if (manager == 0 || !read_pointer_array(manager + INTERFACE_HUD, HUD_ITEMS_FIRST, HUD_ITEMS_LAST, &first, &count)) {
		return 0;
	}
	for (uint32_t index = 0; index < count && index < MAXIMUM_HUD_ITEMS; index++) {
		uintptr_t item = pointer_at(first, index);
		if (item != 0 && memory_read_u32(item, &vtable) && vtable == game_client + vtable_offset) {
			*cached = item;
			return item;
		}
	}
	return 0;
}

static void menu_name(uintptr_t menu, wchar_t* name, size_t capacity) {
	char class_name[64];
	if (!rtti_class_name(menu, class_name, sizeof(class_name))) {
		copy_text(name, L"Menu", capacity);
	} else if (strcmp(class_name, "CMenuSystem") == 0) {
		copy_text(name, L"Game menu", capacity);
	} else if (strcmp(class_name, "CMenuMission") == 0) {
		copy_text(name, L"Mission status", capacity);
	} else {
		const char* short_name = strncmp(class_name, "CMenu", 5) == 0 ? class_name + 5 : class_name;
		_snwprintf(name, capacity, L"%hs", short_name);
		name[capacity - 1] = L'\0';
	}
}

// Escape's game menu and the mission screen: the menu's name and fixed text when it opens, then the selected item whenever it changes.
static void poll_menus(uintptr_t manager, int popup_closed) {
	for (int index = 0; index < 2; index++) {
		MenuWatch* watch = &menu_watches[index];
		uintptr_t menus = manager + watch->offset;
		uint8_t open = 0;
		uint32_t current = 0;
		if (!memory_read_u8(menus + MENU_MANAGER_OPEN, &open) || !memory_read_u32(menus + MENU_MANAGER_CURRENT, &current)) {
			continue;
		}
		if (!open || current == 0) {
			if (watch->menu != 0) {
				log_line("menu closed");
				watch->menu = 0;
			}
			continue;
		}

		// A popup over the menu has the keys, and speaks for itself.
		if (menus_popup_visible()) {
			continue;
		}
		wchar_t item[TEXT_CAPACITY];
		item[0] = L'\0';
		describe_control(current, item, TEXT_CAPACITY, 0);
		if (current != watch->menu) {
			wchar_t name[64];
			wchar_t content[LONG_TEXT_CAPACITY];
			watch->menu = current;
			menu_name(current, name, 64);
			window_text(current, content, LONG_TEXT_CAPACITY);
			log_line("menu opened: %ls", name);
			speech_say_wide(name, 1);
			if (content[0]) {
				speech_say_wide(content, 0);
			}
			if (item[0]) {
				speech_say_wide(item, 0);
			}
			copy_text(watch->item, item, TEXT_CAPACITY);
			continue;
		}
		if (popup_closed) {
			watch->item[0] = L'\0';
		}
		if (item[0] && wcscmp(item, watch->item) != 0) {
			speech_say_wide(item, 1);
		}
		copy_text(watch->item, item, TEXT_CAPACITY);
	}
}

// The level being played (g_pMissionMgr's current world name), logged when it changes: the names of things will come from each level's own file.
static char level_name[128];

static void poll_level(void) {
	uint32_t mission = 0;
	char name[128];
	if (!memory_read_u32(game_client + MISSION_MANAGER_GLOBAL, &mission) || mission == 0 || memory_read_string(mission + MISSION_WORLD_NAME, name, sizeof(name)) < 0) {
		return;
	}
	if (strcmp(name, level_name) != 0) {
		memcpy(level_name, name, sizeof(level_name));
		log_line("level: %s", name[0] ? name : "(none)");
		names_level(name);
	}
}

// Whether the game carries the player along: the physics model of the move manager's vehicle manager is a "player lure" (the generator shows the way there). If any step of the way can't be read, the player is taken as on foot.
static int read_carried(uintptr_t player) {
	uint32_t move = 0;
	uint32_t vehicle = 0;
	uint32_t model = 0;
	if (!memory_read_u32(player + PLAYER_MOVE_MANAGER, &move) || move == 0 || !memory_read_u32(move + MOVE_VEHICLE_MANAGER, &vehicle) || vehicle == 0 || !memory_read_u32(vehicle + VEHICLE_PHYSICS_MODEL, &model)) {
		return 0;
	}
	return model == PHYSICS_MODEL_LURE;
}

// Whether the level is playing an animation on the player's own body (its "animate" message to the player: getting out of the car, sitting in the helicopter): the body manager's m_bPlayingSpecial. The manager is made the first time the game asks for it, so its construction flag is looked at first.
static int read_animated(void) {
	uint8_t guard = 0;
	uint8_t playing = 0;
	if (!memory_read_u8(game_client + BODY_MANAGER_GUARD, &guard) || !(guard & 1) || !memory_read_u8(game_client + BODY_MANAGER_INSTANCE + BODY_PLAYING_SPECIAL, &playing)) {
		return 0;
	}
	return playing != 0;
}

int game_carried(void) {
	if (carried == -1 && animated == -1) {
		return -1;
	}
	return (carried == 1 ? 1 : 0) | (animated == 1 ? 2 : 0);
}

// Story mode, whether the game lets the player move at all (it clears that flag to take the controls: a cinematic camera, the server, a stun), and whether the game moves the player along (a ride, or an animation on the player's body). All go to scenes.c, which decides when the player is told that the game has the controls and that they're back; every change of the last three goes in the log, since how they behave through the game has only been watched at the first level's start.
static void poll_story(uintptr_t player) {
	static int movement_lines = 0;
	static int carried_lines = 0;
	uint8_t on = 0;
	uint8_t allowed = 1;
	if (!memory_read_u8(player + PLAYER_STORY_MODE, &on)) {
		return;
	}
	if ((int)on != story_mode) {
		if (story_mode == -1) {
			log_line(on ? "a story scene is playing" : "play started");
		} else {
			log_line(on ? "story scene started" : "story scene ended");
		}
		story_mode = on;
	}

	// If the flag can't be read, the player is taken as free to move: the story flag alone then decides, as before.
	if (!memory_read_u8(player + PLAYER_MAY_MOVE, &allowed)) {
		allowed = 1;
	}
	if ((int)(allowed != 0) != may_move) {
		if (may_move != -1 && movement_lines < 60) {
			movement_lines += 1;
			log_line("%s%s", allowed ? "the game lets the player move again" : "the game has switched the player's input off", movement_lines == 60 ? " (the last such line this session)" : "");
		}
		may_move = allowed != 0;
	}
	int riding = read_carried(player);
	if (riding != carried) {
		if ((carried != -1 || riding) && carried_lines < 60) {
			carried_lines += 1;
			log_line("%s%s", riding ? "the game carries the player along (a ride)" : "the game no longer carries the player along", carried_lines == 60 ? " (the last such line this session)" : "");
		}
		carried = riding;
	}
	int playing = read_animated();
	if (playing != animated) {
		if ((animated != -1 || playing) && carried_lines < 60) {
			carried_lines += 1;
			log_line("%s%s", playing ? "the level plays an animation on the player's body" : "the animation on the player's body is over", carried_lines == 60 ? " (the last such line this session)" : "");
		}
		animated = playing;
	}
	int line = scenes_step(&scenes, on != 0, allowed != 0, riding || playing, GetTickCount());
	if (line != SCENE_LINE_NONE) {
		log_line("scenes: story mode %d, the player may move %d, on a ride %d, in an animation %d, so the player is told", (int)on, (int)(allowed != 0), riding, playing);

		// Queued, never cutting in: the game's own text for the scene may be being read.
		speech_say(scenes_text(line), 0);
		if (line == SCENE_LINE_STORY) {
			// Said now, queued behind the line itself. A tip held for the next free moment, as the others are, comes after the scene it explains: the first run in the game (Dec 29) said it once the opening scenes were over.
			tips_show("story_sequence", "In a story sequence the game plays a scene, and your keys may do nothing until it ends. Escape opens the menu, and when the scene can be skipped, Skip story sequence is there.");
		}
	}
}

static uint32_t text_hash(const wchar_t* text) {
	uint32_t hash = 2166136261u;
	for (; *text; text++) {
		hash = (hash ^ (uint32_t)*text) * 16777619u;
	}
	return hash;
}

// Text sequences on screen (tutorial hints, chapter titles, a new objective, the opening credits). Their lines appear and fade one at a time, so each line is said once when it appears, and nothing when it goes.
static void poll_credits(void) {
	uint8_t guard = 0;
	uint32_t first = 0;
	uint32_t count = 0;
	ShownLine showing[MAXIMUM_SHOWN_LINES];
	int showing_count = 0;
	if (!memory_read_u8(game_client + CREDITS_GUARD, &guard) || !(guard & 1)) {
		return;
	}
	if (read_pointer_array(game_client + CREDITS_INSTANCE, CREDITS_ACTIVE_FIRST, CREDITS_ACTIVE_LAST, &first, &count)) {
		for (uint32_t index = 0; index < count && index < MAXIMUM_ORDERS; index++) {
			uintptr_t order = pointer_at(first, index);
			uint8_t playing = 0;
			uint32_t lines = 0;
			uint32_t lines_first = 0;
			if (order == 0 || !memory_read_u8(order + CREDIT_ORDER_PLAYING, &playing) || !playing) {
				continue;
			}
			if (!memory_read_u32(order + CREDIT_ORDER_LINE_COUNT, &lines) || !memory_read_u32(order + CREDIT_ORDER_LINES_FIRST, &lines_first) || lines_first == 0) {
				continue;
			}
			for (uint32_t line_index = 0; line_index < lines && line_index < MAXIMUM_LINES && showing_count < MAXIMUM_SHOWN_LINES; line_index++) {
				uintptr_t line = pointer_at(lines_first, line_index);
				wchar_t part[TEXT_CAPACITY];
				if (line == 0 || read_gui_string(line, part, TEXT_CAPACITY) <= 0 || is_blank(part)) {
					continue;
				}
				uint32_t hash = text_hash(part);
				int already_showing = 0;
				for (int shown = 0; shown < shown_line_count; shown++) {
					if (shown_lines[shown].line == line && shown_lines[shown].hash == hash) {
						already_showing = 1;
						break;
					}
				}
				showing[showing_count].line = line;
				showing[showing_count].hash = hash;
				showing_count += 1;
				if (!already_showing) {
					log_line("on-screen text");
					speech_say_wide(part, 0);
				}
			}
		}
	}
	memcpy(shown_lines, showing, sizeof(ShownLine) * (size_t)showing_count);
	shown_line_count = showing_count;
}

// The game's messages (saving, checkpoints, a raised maximum): the newest in its history, said once. What was there before the first look is old news.
static void poll_messages(void) {
	uint32_t queue = 0;
	uint32_t first = 0;
	uint32_t count = 0;
	uintptr_t newest = 0;
	if (!memory_read_u32(game_client + GAME_MESSAGES_GLOBAL, &queue) || queue == 0) {
		return;
	}
	if (read_pointer_array(queue, MESSAGES_HISTORY_FIRST, MESSAGES_HISTORY_LAST, &first, &count)) {
		newest = pointer_at(first, count - 1);
	} else {
		count = 0;
	}
	if (!messages_ready) {
		messages_ready = 1;
		last_message = newest;
		last_message_count = count;
		return;
	}
	if (newest == last_message && count == last_message_count) {
		return;
	}
	last_message = newest;
	last_message_count = count;
	wchar_t text[TEXT_CAPACITY];
	if (newest != 0 && memory_read_wstring(newest, text, TEXT_CAPACITY) > 0 && !is_blank(text)) {
		log_line("game message");
		speech_say_wide(text, 0);
	}
}

// What's in front of the player that can be used: the target's name, once it has held still for a moment.
static void poll_target(uintptr_t player) {
	uint32_t target_manager = 0;
	wchar_t text[TARGET_TEXT_LENGTH + 1];
	if (!memory_read_u32(player + PLAYER_TARGET_MANAGER, &target_manager) || target_manager == 0) {
		return;
	}
	if (!memory_read(target_manager + TARGET_TEXT, text, TARGET_TEXT_LENGTH * sizeof(wchar_t))) {
		return;
	}
	text[TARGET_TEXT_LENGTH] = L'\0';
	DWORD now = GetTickCount();
	if (wcscmp(text, target_candidate) != 0) {
		copy_text(target_candidate, text, TARGET_TEXT_LENGTH + 1);
		target_since = now;
		return;
	}
	if (now - target_since < TARGET_SETTLE_MS || wcscmp(text, target_spoken) == 0) {
		return;
	}
	copy_text(target_spoken, text, TARGET_TEXT_LENGTH + 1);
	if (text[0] && !is_blank(text)) {
		uint8_t can_use = 0;
		uint8_t type = 0;
		float range = 0.0f;
		memory_read_u8(target_manager + TARGET_CAN_ACTIVATE, &can_use);
		memory_read_u8(target_manager + TARGET_ACTIVATION_TYPE, &type);
		memory_read(target_manager + TARGET_RANGE, &range, sizeof(range));
		log_line("target: can use %d, type %d, %d cm away", can_use, type, (int)range);
		speech_say_wide(text, 0);
	}
}

// The pickup prompt (picking up or swapping a weapon or item), with the game's own key in it.
static void poll_pickup(void) {
	uintptr_t item = hud_item(&swap_item, HUD_SWAP_VTABLE);
	uint8_t draw = 0;
	wchar_t text[TEXT_CAPACITY];
	text[0] = L'\0';
	if (item == 0 || !memory_read_u8(item + HUD_ITEM_DRAW, &draw)) {
		return;
	}
	if (draw) {
		read_gui_string(item + HUD_ITEM_TEXT, text, TEXT_CAPACITY);
	}
	if (wcscmp(text, swap_text) != 0) {
		copy_text(swap_text, text, TEXT_CAPACITY);
		if (text[0] && !is_blank(text)) {
			log_line("pickup prompt");
			speech_say_wide(text, 0);
		}
	}
}

// Health and armour are only logged for now, to check the numbers before anything is said about them unasked.
static void poll_stats(void) {
	uint32_t stats = 0;
	uint32_t health = 0;
	uint32_t armour = 0;
	if (!memory_read_u32(game_client + PLAYER_STATS_GLOBAL, &stats) || stats == 0) {
		return;
	}
	if (!memory_read_u32(stats + STATS_HEALTH, &health) || !memory_read_u32(stats + STATS_ARMOR, &armour)) {
		return;
	}
	if ((int)health != health_seen || (int)armour != armour_seen) {
		log_line("health %u, armour %u", health, armour);
		health_seen = (int)health;
		armour_seen = (int)armour;
	}
}

static void speak_status(void) {
	uint32_t stats = 0;
	uint32_t health = 0;
	uint32_t armour = 0;
	uint32_t maximum_health = 0;
	wchar_t text[TEXT_CAPACITY];
	wchar_t part[TEXT_CAPACITY];
	text[0] = L'\0';
	if (memory_read_u32(game_client + PLAYER_STATS_GLOBAL, &stats) && stats != 0 && memory_read_u32(stats + STATS_HEALTH, &health) && memory_read_u32(stats + STATS_ARMOR, &armour) && memory_read_u32(stats + STATS_MAX_HEALTH, &maximum_health)) {
		_snwprintf(part, TEXT_CAPACITY, L"Health %u of %u", health, maximum_health);
		part[TEXT_CAPACITY - 1] = L'\0';
		append_part(text, TEXT_CAPACITY, part);
		_snwprintf(part, TEXT_CAPACITY, L"armour %u", armour);
		part[TEXT_CAPACITY - 1] = L'\0';
		append_part(text, TEXT_CAPACITY, part);
	}

	// The ammo as the HUD prints it, while it's showing (not when unarmed).
	uintptr_t item = hud_item(&ammo_item, HUD_AMMO_VTABLE);
	uint8_t draw = 0;
	if (item != 0 && memory_read_u8(item + HUD_ITEM_DRAW, &draw) && draw && read_gui_string(item + HUD_ITEM_TEXT, part, TEXT_CAPACITY) > 0 && !is_blank(part)) {
		// The HUD prints "18/82": what's loaded, then what's left besides.
		wchar_t ammo[TEXT_CAPACITY];
		unsigned int loaded = 0;
		unsigned int reserve = 0;
		if (swscanf(part, L"%u/%u", &loaded, &reserve) == 2) {
			_snwprintf(ammo, TEXT_CAPACITY, L"ammo %u, reserve %u", loaded, reserve);
		} else {
			_snwprintf(ammo, TEXT_CAPACITY, L"ammo %ls", part);
		}
		ammo[TEXT_CAPACITY - 1] = L'\0';
		append_part(text, TEXT_CAPACITY, ammo);
	}
	if (!text[0]) {
		copy_text(text, L"No status to read yet", TEXT_CAPACITY);
	}
	speech_say_wide(text, 1);
}

// The ammo as the HUD prints it ("18/82": what's loaded, then what's left besides), while it's showing.
int game_ammo(int* loaded, int* reserve) {
	uintptr_t item = hud_item(&ammo_item, HUD_AMMO_VTABLE);
	uint8_t draw = 0;
	wchar_t text[TEXT_CAPACITY];
	unsigned int in_weapon = 0;
	unsigned int besides = 0;
	if (item == 0 || !memory_read_u8(item + HUD_ITEM_DRAW, &draw) || !draw || read_gui_string(item + HUD_ITEM_TEXT, text, TEXT_CAPACITY) <= 0 || swscanf(text, L"%u/%u", &in_weapon, &besides) != 2) {
		return 0;
	}
	*loaded = (int)in_weapon;
	*reserve = (int)besides;
	return 1;
}

static int menu_open(void) {
	return menu_watches[0].menu != 0 || menu_watches[1].menu != 0;
}

// Whether the game's window is the one in front: when it isn't, the mod's sounds stop and its keys aren't read. Each change is logged, since everything during play waits on it.
static int game_in_front(void) {
	static int was_in_front = -1;
	DWORD process = 0;

	// A hidden test run's window is on a desktop of its own. It has that desktop's focus, but Windows names no window as the one in front there (GetForegroundWindow gave none, tried on Dec 29), so it counts as in front.
	if (hidden_run()) {
		if (was_in_front != 1) {
			was_in_front = 1;
			log_line("focus: this is a hidden test run, so the game counts as in front");
		}
		return 1;
	}
	HWND window = GetForegroundWindow();
	if (window != NULL) {
		GetWindowThreadProcessId(window, &process);
	}
	int in_front = window != NULL && process == GetCurrentProcessId();
	if (in_front != was_in_front) {
		was_in_front = in_front;
		log_line(in_front ? "focus: the game is in front" : "focus: another window is in front, so the mod's sounds and prompts wait");
	}
	return in_front;
}

// The mod's own keys act once for each press. Windows sends a held key again and again as new key-downs (after a wait the player sets, a quarter second to a second, so no timer can tell a held key's first repeat from a quick second press), so each key is remembered as down until its release is seen: through the release hook, or, if that never comes (the game lost the keyboard mid-press), by asking Windows each frame whether the key is still down.
#define KEY_UP 0
#define KEY_DOWN 1
#define KEY_DOWN_REPEAT_LOGGED 2
static volatile LONG key_state[256];

static int mod_key(int key) {
	for (int action = 0; action < CONTROL_ACTION_COUNT; action++) {
		if (controls_fixed_key(action) == key) {
			return 1;
		}
	}
	return 0;
}

static void keys_tick(int in_front) {
	for (int key = 0; key < 256; key++) {
		if (key_state[key] != KEY_UP && (!in_front || !hidden_key_down_now(key))) {
			key_state[key] = KEY_UP;
		}
	}
}

static void game_tick(void) {
	static int welcomed = 0;
	hidden_frame();
	uintptr_t manager = menus_interface_manager();
	uintptr_t player = player_manager();
	if (manager == 0) {
		return;
	}
	int popup_closed = menus_poll_popups();
	poll_menus(manager, popup_closed);
	help_tick(!menu_open() && !menus_popup_visible());
	poll_credits();
	poll_messages();
	poll_stats();
	poll_level();
	if (player == 0) {
		return;
	}
	poll_story(player);

	// The prompts, the scanner and the wall sounds stay quiet during story scenes, while a menu or popup is up, while the help has the game paused, and while another window is in front.
	int free_to_move = story_mode != 1 && !menu_open() && !menus_popup_visible() && !help_is_open() && game_in_front();

	// While the game moves the player along (a ride, an animation), the wall sounds and the tips wait as well: the rays would tell of the inside of the car (a hiss 30 cm away on both sides and a hum ahead, by the first new game's log), and after six seconds of that the car was taken for the player's own body and looked past for the rest of the level.
	int on_foot = free_to_move && carried != 1 && animated != 1;

	keys_tick(game_in_front());

	// The mod's actions pressed through the game's own bindings (Options > Controls), acting as their fixed keys would.
	int pressed = controls_poll(!menu_open() && !menus_popup_visible() && !help_is_open() && game_in_front());
	for (int action = 0; action < CONTROL_ACTION_COUNT; action++) {
		if (!(pressed & (1 << action))) {
			continue;
		}
		if (action == CONTROL_STATUS) {
			speak_status();
		} else if (story_mode != 1 && !nav_key(controls_fixed_key(action))) {
			walls_key(controls_fixed_key(action));
		}
	}
	recoil_tick(free_to_move);
	nav_tick(free_to_move);
	walls_tick(on_foot);
	audio_tick();
	dev_tick(free_to_move);
	if (free_to_move && !welcomed) {
		welcomed = 1;
		// Said at the first free moment of play each time the game is started, not once ever: the game itself never says how to walk, turn or shoot in its first level, so the help is where a player learns to play, and one who comes back after weeks has to hear its key again.
		tips_each_launch("help_key", "F1 opens the accessibility help, with every key and sound. It pauses the game.");
	}
	tips_tick(on_foot);
	if (!free_to_move) {
		return;
	}
	poll_target(player);
	poll_pickup();
}

// While an in-game menu is up, the game is in its menu state, where the HUD doesn't update. The menu's own Render runs once a frame instead, so the menus and their popups are read from there.
static void menu_tick(void) {
	static int seen = 0;
	uintptr_t manager = menus_interface_manager();
	if (!seen) {
		seen = 1;
		log_line("play: an in-game menu renders");
	}
	hidden_frame();
	dev_frame();
	if (manager == 0) {
		return;
	}

	// The help can't be open under a menu (its keys never reach the game), but if it were, the menu has paused the game itself and will unpause it.
	help_cancel(0);

	// The game has paused its sounds under the menu, and its Options can restart its sound system, so the mod's constant sounds stop here rather than wait, paused, for a handle that may not last. The walls start them again in play.
	audio_stop_loops();
	int popup_closed = menus_poll_popups();
	poll_menus(manager, popup_closed);
}

static void __attribute__((thiscall)) hook_menu_render(void* menu) {
	uint32_t vtable = 0;
	MenuRenderFunction original = NULL;
	if (memory_read_u32((uintptr_t)menu, &vtable)) {
		LONG count = hooked_menu_count;
		for (LONG index = 0; index < count; index++) {
			if (hooked_menus[index].vtable == vtable) {
				original = hooked_menus[index].original_render;
				break;
			}
		}
	}
	if (original == NULL) {
		log_line("Render reached the plugin for an unknown menu; this should never happen, so please report it");
		return;
	}
	original(menu);
	menu_tick();
}

static void __attribute__((thiscall)) hook_hud_update(void* hud) {
	static int seen = 0;
	original_hud_update(hud);
	if (!seen) {
		seen = 1;
		log_line("play: the HUD update runs");
	}
	game_tick();
}

static _Bool __attribute__((thiscall)) hook_key_down(void* interface_manager, int key, int repeat) {
	static int seen = 0;
	if (!seen) {
		seen = 1;
		log_line("play: keys arrive (first was %d)", key);
	}
	hidden_note_key(key, 1);
	LONG held = key >= 0 && key < 256 ? InterlockedExchange(&key_state[key], KEY_DOWN) : KEY_UP;
	if (held != KEY_UP) {
		key_state[key] = held;
	}
	tips_key();
	int state = menus_game_state();
	int popup = menus_popup_visible();
	int in_play = state == GAME_STATE_PLAYING && !popup && !menu_open();

	// The help menu has every key while it's open, before the game sees any: the game is paused under it, as under its own popups. A held F1 or Escape the help already took stays the help's until it's let go.
	if (in_play && help_held(key)) {
		return 1;
	}
	if (help_is_open()) {
		if (in_play) {
			help_menu_key(key);
			return 1;
		}
		help_cancel(state == GAME_STATE_PLAYING);
	}
	// In multiplayer, pausing wouldn't stop the match (and F1 votes there), so the help menu stays shut.
	int multiplayer = key == VK_F1 && engine_multiplayer();
	if (in_play && key == VK_F1 && key_up_hooked && !multiplayer) {
		help_open_in_play();
		return 1;
	}
	_Bool handled = original_key_down(interface_manager, key, repeat);

	// F1 in a menu or popup says the keys that work there, after the game has had the key.
	if (key == VK_F1) {
		if (state == GAME_STATE_SCREEN || state == GAME_STATE_MENU || popup) {
			help_screen_keys(popup);
		} else if (in_play && !multiplayer) {
			speech_say("The help menu couldn't start. Please send fear_access.log from the game's scripts folder.", 1);
		}
		return handled;
	}
	// A fixed key acts only while its action has no binding of its own in the game's Controls; once it has one, the binding does (above, in game_tick).
	if (in_play && controls_fixed_key_allowed(key)) {
		if (held != KEY_UP) {
			// A held key's repeat. The first of each hold goes in the log with the engine's own repeat value, to show whether that value could have told it from a press.
			if (held == KEY_DOWN && mod_key(key)) {
				key_state[key] = KEY_DOWN_REPEAT_LOGGED;
				log_line("key: %d is held, so its repeats do nothing (the engine's repeat value is %d)", key, repeat);
			}
		} else if (key == STATUS_KEY) {
			speak_status();
		} else if (story_mode != 1 && !nav_key(key)) {
			walls_key(key);
		}
	}
	return handled;
}

// One of the mod's own keys, pressed some other way than the keyboard (the test channel, dev.c): acts as the key would in free play.
void game_mod_key(int key) {
	if (key == STATUS_KEY) {
		speak_status();
	} else if (story_mode != 1 && !nav_key(key)) {
		walls_key(key);
	}
}

// While the help is open the game hears no key releases either: F5's quick save and F9's quick load act on release, in the client shell before the interface manager. In play nothing else listens for releases. The release of the F1 or Escape that closed the help is held back too.
static void __attribute__((thiscall)) hook_key_up(void* shell, int key) {
	hidden_note_key(key, 0);
	if (key >= 0 && key < 256) {
		key_state[key] = KEY_UP;
	}
	if (help_key_released(key) || help_is_open()) {
		return;
	}
	original_key_up(shell, key);
}

// The level is ending: the game is about to stop every sound (CGameClientShell::OnExitWorld), so the mod's go first, while their handles are still the engine's.
static void __attribute__((thiscall)) hook_exit_world(void* shell) {
	audio_world_exit();

	// Whatever the next level or load starts with is looked at afresh: a scene it opens with is said, play simply starting isn't.
	scenes_reset(&scenes);
	original_exit_world(shell);
}

static int swap_slot(uintptr_t vtable, const char* class_name, int slot, void* replacement, void** original) {
	char actual_class[64];
	uint32_t function = 0;
	DWORD old_protection = 0;
	uintptr_t address = vtable + (uintptr_t)slot * 4;
	if (!rtti_vtable_class_name(vtable, actual_class, sizeof(actual_class)) || strcmp(actual_class, class_name) != 0) {
		log_line("play: %s's vtable isn't where patch 1.08 keeps it", class_name);
		return 0;
	}
	if (!memory_read_u32(address, &function) || function == 0) {
		return 0;
	}
	*original = (void*)(uintptr_t)function;
	MemoryBarrier();
	if (!VirtualProtect((void*)address, 4, PAGE_READWRITE, &old_protection)) {
		log_line("play: couldn't hook %s (error %lu)", class_name, GetLastError());
		return 0;
	}
	*(void**)address = replacement;
	VirtualProtect((void*)address, 4, old_protection, &old_protection);
	return 1;
}

// Each in-game menu class's Render. The game's own function is recorded and published before the slot is swapped, so a menu drawn straight away always finds it.
static void hook_menus(uintptr_t game_client_base) {
	int table_length = (int)(sizeof(menu_vtables_108) / sizeof(menu_vtables_108[0]));
	for (int index = 0; index < table_length && hooked_menu_count < MAXIMUM_HOOKED_MENUS; index++) {
		uintptr_t vtable = game_client_base + menu_vtables_108[index].vtable_offset;
		uintptr_t address = vtable + MENU_SLOT_RENDER * 4;
		char actual_class[64];
		uint32_t original = 0;
		DWORD old_protection = 0;
		if (!rtti_vtable_class_name(vtable, actual_class, sizeof(actual_class)) || strcmp(actual_class, menu_vtables_108[index].class_name) != 0 || !memory_read_u32(address, &original) || original == 0) {
			log_line("play: skipped %s: its vtable isn't where patch 1.08 keeps it", menu_vtables_108[index].class_name);
			continue;
		}
		hooked_menus[hooked_menu_count].vtable = vtable;
		hooked_menus[hooked_menu_count].original_render = (MenuRenderFunction)(uintptr_t)original;
		MemoryBarrier();
		InterlockedIncrement(&hooked_menu_count);
		if (!VirtualProtect((void*)address, 4, PAGE_READWRITE, &old_protection)) {
			log_line("play: couldn't hook %s's Render (error %lu)", menu_vtables_108[index].class_name, GetLastError());
			continue;
		}
		*(void**)address = (void*)hook_menu_render;
		VirtualProtect((void*)address, 4, old_protection, &old_protection);
	}
	log_line("play: hooked %ld of %d in-game menu classes", hooked_menu_count, table_length);
}

int game_install(uintptr_t game_client_base, const wchar_t* plugin_folder) {
	game_client = game_client_base;
	int hooked = 0;

	// A hidden test run puts its own keyboard in place of the real devices at the first frame after this (hidden.c).
	hidden_game_code(game_client_base);
	hooked += swap_slot(game_client_base + HUD_MANAGER_VTABLE, "CHUDMgr", HUD_SLOT_UPDATE, (void*)hook_hud_update, (void**)&original_hud_update);
	hooked += swap_slot(game_client_base + INTERFACE_MANAGER_VTABLE, "CInterfaceMgr", INTERFACE_SLOT_KEY_DOWN, (void*)hook_key_down, (void**)&original_key_down);
	log_line("play: %d of 2 hooks in", hooked);

	// The help menu opens only if the game's key releases can be held back too.
	key_up_hooked = swap_slot(game_client_base + CLIENT_SHELL_VTABLE, "CGameClientShell", SHELL_SLOT_KEY_UP, (void*)hook_key_up, (void**)&original_key_up);
	log_line("play: key release hook %s", key_up_hooked ? "in" : "missing, so the help menu is off");
	hook_menus(game_client_base);
	audio_install(game_client_base);
	if (!swap_slot(game_client_base + CLIENT_SHELL_VTABLE, "CGameClientShell", SHELL_SLOT_EXIT_WORLD, (void*)hook_exit_world, (void**)&original_exit_world)) {
		log_line("play: the level-exit hook is missing, so the wall sounds can outlive a level by a moment");
	}
	nav_install(game_client_base);
	walls_install(game_client_base);
	tips_install(plugin_folder);
	names_install(plugin_folder);
	recoil_install(game_client_base);
	dev_install(plugin_folder);
	return hooked;
}
