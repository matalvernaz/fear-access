// hidden.c: what the mod does differently in a hidden test run (hidden.h says what one is and how it is told).

#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define CINTERFACE
#include <windows.h>
#include <d3d9.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "build_108.h"
#include "hidden.h"
#include "log.h"
#include "memory.h"

int hidden_run(void) {
	// Asked from several threads; each would work out the same answer, so nothing is locked.
	static volatile LONG answer = -1;
	if (answer < 0) {
		wchar_t value[4];
		DWORD length = GetEnvironmentVariableW(L"FEAR_ACCESS_HIDDEN_RUN", value, 4);
		answer = length == 1 && value[0] == L'1';
	}
	return (int)answer;
}

// The keys of a hidden run are the key messages the test tool posts to the game's window; the mod's key hooks (game.c) note each one here as the game is given it. A key counts as down from its press to its release, but never for longer than HELD_KEY_LIMIT_MS after its last press or repeat, so a tool that died while holding a key can't leave it down for the rest of the run.
#define HELD_KEY_LIMIT_MS 30000
static volatile LONG key_pressed_at[256];    // when the key's last press or repeat came (never 0 while it's down), 0 while it's up

void hidden_note_key(int virtual_key, int down) {
	if (hidden_run() && virtual_key >= 0 && virtual_key < 256) {
		InterlockedExchange(&key_pressed_at[virtual_key], down ? (LONG)(GetTickCount() | 1) : 0);
	}
}

int hidden_key_down_now(int virtual_key) {
	if (hidden_run()) {
		LONG pressed_at = virtual_key >= 0 && virtual_key < 256 ? key_pressed_at[virtual_key] : 0;
		return pressed_at != 0 && GetTickCount() - (DWORD)pressed_at < HELD_KEY_LIMIT_MS;
	}
	return (GetAsyncKeyState(virtual_key) & 0x8000) != 0;
}

// The rest of this file stands between the game's program (FEAR.exe) and Windows in a hidden run, and only then. FEAR.exe reaches every Windows function through a slot in its import table; writing another function's address into a slot puts that function in between for every call the game makes.

// The slot of one imported function in the game program's import table, or NULL.
static void** import_slot(const char* library, const char* function) {
	BYTE* base = (BYTE*)GetModuleHandleW(NULL);
	const IMAGE_DOS_HEADER* dos_header = (const IMAGE_DOS_HEADER*)base;
	const IMAGE_NT_HEADERS32* nt_headers = (const IMAGE_NT_HEADERS32*)(base + dos_header->e_lfanew);
	IMAGE_DATA_DIRECTORY imports = nt_headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
	if (imports.VirtualAddress == 0) {
		return NULL;
	}
	for (const IMAGE_IMPORT_DESCRIPTOR* descriptor = (const IMAGE_IMPORT_DESCRIPTOR*)(base + imports.VirtualAddress); descriptor->Name != 0; descriptor++) {
		if (_stricmp((const char*)(base + descriptor->Name), library) != 0 || descriptor->OriginalFirstThunk == 0) {
			continue;
		}
		const IMAGE_THUNK_DATA32* names = (const IMAGE_THUNK_DATA32*)(base + descriptor->OriginalFirstThunk);
		void** slots = (void**)(base + descriptor->FirstThunk);
		for (int index = 0; names[index].u1.AddressOfData != 0; index++) {
			if (names[index].u1.Ordinal & IMAGE_ORDINAL_FLAG32) {
				continue;
			}
			const IMAGE_IMPORT_BY_NAME* by_name = (const IMAGE_IMPORT_BY_NAME*)(base + names[index].u1.AddressOfData);
			if (strcmp((const char*)by_name->Name, function) == 0) {
				return &slots[index];
			}
		}
	}
	return NULL;
}

// Writes a function's address into a slot (of an import table, or of a class's table of functions) and gives back what was there. The slot's memory is read-only, so it's opened for the write alone.
static int put_in_slot(void** slot, void* replacement, void** original) {
	DWORD old_protection;
	if (!slot || !VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old_protection)) {
		return 0;
	}
	*original = *slot;
	*slot = replacement;
	VirtualProtect(slot, sizeof(void*), old_protection, &old_protection);
	return 1;
}

// 1. The game's Direct3D device and its resets.
//
// Windows makes no plain Direct3D 9 device on a desktop that isn't the one in use, so a hidden run plays in a copy of the game whose DirectX wrapper (DxWrapper 1.10, setting D3d9to9Ex; tools/drive/hidden_game.py) hands the game a Direct3D 9Ex device instead. That wrapper's Reset passes a display mode along even when the game runs in a window, and Direct3D 9Ex refuses a reset of a window that comes with a display mode (D3DERR_INVALIDCALL; measured on Dec 29 2026 with a test program, with and without the wrapper). The game resets its device a few seconds after making it and crashed on that refusal. So here the device's Reset is answered by the device's own ResetEx with no display mode, which is what a window wants; Direct3D 9Ex keeps every texture and buffer through it.
//
// The way in: FEAR.exe's import of Direct3DCreate9, then CreateDevice of the object it gives, then Reset of the device that gives. The last two are slots in the wrapper's tables of functions, changed in place.

