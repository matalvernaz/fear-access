// menus.c reads the game's menus aloud: the screen's name when it opens, the selected item (with its current value for settings) whenever a key changes it, the heading of the group the selection is in (like the current profile, or "Quick save" on the load screen), popup message boxes, and the briefing shown once a level has loaded.
//
// It works by swapping four entries in each menu screen class's vtable: OnFocus (a screen opens or closes), HandleKeyDown (every menu key except Escape), Escape, and UpdateInterfaceSFX (once a frame while the screen is up, which is where popups are noticed, since keys go straight to them and never reach the screen). Each replacement calls the game's own function first, then reads what changed. No game code is changed, and every read of game memory is checked (memory.c).
// Where each value lives was found in patch 1.08's GameClient.dll and checked against its code by tools/gen_build_header.py.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include "audio.h"
#include "controls.h"
#include "dev.h"
#include "hidden.h"
#include "options.h"
#include "build_108.h"
#include "gui.h"
#include "log.h"
#include "memory.h"
#include "menus.h"
#include "speech.h"

#define MAXIMUM_HOOKED_SCREENS 64
#define MAXIMUM_BOX_CONTROLS 16
#define MAXIMUM_BOX_LABELS 4
#define GAME_STATE_SCREEN 6

typedef _Bool (__attribute__((thiscall)) *HandleKeyDownFunction)(void* screen, int key, int repeat);
typedef void (__attribute__((thiscall)) *OnFocusFunction)(void* screen, _Bool focus);
typedef void (__attribute__((thiscall)) *EscapeFunction)(void* screen);
typedef _Bool (__attribute__((thiscall)) *UpdateFunction)(void* screen);

typedef struct HookedScreen {
	uintptr_t vtable;
	const char* class_name;
	HandleKeyDownFunction original_handle_key_down;
	OnFocusFunction original_on_focus;
	EscapeFunction original_escape;
	UpdateFunction original_update;
} HookedScreen;

static HookedScreen hooked_screens[MAXIMUM_HOOKED_SCREENS];
static volatile LONG hooked_screen_count = 0;
static uintptr_t game_client = 0;
static uintptr_t focused_screen = 0;

// Goes up every time a screen opens, so closing a popup can tell whether a new screen has already been announced.
static unsigned int focus_generation = 0;

// What was said last on the current screen, so a key that changes nothing says nothing.
static wchar_t last_spoken[TEXT_CAPACITY];
static wchar_t last_label[TEXT_CAPACITY];
static uintptr_t last_capture = 0;

// The popup message box. Its controls are the same objects for every popup; only their text and visibility change.
static int box_checked = 0;
static int box_was_visible = 0;
static unsigned int box_focus_generation = 0;
static uintptr_t box_labels[MAXIMUM_BOX_LABELS];
static int box_label_count = 0;
static uintptr_t box_edit = 0;
static uint32_t box_selection = 0;
static wchar_t box_message[TEXT_CAPACITY];
static wchar_t box_edit_text[TEXT_CAPACITY];

// Screens without a title of their own, named for the player.
static const struct {
	const char* class_name;
	const wchar_t* name;
} screen_names[] = {
	{ "CScreenMain", L"Main menu" },
	{ "CScreenPreload", L"Loading" },
};

static HookedScreen* find_hooked_screen(void* screen) {
	uint32_t vtable = 0;
	if (!memory_read_u32((uintptr_t)screen, &vtable)) {
		return NULL;
	}
	LONG count = hooked_screen_count;
	for (LONG index = 0; index < count; index++) {
		if (hooked_screens[index].vtable == vtable) {
			return &hooked_screens[index];
		}
	}
	return NULL;
}

