// controls.c puts the mod's own actions in the game's Options > Controls list, among the game's: the player rebinds them there like Jump or Reload, the profile saves them, and the game's own bindings say when they're pressed (docs/controls.md has the research; every address is checked by tools/gen_build_header.py).
//
// The list is g_CommandArray, which CProfileMgr::InitCommands fills once at start, just before the player's profile loads its bindings into a list sized to it. So the mod's rows must go in at exactly that moment: as GameClient.dll maps (a loader notification, registered from DllMain), its one call to InitCommands is pointed at a wrapper that runs the game's InitCommands and then appends the mod's rows with the game's own push_back. If the wrapper doesn't run (anything unexpected), nothing is appended, ever: appending later would leave the profile's list too short and corrupt the game's memory on Restore Defaults. The mod then keeps its own fixed keys.
//
// The rows' names come from the game's string manager, which answers an id it doesn't know with an error string: a copy of its vtable answers the mod's ids and passes everything else on.
//
// Presses: the game only calls its command handlers while its input is on, so each frame the mod asks the bind manager for each of its bindings' values with the input check off (GetBindingValue's own option), and acts on a press. An action with no binding at all falls back to its fixed key.
//
// Key names: the mod's spoken texts name an action, never a key (keytext.h), and controls_keys answers with the keys the player has for it right now, read from the bind manager and named as the Controls screen names them (CScreenConfigure::GetControlName), with the game's own words for the mouse. So a text is right whatever the player set.
//
// Default keys: the first time, each action without a binding gets its usual key (Page Down, Page Up, Home, semicolon, apostrophe) if no game command uses that key, through the bind manager, and the profile then copies and saves its bindings as the Controls screen does when it closes, so the keys show in the list. A marker in the settings means a key the player clears later stays cleared.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <wchar.h>

#include "build_108.h"
#include "controls.h"
#include "keytext.h"
#include "log.h"
#include "memory.h"
#include "settings.h"

#define STRING_ID_PREFIX "IDS_ACCESS_"

typedef struct Action {
	const char* string_id;
	const char* action_name;
	const wchar_t* label;
	int fixed_key;
	const wchar_t* key_name;
} Action;

// The game's own words where it has them: its Controls list says what each row does in a few words.
static const Action actions[CONTROL_ACTION_COUNT] = {
	{ "IDS_ACCESS_NEXT", "AccessNextThing", L"Next thing nearby", VK_NEXT, L"Page Down" },
	{ "IDS_ACCESS_PREVIOUS", "AccessPreviousThing", L"Previous thing nearby", VK_PRIOR, L"Page Up" },
	{ "IDS_ACCESS_FACE", "AccessFaceThing", L"Face the thing picked", VK_HOME, L"Home" },
	{ "IDS_ACCESS_SURROUNDINGS", "AccessSurroundings", L"Distances around you", VK_OEM_1, L";" },
	{ "IDS_ACCESS_STATUS", "AccessStatus", L"Health, armour and ammo", VK_OEM_7, L"'" },
};

// Free command ids (117 to 200 are above every switch in the client and still get the Controls screen's "already used" warning), and the Controls screen's Misc list (type 3), after the game's own rows.
#define FIRST_COMMAND 150
#define COMMAND_TYPE_MISC 3

typedef void (__attribute__((thiscall)) *InitCommandsFunction)(void* profile_manager);
typedef void (__attribute__((thiscall)) *PushBackFunction)(void* vector, const void* command);
typedef const wchar_t* (__attribute__((thiscall)) *GetStringFunction)(void* manager, void* database, const char* id);
typedef float (__attribute__((thiscall)) *BindingValueFunction)(void* bind_manager, const void* binding, uint32_t default_when_disabled);
typedef void (__attribute__((thiscall)) *SetBindingFunction)(void* bind_manager, const void* binding, uint32_t overwrite);
typedef _Bool (__attribute__((thiscall)) *DeviceBindingFunction)(void* bind_manager, uint32_t device, uint32_t object, uint32_t index, void* binding);
typedef void (__attribute__((thiscall)) *ProfileFunction)(void* profile);
typedef uint32_t (__attribute__((thiscall)) *FindDeviceFunction)(void* input, const wchar_t* name, uint32_t* device);
typedef uint32_t (__attribute__((thiscall)) *FindObjectFunction)(void* input, uint32_t device, const wchar_t* name, uint32_t* object);
typedef uint32_t (__attribute__((thiscall)) *ObjectDescriptionFunction)(void* input, uint32_t device, uint32_t object, void* description);
typedef uint32_t (__attribute__((thiscall)) *DeviceDescriptionFunction)(void* input, uint32_t device, void* description);
typedef const wchar_t* (__attribute__((cdecl)) *LoadStringFunction)(const char* id);