static const GUID device_ex_interface = { 0xb18b10ce, 0x2649, 0x405a, { 0x87, 0x0f, 0x95, 0xf7, 0x77, 0xd4, 0x31, 0x3a } };

typedef IDirect3D9* (WINAPI *CreateDirect3D)(UINT sdk_version);
typedef HRESULT (WINAPI *CreateDevice)(IDirect3D9* direct3d, UINT adapter, D3DDEVTYPE type, HWND window, DWORD behaviour, D3DPRESENT_PARAMETERS* parameters, IDirect3DDevice9** device);
typedef HRESULT (WINAPI *ResetDevice)(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters);
typedef HRESULT (WINAPI *PresentFrame)(IDirect3DDevice9* device, const RECT* source, const RECT* destination, HWND window, const RGNDATA* dirty);

// A wrapper could hand out objects of more than one class; each class has its own table, and each table's own function is remembered beside it.
#define TABLES 4
typedef struct {
	const void* table;
	void* original;
} ChangedTable;

static ChangedTable object_tables[TABLES];
static ChangedTable device_tables[TABLES];
static ChangedTable present_tables[TABLES];
static CreateDirect3D real_create_direct3d;
static volatile LONG reset_count;
static volatile LONG device_count;

static void* original_of(const ChangedTable* tables, const void* table) {
	for (int index = 0; index < TABLES; index++) {
		if (tables[index].table == table) {
			return tables[index].original;
		}
	}
	return NULL;
}

// Puts a function into one slot of an object's table, once for each table.
static int change_table(ChangedTable* tables, const void* table, void** slot, void* replacement) {
	if (*slot == replacement) {
		return 1;
	}
	for (int index = 0; index < TABLES; index++) {
		if (tables[index].table == NULL) {
			void* original = NULL;
			if (!put_in_slot(slot, replacement, &original)) {
				return 0;
			}
			tables[index].original = original;
			tables[index].table = table;
			return 1;
		}
	}
	return 0;
}

static HRESULT WINAPI hidden_reset(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters) {
	ResetDevice real_reset = (ResetDevice)original_of(device_tables, device->lpVtbl);
	IDirect3DDevice9Ex* extended = NULL;
	LONG count = InterlockedIncrement(&reset_count);
	if (parameters && parameters->Windowed && SUCCEEDED(IDirect3DDevice9_QueryInterface(device, &device_ex_interface, (void**)&extended)) && extended) {
		HRESULT result = IDirect3DDevice9Ex_ResetEx(extended, parameters, NULL);
		IDirect3DDevice9Ex_Release(extended);
		if (count <= 20 || FAILED(result)) {
			log_line("hidden: the game reset its Direct3D device (%u by %u, in a window); answered by ResetEx with no display mode: 0x%08lX", parameters->BackBufferWidth, parameters->BackBufferHeight, (unsigned long)result);
		}
		return result;
	}
	HRESULT result = real_reset ? real_reset(device, parameters) : D3DERR_INVALIDCALL;
	if (count <= 20 || FAILED(result)) {
		log_line("hidden: the game reset its Direct3D device (%s); left to the wrapper's own Reset: 0x%08lX", !parameters ? "no settings given" : parameters->Windowed ? "in a window, but the device has no 9Ex side" : "the WHOLE SCREEN", (unsigned long)result);
	}
	return result;
}

// The frame rate.
//
// A game on a desktop nobody sees has nothing to wait for: no frame is ever shown, so it draws as fast as it can. The wrapper's own limit (LimitPerFrameFPS, 60 in GOG's settings) holds the rate by spinning until each frame's time is up, which keeps one processor core busy the whole time (measured on Dec 29 2026: 98% of a core at the main menu). That is heat, fan noise and battery for the person at the computer. So here each frame's Present first sleeps until the frame's time is up: 30 frames a second, unless the test tool asked for another rate (FEAR_ACCESS_HIDDEN_FPS in the game's environment). The wrapper's limit then finds every frame already late and never spins.
#define HIDDEN_FRAMES_PER_SECOND 30
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
static LONGLONG ticks_per_second;
static LONGLONG frame_ticks;    // one frame's time in the performance counter's ticks; 0 for no limit
static int frames_per_second;
static HANDLE frame_timer;      // waits a few milliseconds exactly without raising the whole system's timer rate (Windows 10 1803 and later); NULL where there is none

static void frame_rate_setup(void) {
	wchar_t asked_text[8];
	LARGE_INTEGER frequency;
	DWORD length = GetEnvironmentVariableW(L"FEAR_ACCESS_HIDDEN_FPS", asked_text, 8);
	int asked = length > 0 && length < 8 ? _wtoi(asked_text) : 0;
	frames_per_second = asked >= 5 && asked <= 240 ? asked : HIDDEN_FRAMES_PER_SECOND;
	QueryPerformanceFrequency(&frequency);
	ticks_per_second = frequency.QuadPart;
	frame_ticks = ticks_per_second / frames_per_second;
	frame_timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
}

static void wait_ticks(LONGLONG ticks) {
	LARGE_INTEGER due;
	due.QuadPart = -(ticks * 10000000 / ticks_per_second);    // a time from now, in tenths of a microsecond
	if (frame_timer && due.QuadPart < 0 && SetWaitableTimer(frame_timer, &due, 0, NULL, NULL, FALSE)) {
		WaitForSingleObject(frame_timer, 1000);
		return;
	}
	Sleep((DWORD)(ticks * 1000 / ticks_per_second));
}