// What has the keys on a screen: a control that has captured them (like the profile list, a window shown over the screen), or else the screen's own selection. Fills in the selected item and the heading of its group.
static int describe_screen(uintptr_t screen, wchar_t* item, wchar_t* label, size_t capacity, uintptr_t* capture_out) {
	uint32_t capture = 0;
	uint32_t first = 0;
	uint32_t count = 0;
	item[0] = L'\0';
	label[0] = L'\0';
	if (!memory_read_u32(screen + SCREEN_CAPTURE, &capture)) {
		capture = 0;
	}
	*capture_out = capture;
	if (capture != 0 && rtti_is(capture, "CLTGUIWindow")) {
		uint32_t current = 0;
		if (!read_pointer_array(capture, WINDOW_CONTROLS_FIRST, WINDOW_CONTROLS_LAST, &first, &count) || !memory_read_u32(capture + WINDOW_CURRENT_INDEX, &current) || current >= count) {
			return 0;
		}
		group_label(first, current, label, capacity);
		uintptr_t control = pointer_at(first, current);
		return control != 0 && describe_control(control, item, capacity, 1);
	}
	if (capture != 0) {
		return describe_control(capture, item, capacity, 0);
	}
	uint16_t selection = 0;
	if (!read_pointer_array(screen, SCREEN_CONTROLS_FIRST, SCREEN_CONTROLS_LAST, &first, &count) || !memory_read_u16(screen + SCREEN_SELECTION, &selection) || selection >= count) {
		return 0;
	}
	group_label(first, selection, label, capacity);
	uintptr_t control = pointer_at(first, selection);
	return control != 0 && describe_control(control, item, capacity, 0);
}

// Says what changed on the screen since it was last read: a new group's heading, then the selected item.
static void speak_screen_state(uintptr_t screen, int interrupt) {
	wchar_t item[TEXT_CAPACITY];
	wchar_t label[TEXT_CAPACITY];
	uintptr_t capture = 0;
	int described = describe_screen(screen, item, label, TEXT_CAPACITY, &capture);

	// A window that has just taken the keys (or let them go) starts a new group, so its heading is said even if it matches the last one.
	if (capture != last_capture) {
		last_capture = capture;
		last_label[0] = L'\0';
	}
	if (label[0] && wcscmp(label, last_label) != 0) {
		speech_say_wide(label, interrupt);
		interrupt = 0;
		last_spoken[0] = L'\0';
	}
	copy_text(last_label, label, TEXT_CAPACITY);
	if (described && wcscmp(item, last_spoken) != 0) {
		copy_text(last_spoken, item, TEXT_CAPACITY);
		speech_say_wide(item, interrupt);
	}
}

// All-capital titles ("PLAYER PROFILE") read better on a braille display in title case ("Player Profile"). Short words after the first stay as they are, since they're often abbreviations like CPU.
static void sentence_case(wchar_t* text) {
	int upper = 0;
	for (const wchar_t* character = text; *character; character++) {
		if (iswlower(*character)) {
			return;
		}
		if (iswupper(*character)) {
			upper += 1;
		}
	}
	if (upper < 2) {
		return;
	}
	int first_word = 1;
	wchar_t* word = text;
	while (*word) {
		while (*word && !iswalpha(*word)) {
			word++;
		}
		wchar_t* end = word;
		while (*end && iswalpha(*end)) {
			end++;
		}
		if (end > word && (first_word || end - word > 3)) {
			for (wchar_t* character = word + 1; character < end; character++) {
				*character = (wchar_t)towlower(*character);
			}
		}
		if (end > word) {
			first_word = 0;
		}
		word = end;
	}
}

// The screen's own title, or else a name for it: one from the table, or one made from its class (CScreenPerformanceCPU becomes "Performance CPU").
static void screen_name(uintptr_t screen, const char* class_name, wchar_t* name, size_t capacity) {
	if (read_gui_string(screen + SCREEN_TITLE_STRING, name, capacity) > 0 && !is_blank(name)) {
		sentence_case(name);
		return;
	}
	for (size_t index = 0; index < sizeof(screen_names) / sizeof(screen_names[0]); index++) {
		if (strcmp(class_name, screen_names[index].class_name) == 0) {
			copy_text(name, screen_names[index].name, capacity);
			return;
		}
	}
	const char* short_name = class_name;
	if (strncmp(short_name, "CScreen", 7) == 0) {
		short_name += 7;
	}
	size_t used = 0;
	for (const char* character = short_name; *character && used + 2 < capacity; character++) {
		if (character != short_name && *character >= 'A' && *character <= 'Z' && !(character[-1] >= 'A' && character[-1] <= 'Z')) {
			name[used] = L' ';
			used += 1;
		}
		name[used] = (wchar_t)*character;
		used += 1;
	}
	name[used] = L'\0';
}