// The loader's notification (ntdll, not in the SDK headers MinGW ships).
typedef struct LoaderString {
	USHORT length;
	USHORT maximum_length;
	PWSTR buffer;
} LoaderString;

typedef struct LoaderNotification {
	ULONG flags;
	const LoaderString* full_name;
	const LoaderString* base_name;
	PVOID base;
	ULONG size;
} LoaderNotification;

typedef VOID (CALLBACK *LoaderCallback)(ULONG reason, const LoaderNotification* data, PVOID context);
typedef LONG (NTAPI *RegisterNotificationFunction)(ULONG flags, LoaderCallback callback, PVOID context, PVOID* cookie);
#define LOADER_REASON_LOADED 1

static volatile uintptr_t early_base = 0;
// GameClient.dll as the plugin found it once loaded, for reading the game's lists when the early hook didn't go in.
static uintptr_t client_base = 0;
static volatile LONG patched = 0;
static volatile LONG appended = 0;
static int append_failure = 0;
static PVOID notification_cookie = NULL;

// The copy holds the entry before slot 0 too (MSVC keeps the class's RTTI locator there, which typeid and dynamic_cast read) and more slots than the manager has (64; the extra ones are never called), since the count isn't checked against StringEditRuntime.dll.
#define STRING_COPY_SLOTS 64
static uint32_t string_vtable[STRING_COPY_SLOTS + 1];
static GetStringFunction original_get_string = NULL;
static int strings_hooked = 0;

static int was_on[CONTROL_ACTION_COUNT];
static int seeded_this_run = 0;

static const uint8_t init_commands_call[5] = { 0xE8, 0xA0, 0xC7, 0xFF, 0xFF };

static void log_keyboard(void* input, uint32_t device);

// Runs under the loader's lock as each DLL maps: no logging, no loading, nothing but reading the image and, for patch 1.08's GameClient.dll, pointing its call to InitCommands at the wrapper.
static void __attribute__((thiscall)) wrapped_init_commands(void* profile_manager);

static VOID CALLBACK on_dll_loaded(ULONG reason, const LoaderNotification* data, PVOID context) {
	(void)context;
	if (reason != LOADER_REASON_LOADED || data == NULL || data->base == NULL || patched) {
		return;
	}
	uintptr_t base = (uintptr_t)data->base;
	const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)base;
	if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
		return;
	}
	const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(base + (uintptr_t)dos->e_lfanew);
	if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.TimeDateStamp != GAMECLIENT_108_TIMESTAMP || nt->OptionalHeader.SizeOfImage <= INIT_COMMANDS_CALL + 5) {
		return;
	}
	uint8_t* call = (uint8_t*)(base + INIT_COMMANDS_CALL);
	if (memcmp(call, init_commands_call, sizeof(init_commands_call)) != 0) {
		return;
	}
	DWORD old_protection = 0;
	if (!VirtualProtect(call + 1, 4, PAGE_EXECUTE_READWRITE, &old_protection)) {
		return;
	}
	early_base = base;
	int32_t relative = (int32_t)((uintptr_t)wrapped_init_commands - (base + INIT_COMMANDS_CALL + 5));
	memcpy(call + 1, &relative, 4);
	VirtualProtect(call + 1, 4, old_protection, &old_protection);
	FlushInstructionCache(GetCurrentProcess(), call, 5);
	InterlockedExchange(&patched, 1);
}

void controls_early_install(void) {
	HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
	RegisterNotificationFunction register_notification = ntdll ? (RegisterNotificationFunction)(void*)GetProcAddress(ntdll, "LdrRegisterDllNotification") : NULL;
	if (register_notification != NULL) {
		register_notification(0, on_dll_loaded, NULL, &notification_cookie);
	}
}