static HRESULT WINAPI hidden_present(IDirect3DDevice9* device, const RECT* source, const RECT* destination, HWND window, const RGNDATA* dirty) {
	static LARGE_INTEGER last_frame;
	static int said = 0;
	PresentFrame real_present = (PresentFrame)original_of(present_tables, device->lpVtbl);
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	if (frame_ticks > 0 && last_frame.QuadPart != 0 && now.QuadPart - last_frame.QuadPart < frame_ticks) {
		wait_ticks(frame_ticks - (now.QuadPart - last_frame.QuadPart));
		QueryPerformanceCounter(&now);
	}
	last_frame = now;
	if (!said) {
		said = 1;
		log_line("hidden: frames are held to %d a second, by a sleep before each is presented (%s)", frames_per_second, frame_timer ? "an exact timer" : "Windows' plain Sleep");
	}
	return real_present ? real_present(device, source, destination, window, dirty) : D3DERR_INVALIDCALL;
}

static HRESULT WINAPI hidden_create_device(IDirect3D9* direct3d, UINT adapter, D3DDEVTYPE type, HWND window, DWORD behaviour, D3DPRESENT_PARAMETERS* parameters, IDirect3DDevice9** device) {
	CreateDevice real_create_device = (CreateDevice)original_of(object_tables, direct3d->lpVtbl);
	if (!real_create_device) {
		return D3DERR_INVALIDCALL;
	}
	HRESULT result = real_create_device(direct3d, adapter, type, window, behaviour, parameters, device);
	LONG count = InterlockedIncrement(&device_count);
	int changed = 0;
	int paced = 0;
	if (SUCCEEDED(result) && device && *device) {
		changed = change_table(device_tables, (*device)->lpVtbl, (void**)&(*device)->lpVtbl->Reset, (void*)hidden_reset);
		paced = change_table(present_tables, (*device)->lpVtbl, (void**)&(*device)->lpVtbl->Present, (void*)hidden_present);
	}
	if (count <= 10 || FAILED(result)) {
		log_line("hidden: the game made Direct3D device %ld: 0x%08lX, %u by %u, %s; its resets %s, its frames %s", (long)count, (unsigned long)result, parameters ? parameters->BackBufferWidth : 0, parameters ? parameters->BackBufferHeight : 0, !parameters ? "no settings given" : parameters->Windowed ? "in a window" : "THE WHOLE SCREEN", changed ? "go through this mod" : "are NOT led through this mod", paced ? "are paced by it" : "are NOT paced by it (the game will keep a processor core busy)");
	}
	return result;
}

static IDirect3D9* WINAPI hidden_create_direct3d(UINT sdk_version) {
	IDirect3D9* direct3d = real_create_direct3d(sdk_version);
	if (direct3d && !change_table(object_tables, direct3d->lpVtbl, (void**)&direct3d->lpVtbl->CreateDevice, (void*)hidden_create_device)) {
		log_line("hidden: couldn't get between the game and its Direct3D object, so a reset of its device will fail");
	}
	return direct3d;
}

// 2. What the game's engine changes for the whole Windows session.
//
// As it starts its input, the engine takes away the hotkeys of Sticky Keys, Toggle Keys and Filter Keys (SystemParametersInfoA with the three "set" actions) and hooks the keyboard at low level, to keep the Windows key from leaving the game. It gives the hotkeys back as it closes, so a game that crashes or is ended leaves them off for the person at the computer: that happened once, on Dec 29 2026, and the test tool's guard put them back. A hidden run must change nothing for that person, so here those three "set" calls are answered as done without being made, and the keyboard hook is never installed. (FEAR.exe makes no other SystemParametersInfoA call that sets anything; its import is used in two functions, both read by disassembly.)

static BOOL (WINAPI *real_system_parameters)(UINT action, UINT parameter, PVOID data, UINT flags);
static HHOOK (WINAPI *real_set_hook)(int kind, HOOKPROC procedure, HINSTANCE module, DWORD thread);
static BOOL (WINAPI *real_unhook)(HHOOK hook);
static volatile LONG settings_held_back;
static volatile LONG hooks_held_back;
static int never_installed;    // its address stands in for the hook that is never installed

static BOOL WINAPI hidden_system_parameters(UINT action, UINT parameter, PVOID data, UINT flags) {
	if (action == SPI_SETSTICKYKEYS || action == SPI_SETTOGGLEKEYS || action == SPI_SETFILTERKEYS) {
		if (InterlockedIncrement(&settings_held_back) <= 6) {
			log_line("hidden: the game asked Windows to change %s for the whole session; answered as done, not done", action == SPI_SETSTICKYKEYS ? "Sticky Keys" : action == SPI_SETTOGGLEKEYS ? "Toggle Keys" : "Filter Keys");
		}
		return TRUE;
	}
	return real_system_parameters(action, parameter, data, flags);
}

static HHOOK WINAPI hidden_set_hook(int kind, HOOKPROC procedure, HINSTANCE module, DWORD thread) {
	if (kind == WH_KEYBOARD_LL || kind == WH_MOUSE_LL) {
		if (InterlockedIncrement(&hooks_held_back) <= 4) {
			log_line("hidden: the game asked for a low-level %s hook; not installed", kind == WH_KEYBOARD_LL ? "keyboard" : "mouse");
		}
		return (HHOOK)&never_installed;
	}
	return real_set_hook(kind, procedure, module, thread);
}