// The screen after a level loads: the mission's name, the level's, the briefing, a tip, and "press any key". Any key starts the level.
static void speak_postload(uintptr_t screen) {
	static const uint32_t parts[] = { POSTLOAD_MISSION_TEXT, POSTLOAD_LEVEL_TEXT, POSTLOAD_BRIEFING_TEXT, POSTLOAD_HELP_TEXT, POSTLOAD_CONTINUE_TEXT };
	int interrupt = 1;
	for (size_t index = 0; index < sizeof(parts) / sizeof(parts[0]); index++) {
		wchar_t text[LONG_TEXT_CAPACITY];
		if (read_text(screen + parts[index], text, LONG_TEXT_CAPACITY) > 0 && !is_blank(text)) {
			speech_say_wide(text, interrupt);
			interrupt = 0;
		}
	}
	if (interrupt) {
		speech_say("Loaded.", 1);
	}
}

uintptr_t menus_interface_manager(void) {
	uint32_t manager = 0;
	uint32_t vtable = 0;
	if (game_client == 0) {
		return 0;
	}
	if (!memory_read_u32(game_client + INTERFACE_MANAGER_GLOBAL, &manager) || manager == 0) {
		return 0;
	}
	if (!memory_read_u32(manager, &vtable) || vtable != game_client + INTERFACE_MANAGER_VTABLE) {
		return 0;
	}
	return manager;
}

int menus_game_state(void) {
	uintptr_t manager = menus_interface_manager();
	uint32_t state = 0;
	if (manager == 0 || !memory_read_u32(manager + INTERFACE_GAME_STATE, &state)) {
		return -1;
	}
	return (int)state;
}

// The interface manager's message box, once it's been checked to be one.
static uintptr_t message_box_address(void) {
	if (box_checked < 0) {
		return 0;
	}
	uintptr_t manager = menus_interface_manager();
	if (manager == 0) {
		return 0;
	}
	uintptr_t box = manager + INTERFACE_MESSAGE_BOX;
	if (box_checked == 0) {
		char box_class[64];
		char window_class[64];
		if (rtti_class_name(box, box_class, sizeof(box_class)) && strcmp(box_class, "CMessageBox") == 0 && rtti_class_name(box + MESSAGE_BOX_WINDOW, window_class, sizeof(window_class)) && strcmp(window_class, "CLTGUIWindow") == 0) {
			box_checked = 1;
			log_line("popups: found the message box at %p", (void*)box);
		} else {
			box_checked = -1;
			log_line("popups won't be read: the message box isn't where patch 1.08 keeps it");
			return 0;
		}
	}
	return box;
}

int menus_popup_visible(void) {
	uintptr_t box = message_box_address();
	uint8_t visible = 0;
	return box != 0 && memory_read_u8(box + MESSAGE_BOX_VISIBLE, &visible) && visible;
}

// Finds which of the popup's controls show its message and which is its edit field (hidden unless the popup asks for text).
static void scan_box(uintptr_t window) {
	uint32_t first = 0;
	uint32_t count = 0;
	box_label_count = 0;
	box_edit = 0;
	if (!read_pointer_array(window, WINDOW_CONTROLS_FIRST, WINDOW_CONTROLS_LAST, &first, &count)) {
		return;
	}
	for (uint32_t index = 0; index < count && index < MAXIMUM_BOX_CONTROLS; index++) {
		uintptr_t control = pointer_at(first, index);
		if (control == 0 || control_flag(control, CONTROL_VISIBLE) != 1) {
			continue;
		}
		if (rtti_is(control, "CLTGUIEditCtrl")) {
			if (box_edit == 0) {
				box_edit = control;
			}
		} else if (box_label_count < MAXIMUM_BOX_LABELS && is_static_label(control)) {
			box_labels[box_label_count] = control;
			box_label_count += 1;
		}
	}
}