// The mod's rows, after the game's, through the game's own push_back. Only if the list looks exactly as patch 1.08 makes it.
static void append_commands(uintptr_t base) {
	uintptr_t vector = base + COMMAND_ARRAY;
	uint32_t first = 0;
	uint32_t last = 0;
	uint32_t vtable = 0;
	if (!memory_read_u32(vector + 4, &first) || !memory_read_u32(vector + 8, &last) || first == 0 || last <= first || (last - first) % COMMAND_DATA_BYTES != 0 || (last - first) / COMMAND_DATA_BYTES > 120 || !memory_read_u32(first, &vtable) || vtable != base + COMMAND_DATA_VTABLE) {
		append_failure = 1;
		return;
	}
	for (int index = 0; index < CONTROL_ACTION_COUNT; index++) {
		uint8_t command[COMMAND_DATA_BYTES];
		uint32_t command_vtable = (uint32_t)(base + COMMAND_DATA_VTABLE);
		uint32_t string_id = (uint32_t)(uintptr_t)actions[index].string_id;
		uint32_t id = FIRST_COMMAND + (uint32_t)index;
		uint32_t type = COMMAND_TYPE_MISC;
		memset(command, 0, sizeof(command));
		memcpy(command + COMMAND_DATA_VTABLE_FIELD, &command_vtable, 4);
		memcpy(command + COMMAND_DATA_STRING_ID, &string_id, 4);
		memcpy(command + COMMAND_DATA_ID, &id, 4);
		strncpy((char*)command + COMMAND_DATA_ACTION, actions[index].action_name, COMMAND_DATA_ACTION_CAPACITY - 1);
		memcpy(command + COMMAND_DATA_TYPE, &type, 4);
		command[COMMAND_DATA_AXIS] = 0;
		((PushBackFunction)(base + COMMAND_PUSH_BACK))((void*)vector, command);
	}
	InterlockedExchange(&appended, 1);
}

static const wchar_t* __attribute__((thiscall)) hooked_get_string(void* manager, void* database, const char* id) {
	if (id != NULL && strncmp(id, STRING_ID_PREFIX, sizeof(STRING_ID_PREFIX) - 1) == 0) {
		for (int index = 0; index < CONTROL_ACTION_COUNT; index++) {
			if (strcmp(id, actions[index].string_id) == 0) {
				return actions[index].label;
			}
		}
	}
	return original_get_string(manager, database, id);
}

// The string manager answers through a copy of its own vtable, with only GetString (slot 7) replaced. Game thread only (the wrapper, then the menus' update), so it can never read its own copy back as the original.
static void hook_strings(uintptr_t base) {
	uint32_t manager = 0;
	uint32_t vtable = 0;
	uint32_t copy = (uint32_t)(uintptr_t)&string_vtable[1];
	if (strings_hooked || !memory_read_u32(base + STRING_EDIT_GLOBAL, &manager) || manager == 0 || !memory_read_u32(manager, &vtable) || vtable == 0 || vtable == copy) {
		return;
	}
	if (!memory_read(vtable - 4, string_vtable, sizeof(string_vtable)) || string_vtable[1 + STRING_SLOT_GET] == 0 || string_vtable[1 + STRING_SLOT_GET] == (uint32_t)(uintptr_t)hooked_get_string) {
		return;
	}
	original_get_string = (GetStringFunction)(uintptr_t)string_vtable[1 + STRING_SLOT_GET];
	string_vtable[1 + STRING_SLOT_GET] = (uint32_t)(uintptr_t)hooked_get_string;
	if (memory_write(manager, &copy, 4)) {
		strings_hooked = 1;
	}
}

static void __attribute__((thiscall)) wrapped_init_commands(void* profile_manager) {
	uintptr_t base = early_base;
	((InitCommandsFunction)(base + INIT_COMMANDS))(profile_manager);
	append_commands(base);
	hook_strings(base);
}

void controls_install(uintptr_t game_client_base) {
	client_base = game_client_base;
	if (!patched) {
		log_line("controls: the game's command list was built before the mod could add to it (or this isn't patch 1.08), so the mod's keys are fixed: Page Down, Page Up, Home, semicolon and apostrophe");
		return;
	}
	if (early_base != game_client_base) {
		log_line("controls: the command list hook went into a different module than GameClient.dll, so the mod's keys are fixed");
		return;
	}
	if (!appended) {
		log_line(append_failure ? "controls: the game's command list didn't look as patch 1.08 makes it, so nothing was added and the mod's keys are fixed" : "controls: the game hasn't built its command list yet");
		return;
	}
	log_line("controls: %d actions are in the game's Controls list (ids %d to %d), their names %s", CONTROL_ACTION_COUNT, FIRST_COMMAND, FIRST_COMMAND + CONTROL_ACTION_COUNT - 1, strings_hooked ? "hooked" : "to be hooked at the first menu");
}