static BOOL WINAPI hidden_unhook(HHOOK hook) {
	if (hook == (HHOOK)&never_installed) {
		return TRUE;
	}
	return real_unhook(hook);
}

// 3. The pointer's cage.
//
// ClipCursor works from any desktop: a program on a desktop nobody sees can shut the real pointer into a box, and the pointer jumps into it (measured on Dec 29 2026 with a test program; moving the pointer, reading where it is, and putting in keys or mouse moves are all refused there). The game's own code cages the pointer during play, and so does DirectInput. In a hidden run nobody in this process may, so the function is made to answer "done" at once. The change goes on win32u's NtUserClipCursor, which user32's ClipCursor jumps to, so both ways in are covered; on a Windows without win32u it goes on user32's.
static int close_cage_function(void) {
	static const BYTE answer_done[] = { 0x33, 0xC0, 0x40, 0xC2, 0x04, 0x00 };    // xor eax, eax; inc eax; ret 4
	HMODULE library = GetModuleHandleW(L"win32u.dll");
	BYTE* function = library ? (BYTE*)(void*)GetProcAddress(library, "NtUserClipCursor") : NULL;
	if (!function) {
		library = GetModuleHandleW(L"user32.dll");
		function = library ? (BYTE*)(void*)GetProcAddress(library, "ClipCursor") : NULL;
	}
	DWORD old_protection;
	if (!function || !VirtualProtect(function, sizeof(answer_done), PAGE_EXECUTE_READWRITE, &old_protection)) {
		return 0;
	}
	memcpy(function, answer_done, sizeof(answer_done));
	VirtualProtect(function, sizeof(answer_done), old_protection, &old_protection);
	FlushInstructionCache(GetCurrentProcess(), function, sizeof(answer_done));
	return 1;
}

// 4. The keyboard the game plays from.
//
// Menus take their keys as window messages, and the test tool posts those to the game's window. Play doesn't: walking, Fire, Melee and every other action in the game's Controls list (the mod's own rows too) are read once a frame from the engine's input interface, which answers from the real keyboard and mouse through DirectInput. In a hidden run nobody presses those, and the person at the computer is typing into something else, which must never move the game. So three of that interface's functions are answered here instead; their slots in the interface's table of functions are changed in place, and tools/gen_build_header.py proves the slot numbers from the game's own code:
//   IsDeviceReady         yes, always
//   GetDeviceObjectValue  1 for a control the test holds, and for every other the value it has at rest
//   GetDeviceValues       the same for a row of controls (the Controls screen asks this way for the key to bind)
// At rest a key or button reads 0 and so does a gamepad's hat, but an axis reads one half: the game binds the mouse's two axes to turning with "twice the value, less one", and its Controls screen takes a wheel at "EXACTLY 0.5" as still (the SDK's ProfileMgr.cpp and ScreenConfigure.cpp). The first hidden run in play answered 0 for the mouse's axes, and the view spun to the sky. Which controls are axes is asked of the engine's own descriptions.
// The test holds a control through the test channel (dev.c: "hold" names a keyboard key by its scan code, "holdcommand" every control bound to one of the game's commands), always for a stated time, so a key is let go here whatever becomes of the tool that asked.
// What the real devices say never reaches the game. They are still asked, when they call themselves ready, and what they answer is counted and logged: a run's log then shows whether anything typed on the real desktop gets as far as a game on a hidden one.
// A wrong value at rest is a key held down for the whole run, so it is checked, not trusted: whenever the game's list of bindings changes and the test holds nothing, every binding is read through the game's own function for it, which asks the stand-in, and the log says how many read as pressed. None may.

#define LT_OK 0
#define HELD_VALUE 1.0f
#define MOST_HELD 24
#define LONGEST_HOLD_MS 60000
#define DEVICES_WATCHED 8
#define KEYBOARD_CATEGORY 0
#define NO_CONTROL 0xFFFFFFFFu
#define CONTROLS_WATCHED 512
#define AXIS_CATEGORY 0
#define AXIS_AT_REST 0.5f
#define REAL_LINES_PER_DEVICE 12
#define CONTROLS_LISTED 16
#define REST_CHECKS 8
#define REST_LINES_PER_CHECK 12

typedef uint32_t (__attribute__((thiscall)) *DeviceReady)(void* input, uint32_t device, uint8_t* ready);
typedef uint32_t (__attribute__((thiscall)) *ObjectValue)(void* input, uint32_t device, uint32_t object, float* value);
typedef uint32_t (__attribute__((thiscall)) *DeviceValues)(void* input, uint32_t device, uint32_t first, uint32_t count, float* values);
typedef uint32_t (__attribute__((thiscall)) *DeviceDescription)(void* input, uint32_t device, void* description);
typedef uint32_t (__attribute__((thiscall)) *ObjectDescription)(void* input, uint32_t device, uint32_t object, void* description);
typedef float (__attribute__((thiscall)) *BindingValue)(void* bind_manager, const void* binding, uint32_t default_when_disabled);