static void read_box_message(wchar_t* text, size_t capacity) {
	text[0] = L'\0';
	for (int index = 0; index < box_label_count; index++) {
		wchar_t part[TEXT_CAPACITY];
		if (read_text(box_labels[index], part, TEXT_CAPACITY) > 0 && !is_blank(part)) {
			append_part(text, capacity, part);
		}
	}
}

static void read_edit_text(uintptr_t edit, wchar_t* text, size_t capacity) {
	if (memory_read_wstring(edit + EDIT_TEXT, text, capacity) < 0) {
		text[0] = L'\0';
	}
}

// The popup's selected control: its index, the control, and what it says.
static int describe_box_selection(uintptr_t window, uint32_t* index, uintptr_t* control, wchar_t* text, size_t capacity) {
	uint32_t first = 0;
	uint32_t count = 0;
	text[0] = L'\0';
	*control = 0;
	if (!read_pointer_array(window, WINDOW_CONTROLS_FIRST, WINDOW_CONTROLS_LAST, &first, &count) || !memory_read_u32(window + WINDOW_CURRENT_INDEX, index) || *index >= count) {
		return 0;
	}
	*control = pointer_at(first, *index);
	return *control != 0 && describe_control(*control, text, capacity, 1);
}

// A popup that has just opened: its message, its edit field if it has one, then the selected button.
static void announce_box(uintptr_t window) {
	wchar_t selection[TEXT_CAPACITY];
	uintptr_t selected = 0;
	int interrupt = 1;
	scan_box(window);
	read_box_message(box_message, TEXT_CAPACITY);
	box_edit_text[0] = L'\0';
	box_selection = 0xFFFFFFFFu;
	log_line("popup opened");
	if (box_message[0]) {
		speech_say_wide(box_message, interrupt);
		interrupt = 0;
	}
	if (box_edit != 0) {
		wchar_t field[TEXT_CAPACITY];
		field[0] = L'\0';
		read_edit_text(box_edit, box_edit_text, TEXT_CAPACITY);
		describe_edit(box_edit, field, TEXT_CAPACITY);
		speech_say_wide(field, interrupt);
		interrupt = 0;
	}
	if (describe_box_selection(window, &box_selection, &selected, selection, TEXT_CAPACITY) && selected != box_edit) {
		speech_say_wide(selection, interrupt);
	}
}

// Typing echo, like a screen reader's: the letters typed, the letters deleted, or the whole field when it changed some other way.
static void speak_edit_change(const wchar_t* before, const wchar_t* after) {
	size_t before_length = wcslen(before);
	size_t after_length = wcslen(after);
	const wchar_t* change = NULL;
	if (after_length > before_length && wcsncmp(after, before, before_length) == 0) {
		change = after + before_length;
	} else if (after_length < before_length && wcsncmp(before, after, after_length) == 0) {
		change = before + after_length;
	}
	if (change && wcscmp(change, L" ") == 0) {
		speech_say("space", 1);
	} else if (change) {
		speech_say_wide(change, 1);
	} else {
		speech_say_wide(after_length ? after : L"empty", 1);
	}
}

int menus_poll_popups(void) {
	uintptr_t box = message_box_address();
	uint8_t visible = 0;
	if (box == 0 || !memory_read_u8(box + MESSAGE_BOX_VISIBLE, &visible)) {
		return 0;
	}
	uintptr_t window = box + MESSAGE_BOX_WINDOW;
	if (!visible) {
		if (box_was_visible) {
			box_was_visible = 0;
			log_line("popup closed");

			// Say where the player is again, unless closing it opened another screen, which has announced itself. In play, game.c reads its menu again instead.
			if (focused_screen != 0 && focus_generation == box_focus_generation && menus_game_state() == GAME_STATE_SCREEN) {
				last_spoken[0] = L'\0';
				speak_screen_state(focused_screen, 1);
			}
			return 1;
		}
		return 0;
	}
	if (!box_was_visible) {
		box_was_visible = 1;
		box_focus_generation = focus_generation;
		announce_box(window);
		return 0;
	}

	// Still up. One popup can close and another open between two frames (a name that's taken), so a new message means a new popup.
	wchar_t message[TEXT_CAPACITY];
	read_box_message(message, TEXT_CAPACITY);
	if (wcscmp(message, box_message) != 0) {
		announce_box(window);
		return 0;
	}
	uint32_t index = 0;
	if (memory_read_u32(window + WINDOW_CURRENT_INDEX, &index) && index != box_selection) {
		wchar_t selection[TEXT_CAPACITY];
		uintptr_t selected = 0;
		if (describe_box_selection(window, &box_selection, &selected, selection, TEXT_CAPACITY)) {
			speech_say_wide(selection, 1);
		}
	}
	if (box_edit != 0) {
		wchar_t text[TEXT_CAPACITY];
		read_edit_text(box_edit, text, TEXT_CAPACITY);
		if (wcscmp(text, box_edit_text) != 0) {
			speak_edit_change(box_edit_text, text);
			copy_text(box_edit_text, text, TEXT_CAPACITY);
		}
	}
	return 0;
}