void controls_menu_frame(void) {
	static int keys_logged = 0;
	if (!appended || early_base == 0) {
		return;
	}
	if (!strings_hooked) {
		hook_strings(early_base);
		if (strings_hooked) {
			log_line("controls: the actions' names are hooked");
		}
	}
	if (!keys_logged) {
		uint32_t input = 0;
		uint32_t vtable = 0;
		uint32_t find_device = 0;
		uint32_t keyboard = 0;
		keys_logged = 1;
		if (memory_read_u32(early_base + INPUT_GLOBAL, &input) && input != 0 && memory_read_u32(input, &vtable) && memory_read_u32(vtable + INPUT_SLOT_FIND_DEVICE * 4, &find_device) && find_device != 0 && ((FindDeviceFunction)(uintptr_t)find_device)((void*)(uintptr_t)input, L"Keyboard", &keyboard) == 0) {
			log_line("controls: the keyboard is device %u; its keys as the engine names them:", keyboard);
			log_keyboard((void*)(uintptr_t)input, keyboard);
		} else {
			log_line("controls: no device called Keyboard");
		}
	}
}

// Each of the bind manager's bindings for a command, 0x2C bytes each. The mod's own commands have bindings only if its rows went into the game's list; the game's commands always may.
static uintptr_t readable_base(void) {
	return early_base != 0 ? early_base : client_base;
}

static int for_each_binding(uint32_t command, int (*visit)(uintptr_t binding, void* user), void* user) {
	uintptr_t base = readable_base();
	uintptr_t manager = base + BIND_MANAGER_INSTANCE;
	uint32_t first = 0;
	uint32_t last = 0;
	if (base == 0 || (command >= FIRST_COMMAND && !appended) || !memory_read_u32(manager + BIND_BINDINGS_FIRST, &first) || !memory_read_u32(manager + BIND_BINDINGS_LAST, &last) || first == 0 || last < first || (last - first) % BINDING_BYTES != 0) {
		return 0;
	}
	for (uint32_t binding = first; binding < last; binding += BINDING_BYTES) {
		uint32_t binding_command = 0;
		if (memory_read_u32(binding + BINDING_COMMAND, &binding_command) && binding_command == command && visit(binding, user)) {
			return 1;
		}
	}
	return 0;
}

static int any_binding(uintptr_t binding, void* user) {
	(void)binding;
	(void)user;
	return 1;
}

// A binding is on when its value lies in its on range, read with the bind manager's input check off, so presses count even while the game has its keys off.
static int binding_on(uintptr_t binding, void* user) {
	(void)user;
	float minimum = 0.0f;
	float maximum = 0.0f;
	if (!memory_read(binding + BINDING_COMMAND_MIN, &minimum, 4) || !memory_read(binding + BINDING_COMMAND_MAX, &maximum, 4)) {
		return 0;
	}
	float value = ((BindingValueFunction)(early_base + BIND_GET_VALUE))((void*)(early_base + BIND_MANAGER_INSTANCE), (const void*)binding, 0);
	return value >= minimum && value <= maximum;
}

int controls_game_command(int command) {
	if (command < 0 || command >= FIRST_COMMAND || early_base == 0 || !for_each_binding((uint32_t)command, any_binding, NULL)) {
		return -1;
	}
	return for_each_binding((uint32_t)command, binding_on, NULL);
}

int controls_bound(int action) {
	return action >= 0 && action < CONTROL_ACTION_COUNT && for_each_binding(FIRST_COMMAND + (uint32_t)action, any_binding, NULL);
}

int controls_fixed_key_allowed(int key) {
	for (int index = 0; index < CONTROL_ACTION_COUNT; index++) {
		if (actions[index].fixed_key == key) {
			return !controls_bound(index);
		}
	}
	return 1;
}

int controls_fixed_key(int action) {
	return action >= 0 && action < CONTROL_ACTION_COUNT ? actions[action].fixed_key : 0;
}