typedef struct {
	int used;
	uint32_t device;
	uint32_t object;
	DWORD until;
} HeldControl;

// What a real device said, for the log alone.
typedef struct {
	int ready;          // -1 until it has been asked
	int ready_lines;
	LONG asked;
	LONG not_zero;
} RealDevice;

static volatile uintptr_t game_code;    // GameClient.dll's base, once the mod has found it
static void* engine_input;              // the engine's input interface
static DeviceReady real_device_ready;
static ObjectValue real_object_value;
static DeviceValues real_device_values;
static int input_in;
static int input_failed;
static HeldControl held[MOST_HELD];
static uint32_t keyboard_device = NO_CONTROL;
static uint32_t key_objects[256];       // the keyboard's control for each scan code, or NO_CONTROL
static int keyboard_read;
static RealDevice real_devices[DEVICES_WATCHED];
static uint8_t is_axis[DEVICES_WATCHED][CONTROLS_WATCHED];
static int axes_read[DEVICES_WATCHED];

static void** input_table(void) {
	return *(void***)engine_input;
}

// The names the engine gives a device and one of its controls, for the log. The engine's descriptions begin with two names of 261 wide characters, the internal one and the one shown.
static void device_name(uint32_t device, wchar_t* out, size_t capacity) {
	static uint8_t description[ENGINE_DEVICE_DESCRIPTION_BYTES];
	memset(description, 0, sizeof(description));
	if (((DeviceDescription)input_table()[INPUT_SLOT_DEVICE_DESCRIPTION])(engine_input, device, description) != LT_OK) {
		_snwprintf(out, capacity, L"device %u", (unsigned)device);
	} else {
		memset(description + (ENGINE_DESCRIPTION_NAME_CHARACTERS - 1) * 2, 0, 2);
		_snwprintf(out, capacity, L"%ls", (const wchar_t*)description);
	}
	out[capacity - 1] = L'\0';
}

static void control_name(uint32_t device, uint32_t object, wchar_t* out, size_t capacity) {
	static uint8_t description[ENGINE_OBJECT_DESCRIPTION_BYTES];
	memset(description, 0, sizeof(description));
	if (((ObjectDescription)input_table()[INPUT_SLOT_OBJECT_DESCRIPTION])(engine_input, device, object, description) != LT_OK) {
		_snwprintf(out, capacity, L"control %u", (unsigned)object);
	} else {
		memset(description + ENGINE_DESCRIPTION_DISPLAY_NAME + (ENGINE_DESCRIPTION_NAME_CHARACTERS - 1) * 2, 0, 2);
		_snwprintf(out, capacity, L"%ls", (const wchar_t*)(description + ENGINE_DESCRIPTION_DISPLAY_NAME));
	}
	out[capacity - 1] = L'\0';
}

// What a control reads when nobody touches it: one half for an axis, nothing for all else. Each device's controls are asked about once.
static float value_at_rest(uint32_t device, uint32_t object) {
	static uint8_t description[ENGINE_OBJECT_DESCRIPTION_BYTES];
	if (device >= DEVICES_WATCHED || object >= CONTROLS_WATCHED) {
		return 0.0f;
	}
	if (!axes_read[device]) {
		int axes = 0;
		uint32_t controls = 0;
		axes_read[device] = 1;
		for (; controls < CONTROLS_WATCHED; controls++) {
			uint32_t category = NO_CONTROL;
			memset(description, 0, sizeof(description));
			if (((ObjectDescription)input_table()[INPUT_SLOT_OBJECT_DESCRIPTION])(engine_input, device, controls, description) != LT_OK) {
				break;
			}
			memcpy(&category, description + ENGINE_DESCRIPTION_CATEGORY, 4);
			is_axis[device][controls] = category == AXIS_CATEGORY;
			axes += category == AXIS_CATEGORY;
		}
		wchar_t name[64];
		device_name(device, name, 64);
		log_line("hidden: the test's stand-in for the engine's device %u (%ls) has %u controls, %d of them axes (an axis rests at one half, all else at nothing)", (unsigned)device, name, (unsigned)controls, axes);
		for (uint32_t listed = 0; listed < controls && controls <= CONTROLS_LISTED; listed++) {
			static const char* const kinds[] = { "an axis", "a button", "a hat", "a rumble motor" };
			uint32_t category = NO_CONTROL;
			wchar_t control[64];
			memset(description, 0, sizeof(description));
			if (((ObjectDescription)input_table()[INPUT_SLOT_OBJECT_DESCRIPTION])(engine_input, device, listed, description) == LT_OK) {
				memcpy(&category, description + ENGINE_DESCRIPTION_CATEGORY, 4);
			}
			control_name(device, listed, control, 64);
			log_line("hidden:   control %u of the %ls: \"%ls\", %s", (unsigned)listed, name, control, category < 4 ? kinds[category] : "of no known kind");
		}
	}
	return is_axis[device][object] ? AXIS_AT_REST : 0.0f;
}

static int held_now(uint32_t device, uint32_t object) {
	DWORD now = GetTickCount();
	for (int index = 0; index < MOST_HELD; index++) {
		if (held[index].used && held[index].device == device && held[index].object == object) {
			return (LONG)(held[index].until - now) > 0;
		}
	}
	return 0;
}