static void __attribute__((thiscall)) hook_on_focus(void* screen, _Bool focus) {
	HookedScreen* hooked = find_hooked_screen(screen);
	if (!hooked) {
		log_line("OnFocus reached the plugin for an unknown screen; this should never happen, so please report it");
		return;
	}

	// Before the game's own OnFocus: the Options screen gets its Accessibility item the first time, and the Accessibility page loads or saves its settings.
	options_before_focus((uintptr_t)screen, hooked->class_name, focus);
	hooked->original_on_focus(screen, focus);
	if (!focus) {
		if (focused_screen == (uintptr_t)screen) {
			focused_screen = 0;
		}
		return;
	}
	focused_screen = (uintptr_t)screen;
	focus_generation += 1;
	last_spoken[0] = L'\0';
	last_label[0] = L'\0';
	last_capture = 0;
	log_line("screen opened: %s", hooked->class_name);
	if (strcmp(hooked->class_name, "CScreenPostload") == 0) {
		speak_postload((uintptr_t)screen);
		return;
	}

	// The screen's name first, interrupting whatever was being said, then the group heading and what's selected.
	wchar_t name[TEXT_CAPACITY];
	screen_name((uintptr_t)screen, hooked->class_name, name, TEXT_CAPACITY);
	speech_say_wide(name, 1);
	speak_screen_state((uintptr_t)screen, 0);
}

static _Bool __attribute__((thiscall)) hook_handle_key_down(void* screen, int key, int repeat) {
	HookedScreen* hooked = find_hooked_screen(screen);
	if (!hooked) {
		log_line("HandleKeyDown reached the plugin for an unknown screen; this should never happen, so please report it");
		return 0;
	}

	// If this screen opened before the hooks went in, no OnFocus told us it's the current one. Taking keys means it is.
	if (focused_screen == 0) {
		focused_screen = (uintptr_t)screen;
		log_line("adopted %s as the current screen from a key press", hooked->class_name);
	}
	_Bool handled = hooked->original_handle_key_down(screen, key, repeat);

	// A key that opened another screen has already been announced by that screen's OnFocus, and a popup announces itself on the next frame.
	if ((uintptr_t)screen != focused_screen || menus_popup_visible()) {
		return handled;
	}
	speak_screen_state((uintptr_t)screen, 1);
	return handled;
}

// Escape closes a window shown over the screen (the profile list) without a key reaching HandleKeyDown, so the screen is read again afterwards.
static void __attribute__((thiscall)) hook_escape(void* screen) {
	HookedScreen* hooked = find_hooked_screen(screen);
	if (!hooked) {
		log_line("Escape reached the plugin for an unknown screen; this should never happen, so please report it");
		return;
	}
	hooked->original_escape(screen);
	if ((uintptr_t)screen == focused_screen && !menus_popup_visible()) {
		speak_screen_state((uintptr_t)screen, 1);
	}
}

