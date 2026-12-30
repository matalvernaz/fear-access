// options.c gives the mod's settings a page of their own in the game's Options, built from the game's own controls, so it looks, sounds and moves like the game's other Options pages and the menu reader reads it like them: an "Accessibility" item under the Options screen's own six opens a page with a slider each for the wall sounds, the movement sounds and the aim sound, and a choice each for steady aim and the tips.
//
// How (docs/options.md, every address checked by tools/gen_build_header.py): the first time the Options screen gains focus, before the game's own OnFocus runs, the page is made the way the game makes its screens (its operator new, CBaseScreen's constructor and Init with the free id 39, which falls back to the base layout), given a title and the controls through the game's own Create calls, built, and added to the screen manager's list, which has room for it. Then the Options screen's shared Back button is taken off, the new item goes in below the last item, the Back button goes back on, and the Options screen's continue screen is set to the page, so Enter on the item opens it with no command of the mod's. The page keeps CBaseScreen's vtable, whose OnFocus the menu reader already hooks: on the way in its controls are filled from the settings, and on the way out they're read back and saved, as the game saves its own options there.
//
// The Create calls take their create struct by value. Rather than trust a struct copy across compilers, each struct is passed as the flat 32-bit words it's made of, which is exactly what the game's code pushes.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

#include "build_108.h"
#include "log.h"
#include "memory.h"
#include "options.h"
#include "settings.h"

// From the SDK: CMD_CONTINUE (ScreenCommands.h, 2; CBaseScreen::OnCommand's second case, checked) opens the screen's continue screen. Screen id 39 is SCREEN_ID_UNASSIGNED, the id no screen has: the game passes it only as ChangeState's default, which never looks a screen up by it (only PreScreenState compares the id, against the loading screens), and its by-name lookup that returns it for an unknown name has no callers, so no code reaches the page by that id but the Options item.
#define COMMAND_CONTINUE 2
#define ACCESSIBILITY_SCREEN 39

// The base layout's columns and text height (the layout database's BaseScreen record: ColumnWidths 200 and 200, FontSize 22, ScreenRect 76 to 585 wide), as the Sound page lays out its own sliders and choices from its columns.
#define LABEL_COLUMN 200
#define VALUE_COLUMN 200
#define ROW_HEIGHT 22
#define PAGE_WIDTH 509

#define WORDS_13 uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t
#define WORDS_15 WORDS_13, uint32_t, uint32_t
#define WORDS_25 WORDS_15, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t
#define SPREAD_13(w) w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11], w[12]
#define SPREAD_15(w) SPREAD_13(w), w[13], w[14]
#define SPREAD_25(w) SPREAD_15(w), w[15], w[16], w[17], w[18], w[19], w[20], w[21], w[22], w[23], w[24]

typedef void* (__cdecl *GameNewFunction)(uint32_t size);
typedef void* (__attribute__((thiscall)) *ScreenConstructorFunction)(void* screen);
typedef _Bool (__attribute__((thiscall)) *ScreenInitFunction)(void* screen, int32_t id);
typedef _Bool (__attribute__((thiscall)) *ScreenBuildFunction)(void* screen);
typedef _Bool (__attribute__((thiscall)) *CreateTitleFunction)(void* screen, const wchar_t* title);
typedef void* (__attribute__((thiscall)) *CreateTextFunction)(void* screen, const wchar_t* text, WORDS_13, uint32_t fixed, const char* font, uint32_t height);
typedef void* (__attribute__((thiscall)) *CreateCycleFunction)(void* screen, const wchar_t* text, WORDS_15, uint32_t fixed, const char* font, uint32_t height);
typedef void* (__attribute__((thiscall)) *CreateSliderFunction)(void* screen, const wchar_t* text, WORDS_25, uint32_t fixed, const char* font, uint32_t height);
typedef uint16_t (__attribute__((thiscall)) *AddControlFunction)(void* screen, void* control);
typedef void (__attribute__((thiscall)) *RemoveControlFunction)(void* screen, void* control, uint32_t delete_it);
typedef void (__attribute__((thiscall)) *UseBackFunction)(void* screen, uint32_t back, uint32_t ok, uint32_t back_returns);
typedef void (__attribute__((thiscall)) *UpdateDataFunction)(void* screen, uint32_t save);
typedef void* (__attribute__((thiscall)) *GetScreenFunction)(void* manager, int32_t id);
typedef void (__attribute__((thiscall)) *AddStringFunction)(void* cycle, const wchar_t* text);