// Holds a control for a time, or lets go of it (no time at all). Returns 1 if it is held now.
static int hold_control(uint32_t device, uint32_t object, uint32_t milliseconds) {
	DWORD now = GetTickCount();
	int place = -1;
	for (int index = 0; index < MOST_HELD; index++) {
		if (held[index].used && held[index].device == device && held[index].object == object) {
			place = index;
			break;
		}
		if (place < 0 && (!held[index].used || (LONG)(held[index].until - now) <= 0)) {
			place = index;
		}
	}
	if (place < 0) {
		return 0;
	}
	if (milliseconds == 0) {
		if (held[place].used && held[place].device == device && held[place].object == object) {
			held[place].used = 0;
		}
		return 0;
	}
	held[place].used = 1;
	held[place].device = device;
	held[place].object = object;
	held[place].until = now + (milliseconds > LONGEST_HOLD_MS ? LONGEST_HOLD_MS : milliseconds);
	return 1;
}

// Which of the engine's devices is the keyboard, and which of its controls each scan code is. A control's description carries its code; for a keyboard that is the key's scan code as DirectInput has it (0x11 for W, 0xC8 for the Up arrow).
static void read_keyboard(void) {
	static uint8_t description[ENGINE_OBJECT_DESCRIPTION_BYTES];
	int keys = 0;
	if (keyboard_read || !engine_input) {
		return;
	}
	keyboard_read = 1;
	for (int code = 0; code < 256; code++) {
		key_objects[code] = NO_CONTROL;
	}
	for (uint32_t device = 0; device < DEVICES_WATCHED && keyboard_device == NO_CONTROL; device++) {
		uint32_t category = NO_CONTROL;
		memset(description, 0, sizeof(description));
		if (((DeviceDescription)input_table()[INPUT_SLOT_DEVICE_DESCRIPTION])(engine_input, device, description) != LT_OK) {
			break;
		}
		memcpy(&category, description + ENGINE_DESCRIPTION_CATEGORY, 4);
		if (category == KEYBOARD_CATEGORY) {
			keyboard_device = device;
		}
	}
	if (keyboard_device == NO_CONTROL) {
		log_line("hidden: the engine lists no keyboard, so the test can't hold a key by its scan code");
		return;
	}
	for (uint32_t object = 0; object < 512; object++) {
		uint32_t code = NO_CONTROL;
		memset(description, 0, sizeof(description));
		if (((ObjectDescription)input_table()[INPUT_SLOT_OBJECT_DESCRIPTION])(engine_input, keyboard_device, object, description) != LT_OK) {
			break;
		}
		memcpy(&code, description + ENGINE_OBJECT_CONTROL_CODE, 4);
		if (code < 256 && key_objects[code] == NO_CONTROL) {
			key_objects[code] = object;
			keys++;
		}
	}
	log_line("hidden: the test's keyboard stands for the engine's device %u, with %d keys", (unsigned)keyboard_device, keys);
}

static void note_real_ready(uint32_t device, uint32_t result, uint8_t ready) {
	if (device >= DEVICES_WATCHED) {
		return;
	}
	int ready_now = result == LT_OK && ready != 0;
	if (real_devices[device].ready != ready_now && real_devices[device].ready_lines < 6) {
		wchar_t name[64];
		real_devices[device].ready_lines++;
		device_name(device, name, 64);
		log_line("hidden: the real %ls (the engine's device %u) %s on this desktop (the engine's answer %lu, ready %u); the game is told the test's is ready and hears nothing of the real one", name, (unsigned)device, ready_now ? "CALLS ITSELF READY" : "is not ready", (unsigned long)result, (unsigned)ready);
	}
	real_devices[device].ready = ready_now;
}

static void note_real_value(uint32_t device, uint32_t object, float value) {
	InterlockedIncrement(&real_devices[device].asked);
	if (fabsf(value) < 0.001f) {
		return;
	}
	LONG count = InterlockedIncrement(&real_devices[device].not_zero);
	if (count <= REAL_LINES_PER_DEVICE) {
		wchar_t device_text[64];
		wchar_t control_text[64];
		device_name(device, device_text, 64);
		control_name(device, object, control_text, 64);
		log_line("hidden: THE REAL %ls's \"%ls\" reads %.3f in this game, which runs on a desktop nobody sees; the game is told nothing of it (answer %ld of this kind%s)", device_text, control_text, value, (long)count, count == REAL_LINES_PER_DEVICE ? "; later ones are only counted" : "");
	}
}

static uint32_t __attribute__((thiscall)) test_device_ready(void* input, uint32_t device, uint8_t* ready) {
	uint8_t real_ready = 0;
	uint32_t result = real_device_ready(input, device, &real_ready);
	note_real_ready(device, result, real_ready);
	if (ready) {
		*ready = 1;
	}
	return LT_OK;
}

static uint32_t __attribute__((thiscall)) test_object_value(void* input, uint32_t device, uint32_t object, float* value) {
	if (device < DEVICES_WATCHED && real_devices[device].ready == 1) {
		float real_value = 0.0f;
		if (real_object_value(input, device, object, &real_value) == LT_OK) {
			note_real_value(device, object, real_value);
		}
	}
	if (value) {
		*value = held_now(device, object) ? HELD_VALUE : value_at_rest(device, object);
	}
	return LT_OK;
}