static _Bool __attribute__((thiscall)) hook_update(void* screen) {
	HookedScreen* hooked = find_hooked_screen(screen);
	if (!hooked) {
		return 1;
	}
	_Bool result = hooked->original_update(screen);
	menus_poll_popups();

	// A hidden test run's keyboard goes in at the first frame it can, and its held keys are taken here too while a screen is up (hidden.c, dev.c). Neither does anything in a run a person plays.
	hidden_frame();
	dev_frame();

	// The first menu proves the game reads the mod's sound folder (logged), and while a menu screen is up the mod's constant sounds stay stopped (the game may restart its sound system from Options).
	audio_probe();
	audio_stop_loops();

	// The profile has loaded by the first menu: the actions' names are hooked there if they weren't yet, and (once seeding is switched on) they get their usual keys, once ever.
	controls_menu_frame();
	controls_seed_defaults();
	return result;
}

static int patch_slot(uintptr_t vtable, int slot, void* replacement) {
	uintptr_t address = vtable + (uintptr_t)slot * 4;
	DWORD old_protection = 0;
	if (!VirtualProtect((void*)address, 4, PAGE_READWRITE, &old_protection)) {
		return 0;
	}
	*(void**)address = replacement;
	VirtualProtect((void*)address, 4, old_protection, &old_protection);
	return 1;
}

int menus_install(uintptr_t game_client_base) {
	if (hooked_screen_count > 0) {
		return hooked_screen_count;
	}
	game_client = game_client_base;
	int table_length = (int)(sizeof(screen_vtables_108) / sizeof(screen_vtables_108[0]));
	int failed_slots = 0;
	for (int index = 0; index < table_length && hooked_screen_count < MAXIMUM_HOOKED_SCREENS; index++) {
		const ScreenVtable* entry = &screen_vtables_108[index];
		uintptr_t vtable = game_client_base + entry->vtable_offset;
		char actual_class[128];

		// Only touch a vtable whose own type information names the class we expect.
		if (!rtti_vtable_class_name(vtable, actual_class, sizeof(actual_class)) || strcmp(actual_class, entry->class_name) != 0) {
			log_line("skipped %s: its vtable isn't where patch 1.08 keeps it", entry->class_name);
			continue;
		}

		// The game's own functions are recorded and the entry published before any slot is swapped, so a hook that runs straight away always finds them.
		HookedScreen* hooked = &hooked_screens[hooked_screen_count];
		uint32_t original = 0;
		hooked->vtable = vtable;
		hooked->class_name = entry->class_name;
		if (!memory_read_u32(vtable + SCREEN_SLOT_ON_FOCUS * 4, &original)) {
			continue;
		}
		hooked->original_on_focus = (OnFocusFunction)(uintptr_t)original;
		if (!memory_read_u32(vtable + SCREEN_SLOT_HANDLE_KEY_DOWN * 4, &original)) {
			continue;
		}
		hooked->original_handle_key_down = (HandleKeyDownFunction)(uintptr_t)original;
		if (!memory_read_u32(vtable + SCREEN_SLOT_ESCAPE * 4, &original)) {
			continue;
		}
		hooked->original_escape = (EscapeFunction)(uintptr_t)original;
		if (!memory_read_u32(vtable + SCREEN_SLOT_UPDATE * 4, &original)) {
			continue;
		}
		hooked->original_update = (UpdateFunction)(uintptr_t)original;
		MemoryBarrier();
		InterlockedIncrement(&hooked_screen_count);

		// A slot that can't be swapped keeps the game's function, which still works; it only goes unread.
		if (!patch_slot(vtable, SCREEN_SLOT_ON_FOCUS, (void*)hook_on_focus)) {
			failed_slots += 1;
		}
		if (!patch_slot(vtable, SCREEN_SLOT_HANDLE_KEY_DOWN, (void*)hook_handle_key_down)) {
			failed_slots += 1;
		}
		if (!patch_slot(vtable, SCREEN_SLOT_ESCAPE, (void*)hook_escape)) {
			failed_slots += 1;
		}
		if (!patch_slot(vtable, SCREEN_SLOT_UPDATE, (void*)hook_update)) {
			failed_slots += 1;
		}
	}
	if (failed_slots > 0) {
		log_line("menus: %d hooks couldn't be put in (error %lu)", failed_slots, GetLastError());
	}
	log_line("menus: hooked %ld of %d screen classes", hooked_screen_count, table_length);
	return (int)hooked_screen_count;
}