// A control keeps its help id by pointer, so it must outlive the control: an empty one, which the game reads as no help.
static const char no_help[] = "";

static uintptr_t game_client = 0;
static uintptr_t page = 0;
static int tried = 0;

void options_install(uintptr_t game_client_base) {
	game_client = game_client_base;
}

// The words of a CLTGUICtrl_create: command, help id, handler (the Create call sets it to the screen), two parameters, the rectangle (0, 0 to width, height, which the Create call moves to the screen's next position), and the highlight glow the game's own items use (on, 0.25, 1.2 by 1.2).
static void control_words(uint32_t* words, uint32_t command, int width, int height) {
	float glow_alpha = 0.25f;
	float glow_size = 1.2f;
	words[0] = command;
	words[1] = (uint32_t)(uintptr_t)no_help;
	words[2] = 0;
	words[3] = 0;
	words[4] = 0;
	words[5] = 0;
	words[6] = 0;
	words[7] = (uint32_t)width;
	words[8] = (uint32_t)height;
	words[9] = 1;
	memcpy(&words[10], &glow_alpha, 4);
	memcpy(&words[11], &glow_size, 4);
	memcpy(&words[12], &glow_size, 4);
}

static void* add_slider(void* screen, const wchar_t* label, int* value) {
	uint32_t words[25];
	memset(words, 0, sizeof(words));
	control_words(words, 0, LABEL_COLUMN + VALUE_COLUMN, ROW_HEIGHT);
	// CLTGUISlider_create after the base: two bar textures (zero: the Create call loads the layout's own, and releases what it's given), the bar's offset, its height (0: half the text), minimum, maximum, step, the value, display width, numeric display, text callback, user data.
	words[15] = LABEL_COLUMN;
	words[17] = 0;
	words[18] = 100;
	words[19] = 5;
	words[20] = (uint32_t)(uintptr_t)value;
	void* control = ((CreateSliderFunction)(game_client + SCREEN_CREATE_SLIDER))(screen, label, SPREAD_25(words), 0, NULL, 0);
	if (control != NULL) {
		((AddControlFunction)(game_client + SCREEN_ADD_CONTROL))(screen, control);
	}
	return control;
}

static void* add_choice(void* screen, const wchar_t* label, unsigned char* value, const wchar_t* const* choices, int count) {
	uint32_t words[15];
	memset(words, 0, sizeof(words));
	control_words(words, 0, PAGE_WIDTH, ROW_HEIGHT);
	// CLTGUICycleCtrl_create after the base: the label's width, then the value (a byte).
	words[13] = LABEL_COLUMN;
	words[14] = (uint32_t)(uintptr_t)value;
	void* control = ((CreateCycleFunction)(game_client + SCREEN_CREATE_CYCLE))(screen, label, SPREAD_15(words), 0, NULL, 0);
	if (control == NULL) {
		return NULL;
	}
	uint32_t vtable = 0;
	uint32_t add_string = 0;
	if (memory_read_u32((uintptr_t)control, &vtable) && memory_read_u32(vtable + CYCLE_SLOT_ADD_STRING * 4, &add_string) && add_string != 0) {
		for (int index = 0; index < count; index++) {
			((AddStringFunction)(uintptr_t)add_string)(control, choices[index]);
		}
	}
	((AddControlFunction)(game_client + SCREEN_ADD_CONTROL))(screen, control);
	return control;
}