static uint32_t __attribute__((thiscall)) test_device_values(void* input, uint32_t device, uint32_t first, uint32_t count, float* values) {
	if (!values || count > 4096) {
		// Nothing can be handed over this way; the engine's own refusal is the answer.
		return real_device_values(input, device, first, count, NULL);
	}
	for (uint32_t index = 0; index < count; index++) {
		values[index] = held_now(device, first + index) ? HELD_VALUE : value_at_rest(device, first + index);
	}
	return LT_OK;
}

static int anything_held(void) {
	DWORD now = GetTickCount();
	for (int index = 0; index < MOST_HELD; index++) {
		if (held[index].used && (LONG)(held[index].until - now) > 0) {
			return 1;
		}
	}
	return 0;
}

// With the test holding nothing, no binding of the game's may read as pressed. Asked again whenever the game's list of bindings is another one (a profile loaded, a key changed in Controls), a few times a run at most.
static void check_rest(void) {
	static uint32_t checked_first;
	static uint32_t checked_last;
	static int checks;
	uint32_t first = 0;
	uint32_t last = 0;
	uintptr_t manager = game_code + BIND_MANAGER_INSTANCE;
	if (checks >= REST_CHECKS || !memory_read_u32(manager + BIND_BINDINGS_FIRST, &first) || !memory_read_u32(manager + BIND_BINDINGS_LAST, &last) || first == 0 || last <= first || (last - first) % BINDING_BYTES != 0) {
		return;
	}
	if ((first == checked_first && last == checked_last) || anything_held()) {
		return;
	}
	checked_first = first;
	checked_last = last;
	checks++;
	int bindings = 0;
	int pressed = 0;
	for (uint32_t binding = first; binding < last; binding += BINDING_BYTES) {
		uint32_t device = 0;
		uint32_t object = 0;
		uint32_t command = 0;
		float minimum = 0.0f;
		float maximum = 0.0f;
		if (!memory_read_u32(binding + BINDING_DEVICE, &device) || !memory_read_u32(binding + BINDING_OBJECT, &object) || !memory_read_u32(binding + BINDING_COMMAND, &command) || !memory_read(binding + BINDING_COMMAND_MIN, &minimum, 4) || !memory_read(binding + BINDING_COMMAND_MAX, &maximum, 4)) {
			continue;
		}
		bindings++;
		float value = ((BindingValue)(game_code + BIND_GET_VALUE))((void*)manager, (const void*)(uintptr_t)binding, 0);
		if (value >= minimum && value <= maximum) {
			pressed++;
			if (pressed <= REST_LINES_PER_CHECK) {
				wchar_t device_text[64];
				wchar_t control_text[64];
				device_name(device, device_text, 64);
				control_name(device, object, control_text, 64);
				log_line("hidden: PRESSED AT REST: the %ls's \"%ls\" (device %u, control %u) is answered %.2f with nothing held, and the game reads that as %.2f for its command %u, which is on from %.2f to %.2f", device_text, control_text, (unsigned)device, (unsigned)object, value_at_rest(device, object), value, (unsigned)command, minimum, maximum);
			}
		}
	}
	log_line("hidden: with the test holding nothing, %d of the game's %d bindings read as pressed%s", pressed, bindings, pressed ? " (EACH OF THOSE ACTS ALL THROUGH THE RUN)" : " (as it must be)");
}

// On the game's own thread, at the first frame after the game's code is found: the engine's input interface is reached through the bind manager's own pointer to it.
static void input_install(void) {
	uint32_t input = 0;
	uint32_t other = 0;
	uint32_t table = 0;
	void* was = NULL;
	if (game_code == 0 || !memory_read_u32(game_code + BIND_INPUT_GLOBAL, &input) || input == 0 || !memory_read_u32(input, &table) || table == 0) {
		return;    // the game hasn't been handed the interface yet
	}
	void** slots = (void**)(uintptr_t)table;
	engine_input = (void*)(uintptr_t)input;
	for (int device = 0; device < DEVICES_WATCHED; device++) {
		real_devices[device].ready = -1;
	}
	int ready_in = put_in_slot(&slots[INPUT_SLOT_DEVICE_READY], (void*)test_device_ready, (void**)&real_device_ready);
	int value_in = ready_in && put_in_slot(&slots[INPUT_SLOT_OBJECT_VALUE], (void*)test_object_value, (void**)&real_object_value);
	int values_in = value_in && put_in_slot(&slots[INPUT_SLOT_DEVICE_VALUES], (void*)test_device_values, (void**)&real_device_values);
	if (!values_in) {
		// All three or none: what went in comes out again.
		if (value_in) {
			put_in_slot(&slots[INPUT_SLOT_OBJECT_VALUE], (void*)real_object_value, &was);
		}
		if (ready_in) {
			put_in_slot(&slots[INPUT_SLOT_DEVICE_READY], (void*)real_device_ready, &was);
		}
		input_failed = 1;
		log_line("hidden: COULDN'T put the test's keyboard in place of the real devices, so the game's actions are read from the REAL keyboard and mouse as far as they reach this desktop, and the test can't hold a key");
		return;
	}
	input_in = 1;
	if (memory_read_u32(game_code + INPUT_GLOBAL, &other) && other != input) {
		log_line("hidden: the game holds two different input interfaces (%08lX and %08lX); only the first, which its key bindings are read from, is the test's", (unsigned long)input, (unsigned long)other);
	}
	log_line("hidden: the game's actions are read from the test's keyboard, never from the real devices (the engine's input interface at %08lX)", (unsigned long)input);
	read_keyboard();
}