int controls_poll(int in_play) {
	int pressed = 0;
	if (!appended) {
		return 0;
	}
	for (int index = 0; index < CONTROL_ACTION_COUNT; index++) {
		int on = for_each_binding(FIRST_COMMAND + (uint32_t)index, binding_on, NULL);
		if (on && !was_on[index] && in_play) {
			pressed |= 1 << index;
			log_line("controls: %s pressed through the game's bindings", actions[index].action_name);
		}
		was_on[index] = on;
	}
	return pressed;
}

// The game's own words for the mouse, its buttons and its wheel, from the game's string database through the game's own LoadString, each kept once it has been read. The database answers an id it doesn't know with an error text in square brackets, which counts as no answer: the English game's word is used instead.
enum { WORD_MOUSE, WORD_WHEEL_UP, WORD_WHEEL_DOWN, WORD_BUTTON, WORD_GAMEPAD, WORD_COUNT };
#define GAME_WORD_CAPACITY 48
static const char* const word_ids[WORD_COUNT] = { "IDS_DEVICE_MOUSE", "IDS_WHEEL_UP", "IDS_WHEEL_DOWN", "IDS_MOUSE_BUTTONNUM", "IDS_DEVICE_JOYSTICK" };
static wchar_t word_text[WORD_COUNT][GAME_WORD_CAPACITY];
static int word_read[WORD_COUNT];
static int word_missing_logged[WORD_COUNT];

static const wchar_t* game_word(int word, const wchar_t* usual) {
	uintptr_t base = readable_base();
	if (!word_read[word] && base != 0) {
		const wchar_t* text = ((LoadStringFunction)(base + LOAD_STRING))(word_ids[word]);
		wchar_t copy[GAME_WORD_CAPACITY];
		int length = 0;
		uint16_t character = 0;
		while (text != NULL && length < GAME_WORD_CAPACITY - 1 && memory_read_u16((uintptr_t)text + (uintptr_t)length * 2, &character) && character != 0) {
			copy[length++] = (wchar_t)character;
		}
		copy[length] = L'\0';
		if (length > 0 && length < GAME_WORD_CAPACITY - 1 && copy[0] != L'[') {
			memcpy(word_text[word], copy, sizeof(copy));
			word_read[word] = 1;
			log_line("keys: the game's own word for %s is \"%ls\"", word_ids[word], copy);
		} else if (!word_missing_logged[word]) {
			word_missing_logged[word] = 1;
			log_line("keys: the game gave no word for %s (it answered \"%ls\"), so \"%ls\" is said until it does", word_ids[word], copy, usual);
		}
	}
	return word_read[word] ? word_text[word] : usual;
}

typedef struct KeyList {
	wchar_t* out;
	int capacity;
	int count;
} KeyList;

// The Controls screen keeps at most two keys for an action; one more is named if a profile ever holds it.
#define MOST_KEYS_NAMED 3