static uint32_t virtual_function(uintptr_t object, int slot) {
	uint32_t vtable = 0;
	uint32_t function = 0;
	if (!memory_read_u32(object, &vtable) || vtable == 0 || !memory_read_u32(vtable + (uint32_t)slot * 4, &function)) {
		return 0;
	}
	return function;
}

// The page itself, made and registered as the screen manager makes and keeps its own screens. Returns the page, or 0 with the reason logged.
static uintptr_t make_page(uintptr_t manager) {
	static const wchar_t* const off_on[] = { L"Off", L"On" };
	uint32_t last = 0;
	uint32_t end = 0;
	uint32_t get_screen = virtual_function(manager, MANAGER_SLOT_GET_SCREEN);
	if (get_screen == 0) {
		log_line("options: the screen manager can't be read, so there's no Accessibility page");
		return 0;
	}
	if (((GetScreenFunction)(uintptr_t)get_screen)((void*)manager, ACCESSIBILITY_SCREEN) != NULL) {
		log_line("options: something already uses screen %d, so there's no Accessibility page", ACCESSIBILITY_SCREEN);
		return 0;
	}
	if (!memory_read_u32(manager + MANAGER_SCREENS_LAST, &last) || !memory_read_u32(manager + MANAGER_SCREENS_END, &end) || last == 0 || last + 4 > end) {
		log_line("options: the screen manager's list is full, so there's no Accessibility page");
		return 0;
	}
	void* screen = ((GameNewFunction)(game_client + GAME_OPERATOR_NEW))(SCREEN_BYTES);
	if (screen == NULL) {
		log_line("options: the game couldn't make room for the Accessibility page");
		return 0;
	}
	memset(screen, 0, SCREEN_BYTES);
	((ScreenConstructorFunction)(game_client + SCREEN_CONSTRUCTOR))(screen);
	uint32_t vtable = 0;
	if (!memory_read_u32((uintptr_t)screen, &vtable) || vtable != game_client + BASE_SCREEN_VTABLE) {
		log_line("options: the new page didn't come out as a CBaseScreen (vtable %08X), so it's left unused", vtable);
		return 0;
	}
	uint32_t init = virtual_function((uintptr_t)screen, SCREEN_SLOT_INIT);
	uint32_t build = virtual_function((uintptr_t)screen, SCREEN_SLOT_BUILD);
	if (init == 0 || build == 0 || !((ScreenInitFunction)(uintptr_t)init)(screen, ACCESSIBILITY_SCREEN)) {
		log_line("options: the Accessibility page didn't initialise, so it's left unused");
		return 0;
	}
	((CreateTitleFunction)(game_client + SCREEN_CREATE_TITLE))(screen, L"Accessibility");
	int made = 0;
	made += add_slider(screen, L"Wall sounds", &settings.wall_sounds) != NULL;
	made += add_slider(screen, L"Movement sounds", &settings.movement_sounds) != NULL;
	made += add_slider(screen, L"Aim sound", &settings.aim_sound) != NULL;
	made += add_choice(screen, L"Steady aim", &settings.steady_aim, off_on, 2) != NULL;
	made += add_choice(screen, L"Tips", &settings.tips, off_on, 2) != NULL;
	((ScreenBuildFunction)(uintptr_t)build)(screen);
	((UseBackFunction)(game_client + SCREEN_USE_BACK))(screen, 1, 1, 0);

	// Into the manager's list, which reserved room for every screen id, so it won't move.
	uint32_t entry = (uint32_t)(uintptr_t)screen;
	uint32_t new_last = last + 4;
	if (!memory_write(last, &entry, 4) || !memory_write(manager + MANAGER_SCREENS_LAST, &new_last, 4)) {
		log_line("options: couldn't add the page to the screen manager's list");
		return 0;
	}
	log_line("options: made the Accessibility page (screen %d) with %d of 5 settings", ACCESSIBILITY_SCREEN, made);
	return (uintptr_t)screen;
}