void hidden_game_code(uintptr_t game_client_base) {
	if (hidden_run()) {
		game_code = game_client_base;
	}
}

void hidden_frame(void) {
	static DWORD summary_at = 0;
	static LONG summed = -1;
	static int summaries = 0;
	if (!hidden_run()) {
		return;
	}
	if (!input_in && !input_failed) {
		input_install();
	}
	if (!input_in) {
		return;
	}
	check_rest();

	// Every half minute in which a real device was asked: how often, and how often its answer wasn't zero.
	DWORD now = GetTickCount();
	if (now - summary_at >= 30000 && summaries < 60) {
		LONG asked = 0;
		char text[400];
		int length = 0;
		text[0] = '\0';
		summary_at = now;
		for (uint32_t device = 0; device < DEVICES_WATCHED; device++) {
			if (real_devices[device].ready < 0) {
				continue;
			}
			wchar_t name[64];
			device_name(device, name, 64);
			asked += real_devices[device].asked;
			int wrote = _snprintf(text + length, sizeof(text) - (size_t)length - 1, "%s%ls %s, asked %ld times, %ld answers not zero", length ? "; " : "", name, real_devices[device].ready == 1 ? "ready" : "not ready", (long)real_devices[device].asked, (long)real_devices[device].not_zero);
			if (wrote < 0 || length + wrote >= (int)sizeof(text) - 1) {
				break;
			}
			length += wrote;
		}
		text[sizeof(text) - 1] = '\0';
		if (text[0] && asked != summed) {
			summed = asked;
			summaries++;
			log_line("hidden: the real devices so far: %s", text);
		}
	}
}

int hidden_hold_key(uint32_t scan_code, uint32_t milliseconds) {
	if (!hidden_run() || !input_in) {
		return 0;
	}
	read_keyboard();
	if (scan_code >= 256 || keyboard_device == NO_CONTROL || key_objects[scan_code] == NO_CONTROL) {
		return 0;
	}
	return hold_control(keyboard_device, key_objects[scan_code], milliseconds);
}

int hidden_hold_command(uint32_t command, uint32_t milliseconds) {
	uint32_t first = 0;
	uint32_t last = 0;
	int count = 0;
	if (!hidden_run() || !input_in || game_code == 0) {
		return 0;
	}
	uintptr_t manager = game_code + BIND_MANAGER_INSTANCE;
	if (!memory_read_u32(manager + BIND_BINDINGS_FIRST, &first) || !memory_read_u32(manager + BIND_BINDINGS_LAST, &last) || first == 0 || last < first || (last - first) % BINDING_BYTES != 0) {
		return 0;
	}
	for (uint32_t binding = first; binding < last; binding += BINDING_BYTES) {
		uint32_t bound_command = 0;
		uint32_t device = 0;
		uint32_t object = 0;
		if (memory_read_u32(binding + BINDING_COMMAND, &bound_command) && bound_command == command && memory_read_u32(binding + BINDING_DEVICE, &device) && memory_read_u32(binding + BINDING_OBJECT, &object)) {
			count += hold_control(device, object, milliseconds) || milliseconds == 0;
		}
	}
	return count;
}

void hidden_release_keys(void) {
	for (int index = 0; index < MOST_HELD; index++) {
		held[index].used = 0;
	}
}

static int direct3d_in, settings_in, hook_in, unhook_in, cage_in;

void hidden_early_install(void) {
	if (!hidden_run()) {
		return;
	}
	frame_rate_setup();
	direct3d_in = put_in_slot(import_slot("d3d9.dll", "Direct3DCreate9"), (void*)hidden_create_direct3d, (void**)&real_create_direct3d);
	settings_in = put_in_slot(import_slot("USER32.dll", "SystemParametersInfoA"), (void*)hidden_system_parameters, (void**)&real_system_parameters);

	// Both or neither: a hook this file didn't hold back must not meet this file's answer when it's taken out.
	void** set_hook = import_slot("USER32.dll", "SetWindowsHookExA");
	void** unhook = import_slot("USER32.dll", "UnhookWindowsHookEx");
	if (set_hook && unhook) {
		unhook_in = put_in_slot(unhook, (void*)hidden_unhook, (void**)&real_unhook);
		hook_in = unhook_in && put_in_slot(set_hook, (void*)hidden_set_hook, (void**)&real_set_hook);
	}
	cage_in = close_cage_function();
}

void hidden_report(void) {
	if (!hidden_run()) {
		return;
	}
	log_line("hidden: between the game and Windows: Direct3D's start %s, the session's keyboard helpers %s, the low-level keyboard hook %s, the pointer's cage %s", direct3d_in ? "yes" : "NO (a reset of the device will fail)", settings_in ? "yes" : "NO (the game can switch off the hotkeys of Sticky Keys, Toggle Keys and Filter Keys)", hook_in && unhook_in ? "yes" : "NO (the game can hook the keyboard)", cage_in ? "yes" : "NO (THE GAME CAN CAGE THE REAL POINTER)");
}