// Names the control a binding is on and adds it to the list, as the Controls screen names it: the engine's description of the device says what kind it is, and its description of the control gives the name the game shows.
static int name_binding(uintptr_t binding, void* user) {
	static uint8_t device_description[ENGINE_DEVICE_DESCRIPTION_BYTES];
	static uint8_t object_description[ENGINE_OBJECT_DESCRIPTION_BYTES];
	KeyList* list = (KeyList*)user;
	uintptr_t base = readable_base();
	uint32_t device = 0;
	uint32_t object = 0;
	uint32_t input = 0;
	uint32_t vtable = 0;
	uint32_t describe_device = 0;
	uint32_t describe_object = 0;
	uint32_t device_category = 0;
	uint32_t object_category = 0;
	float on_from = 0.0f;
	KeyControl control;
	KeyWords words;
	wchar_t name[KEYTEXT_WORDS_CAPACITY];
	if (list->count >= MOST_KEYS_NAMED) {
		return 1;
	}
	if (!memory_read_u32(binding + BINDING_DEVICE, &device) || !memory_read_u32(binding + BINDING_OBJECT, &object) || !memory_read(binding + BINDING_COMMAND_MIN, &on_from, 4)) {
		return 0;
	}
	if (!memory_read_u32(base + INPUT_GLOBAL, &input) || input == 0 || !memory_read_u32(input, &vtable) || !memory_read_u32(vtable + INPUT_SLOT_DEVICE_DESCRIPTION * 4, &describe_device) || describe_device == 0 || !memory_read_u32(vtable + INPUT_SLOT_OBJECT_DESCRIPTION * 4, &describe_object) || describe_object == 0) {
		return 0;
	}
	memset(device_description, 0, sizeof(device_description));
	memset(object_description, 0, sizeof(object_description));
	if (((DeviceDescriptionFunction)(uintptr_t)describe_device)((void*)(uintptr_t)input, device, device_description) != 0 || ((ObjectDescriptionFunction)(uintptr_t)describe_object)((void*)(uintptr_t)input, device, object, object_description) != 0) {
		return 0;
	}
	memcpy(&device_category, device_description + ENGINE_DESCRIPTION_CATEGORY, 4);
	memcpy(&object_category, object_description + ENGINE_DESCRIPTION_CATEGORY, 4);
	memcpy(&control.code, object_description + ENGINE_OBJECT_CONTROL_CODE, 4);

	// Both names end inside their own 261 characters, whatever the engine wrote there.
	memset(object_description + (ENGINE_DESCRIPTION_NAME_CHARACTERS - 1) * 2, 0, 2);
	memset(object_description + ENGINE_DESCRIPTION_DISPLAY_NAME + (ENGINE_DESCRIPTION_NAME_CHARACTERS - 1) * 2, 0, 2);
	control.device = (int)device_category;
	control.object = (int)object_category;
	control.name = (const wchar_t*)object_description;
	control.display = (const wchar_t*)(object_description + ENGINE_DESCRIPTION_DISPLAY_NAME);
	control.on_from = on_from;
	words.mouse = game_word(WORD_MOUSE, keytext_default_words.mouse);
	words.wheel_up = game_word(WORD_WHEEL_UP, keytext_default_words.wheel_up);
	words.wheel_down = game_word(WORD_WHEEL_DOWN, keytext_default_words.wheel_down);
	words.button = game_word(WORD_BUTTON, keytext_default_words.button);
	words.gamepad = game_word(WORD_GAMEPAD, keytext_default_words.gamepad);
	keytext_control(&control, &words, name, KEYTEXT_WORDS_CAPACITY);
	if (name[0]) {
		keytext_join(list->out, list->capacity, name);
		list->count += 1;
	}
	return 0;
}

// The command an action's name stands for, from the game's own command list (the mod's rows are in it too, once appended). The game's own lookup ignores case, so this one does.
static int find_command(const char* action, uint32_t* command) {
	uintptr_t base = readable_base();
	uint32_t first = 0;
	uint32_t last = 0;
	if (base == 0 || !memory_read_u32(base + COMMAND_ARRAY + 4, &first) || !memory_read_u32(base + COMMAND_ARRAY + 8, &last) || first == 0 || last <= first || (last - first) % COMMAND_DATA_BYTES != 0 || (last - first) / COMMAND_DATA_BYTES > 200) {
		return 0;
	}
	for (uint32_t row = first; row < last; row += COMMAND_DATA_BYTES) {
		char name[COMMAND_DATA_ACTION_CAPACITY];
		uint32_t id = 0;
		if (!memory_read(row + COMMAND_DATA_ACTION, name, sizeof(name)) || !memory_read_u32(row + COMMAND_DATA_ID, &id)) {
			return 0;
		}
		name[sizeof(name) - 1] = '\0';
		if (_stricmp(name, action) == 0) {
			*command = id;
			return 1;
		}
	}
	return 0;
}

// Whether the bind manager's list of bindings can be read and holds at least one. Without that, finding no binding for an action would only mean the list isn't there yet, not that the player left the action without a key.
static int bindings_listed(void) {
	uintptr_t base = readable_base();
	uint32_t first = 0;
	uint32_t last = 0;
	return base != 0 && memory_read_u32(base + BIND_MANAGER_INSTANCE + BIND_BINDINGS_FIRST, &first) && memory_read_u32(base + BIND_MANAGER_INSTANCE + BIND_BINDINGS_LAST, &last) && first != 0 && last > first && (last - first) % BINDING_BYTES == 0;
}

static void copy_words(wchar_t* out, int capacity, const wchar_t* words) {
	if (capacity > 0) {
		out[0] = L'\0';
		keytext_join(out, capacity, words);
	}
}