// The Options screen's item for the page, under its own six, with the shared Back button kept last.
static int add_item(uintptr_t options, uintptr_t manager) {
	uint32_t first_control = 0;
	uint32_t last_control = 0;
	uint32_t back = 0;
	uint32_t above = 0;
	int32_t left = 0;
	int32_t top = 0;
	int32_t right = 0;
	int32_t bottom = 0;
	int32_t spacing = 0;
	if (!memory_read_u32(options + SCREEN_CONTROLS_FIRST, &first_control) || !memory_read_u32(options + SCREEN_CONTROLS_LAST, &last_control) || last_control < first_control + 8 || !memory_read_u32(last_control - 4, &back) || !memory_read_u32(last_control - 8, &above)) {
		log_line("options: the Options screen's items can't be read, so it has no Accessibility item");
		return 0;
	}
	if (back != manager + MANAGER_BACK_CONTROL || above == 0) {
		log_line("options: the Options screen's last item isn't the Back button (%08X), so it has no Accessibility item", back);
		return 0;
	}
	if (!memory_read(above + CONTROL_BASE_LEFT, &left, 4) || !memory_read(above + CONTROL_BASE_TOP, &top, 4) || !memory_read(above + CONTROL_BASE_RIGHT, &right, 4) || !memory_read(above + CONTROL_BASE_BOTTOM, &bottom, 4) || !memory_read(options + SCREEN_ITEM_SPACING, &spacing, 4) || right <= left || bottom <= top) {
		log_line("options: the last Options item's place can't be read, so there's no Accessibility item");
		return 0;
	}
	((RemoveControlFunction)(game_client + SCREEN_REMOVE_CONTROL))((void*)options, (void*)(uintptr_t)back, 0);
	int32_t position[2] = { left, bottom + spacing };
	memory_write(options + SCREEN_DEFAULT_POSITION, position, sizeof(position));
	uint32_t words[13];
	control_words(words, COMMAND_CONTINUE, right - left, bottom - top);
	void* item = ((CreateTextFunction)(game_client + SCREEN_CREATE_TEXT))((void*)options, L"Accessibility", SPREAD_13(words), 0, NULL, 0);
	if (item != NULL) {
		((AddControlFunction)(game_client + SCREEN_ADD_CONTROL))((void*)options, item);
	}
	((UseBackFunction)(game_client + SCREEN_USE_BACK))((void*)options, 1, 1, 0);
	if (item == NULL) {
		log_line("options: the game wouldn't make the Accessibility item");
		return 0;
	}
	uint32_t continue_screen = ACCESSIBILITY_SCREEN;
	memory_write(options + SCREEN_CONTINUE, &continue_screen, 4);
	log_line("options: the Options screen has an Accessibility item at %d, %d", left, bottom + spacing);
	return 1;
}

void options_before_focus(uintptr_t screen, const char* class_name, int focus) {
	if (game_client == 0) {
		return;
	}
	if (focus && !tried && strcmp(class_name, "CScreenOptions") == 0) {
		uint32_t manager = 0;
		tried = 1;
		if (!memory_read_u32(screen + SCREEN_MANAGER, &manager) || manager == 0) {
			log_line("options: the Options screen has no screen manager yet, so there's no Accessibility page");
			return;
		}
		page = make_page(manager);
		if (page != 0) {
			add_item(screen, manager);
		}
		return;
	}
	if (page != 0 && screen == page) {
		uint32_t update = virtual_function(page, SCREEN_SLOT_UPDATE_DATA);
		if (update == 0) {
			return;
		}
		// In: the controls show the settings. Out: the controls' values go back into the settings, which are saved, as the game's own pages save theirs.
		((UpdateDataFunction)(uintptr_t)update)((void*)page, focus ? 0 : 1);
		if (!focus) {
			settings_save();
		}
	}
}