int controls_keys(const wchar_t* action, wchar_t* out, int capacity, int* source) {
	char narrow[COMMAND_DATA_ACTION_CAPACITY];
	int length = 0;
	uint32_t command = 0;
	KeyList list = { out, capacity, 0 };
	if (source != NULL) {
		*source = CONTROLS_KEYS_BOUND;
	}
	if (capacity <= 0) {
		return KEYTEXT_UNKNOWN;
	}
	out[0] = L'\0';
	while (action[length] && length < COMMAND_DATA_ACTION_CAPACITY - 1) {
		if (action[length] > 126) {
			return KEYTEXT_UNKNOWN;
		}
		narrow[length] = (char)action[length];
		length += 1;
	}
	if (action[length]) {
		return KEYTEXT_UNKNOWN;
	}
	narrow[length] = '\0';

	// One of the mod's own actions: the keys it has in the game's Controls, or else its fixed key, which works for as long as it has none there.
	for (int index = 0; index < CONTROL_ACTION_COUNT; index++) {
		if (_stricmp(narrow, actions[index].action_name) == 0) {
			int bound = for_each_binding(FIRST_COMMAND + (uint32_t)index, any_binding, NULL);
			for_each_binding(FIRST_COMMAND + (uint32_t)index, name_binding, &list);
			if (list.count == 0) {
				KeyControl fixed = { KEY_DEVICE_KEYBOARD, KEY_OBJECT_BUTTON, actions[index].key_name, actions[index].key_name, 0, 0.0f };
				keytext_control(&fixed, &keytext_default_words, out, capacity);
				if (source != NULL) {
					*source = bound ? CONTROLS_KEYS_UNNAMED : CONTROLS_KEYS_FIXED;
				}
			}
			return KEYTEXT_FOUND;
		}
	}

	// One of the game's: the keys it has now, or none.
	if (find_command(narrow, &command) && bindings_listed()) {
		int bound = for_each_binding(command, any_binding, NULL);
		for_each_binding(command, name_binding, &list);
		if (list.count > 0) {
			return KEYTEXT_FOUND;
		}
		if (!bound) {
			return KEYTEXT_UNBOUND;
		}
		if (source != NULL) {
			*source = CONTROLS_KEYS_UNNAMED;
		}
	} else if (source != NULL) {
		*source = CONTROLS_KEYS_USUAL;
	}

	// The game's lists or the key's name couldn't be read: the key the game starts the action on, if it's one the mod's texts name.
	if (keytext_default_key(action) != NULL) {
		copy_words(out, capacity, keytext_default_key(action));
		return KEYTEXT_FOUND;
	}
	return KEYTEXT_UNKNOWN;
}

// The keyboard's keys as the engine names them, logged once if a usual key can't be found by name (a keyboard in another language), for the next build to match by code instead.
static void log_keyboard(void* input, uint32_t device) {
	static int logged = 0;
	static uint8_t description[ENGINE_OBJECT_DESCRIPTION_BYTES];
	if (logged) {
		return;
	}
	logged = 1;
	uint32_t vtable = 0;
	uint32_t describe = 0;
	if (!memory_read_u32((uintptr_t)input, &vtable) || !memory_read_u32(vtable + INPUT_SLOT_OBJECT_DESCRIPTION * 4, &describe) || describe == 0) {
		return;
	}
	for (uint32_t object = 0; object < 256; object++) {
		uint32_t code = 0;
		memset(description, 0, sizeof(description));
		if (((ObjectDescriptionFunction)(uintptr_t)describe)(input, device, object, description) != 0) {
			break;
		}
		memcpy(&code, description + ENGINE_OBJECT_CONTROL_CODE, 4);
		log_line("  keyboard object %u: %ls (code %u)", object, (const wchar_t*)description, code);
	}
}

// Off until a build has proven, in the game, that presses arrive through the bindings: seeding saves the player's profile and moves the actions off their fixed keys, so it must not be the first thing tried.
#define SEED_USUAL_KEYS 0

void controls_seed_defaults(void) {
	uint32_t input = 0;
	uint32_t profile = 0;
	uint32_t vtable = 0;
	uint32_t find_device = 0;
	uint32_t find_object = 0;
	uint32_t keyboard = 0;
	int seeded = 0;
	if (!SEED_USUAL_KEYS || seeded_this_run || !appended) {
		return;
	}
	seeded_this_run = 1;
	if (settings.keys_seeded) {
		log_line("controls: the usual keys were given before, so unbound actions stay as the player left them");
		return;
	}
	if (!memory_read_u32(early_base + INPUT_GLOBAL, &input) || input == 0 || !memory_read_u32(early_base + CURRENT_PROFILE_GLOBAL, &profile) || profile == 0 || !memory_read_u32(input, &vtable) || !memory_read_u32(vtable + INPUT_SLOT_FIND_DEVICE * 4, &find_device) || !memory_read_u32(vtable + INPUT_SLOT_FIND_OBJECT * 4, &find_object)) {
		log_line("controls: the engine's input or the profile can't be read, so no usual keys were given");
		return;
	}
	if (((FindDeviceFunction)(uintptr_t)find_device)((void*)(uintptr_t)input, L"Keyboard", &keyboard) != 0) {
		log_line("controls: no device called Keyboard, so no usual keys were given");
		return;
	}
	int unresolved = 0;
	for (int index = 0; index < CONTROL_ACTION_COUNT; index++) {
		uint32_t object = 0;
		uint8_t existing[BINDING_BYTES];
		if (controls_bound(index)) {
			continue;
		}
		if (((FindObjectFunction)(uintptr_t)find_object)((void*)(uintptr_t)input, keyboard, actions[index].key_name, &object) != 0) {
			log_line("controls: the keyboard has no key called %ls, so %s stays unbound for now (the keyboard's keys follow)", actions[index].key_name, actions[index].action_name);
			log_keyboard((void*)(uintptr_t)input, keyboard);
			unresolved += 1;
			continue;
		}
		if (((DeviceBindingFunction)(early_base + BIND_GET_DEVICE_BINDING))((void*)(early_base + BIND_MANAGER_INSTANCE), keyboard, object, 0, existing)) {
			uint32_t other = 0;
			memcpy(&other, existing + BINDING_COMMAND, 4);
			log_line("controls: %ls already does command %u, so %s stays unbound", actions[index].key_name, other, actions[index].action_name);
			continue;
		}
		// A keyboard key as the game's default profile binds one: no default value, offset or dead zone, scale 1, on from 0.1 up.
		uint32_t binding[BINDING_BYTES / 4];
		float zero = 0.0f;
		float one = 1.0f;
		float on_from = 0.1f;
		float on_to = 99999.0f;
		memset(binding, 0, sizeof(binding));
		binding[BINDING_DEVICE / 4] = keyboard;
		binding[BINDING_OBJECT / 4] = object;
		binding[BINDING_COMMAND / 4] = FIRST_COMMAND + (uint32_t)index;
		memcpy(&binding[BINDING_DEFAULT / 4], &zero, 4);
		memcpy(&binding[BINDING_OFFSET / 4], &zero, 4);
		memcpy(&binding[BINDING_SCALE / 4], &one, 4);
		memcpy(&binding[BINDING_DEAD_ZONE_MIN / 4], &zero, 4);
		memcpy(&binding[BINDING_DEAD_ZONE_MAX / 4], &zero, 4);
		memcpy(&binding[BINDING_DEAD_ZONE_VALUE / 4], &zero, 4);
		memcpy(&binding[BINDING_COMMAND_MIN / 4], &on_from, 4);
		memcpy(&binding[BINDING_COMMAND_MAX / 4], &on_to, 4);
		((SetBindingFunction)(early_base + BIND_SET_BINDING))((void*)(early_base + BIND_MANAGER_INSTANCE), binding, 1);
		seeded += 1;
		log_line("controls: %s gets its usual key, %ls", actions[index].action_name, actions[index].key_name);
	}
	if (seeded > 0) {
		// As the Controls screen does when it closes: the profile copies the bind manager's bindings, then saves.
		((ProfileFunction)(early_base + PROFILE_SET_BINDINGS))((void*)(uintptr_t)profile);
		((ProfileFunction)(early_base + PROFILE_SAVE))((void*)(uintptr_t)profile);
	}
	// A key that couldn't be found by name is tried again by a later build that knows its name; only a key given or genuinely taken counts as done.
	if (unresolved == 0) {
		settings.keys_seeded = 1;
		settings_save();
	}
}
