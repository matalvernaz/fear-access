// engine.c makes the mod's few calls into the game engine (ILTClient, g_pLTClient in GameClient.dll): GetObjectPos (virtual slot 8), IntersectSegment (slot 53), GetClientObject (a function pointer kept in the object at 0x84), the game's console variables (slots 67, 69 and 70), and the sound manager SoundMgr() hands out (slot 18) for the mod's cues. Every slot and structure offset is checked against patch 1.08 by tools/gen_build_header.py; the calls themselves can't be guarded the way memory reads are, so they're only made on the game thread, with handles read in the same frame.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

#include "build_108.h"
#include "engine.h"
#include "log.h"
#include "memory.h"

typedef uint32_t (__attribute__((thiscall)) *GetObjectPosFunction)(void* client, uint32_t object, float* position);
typedef _Bool (__attribute__((thiscall)) *IntersectSegmentFunction)(void* client, const void* query, void* info);
typedef uint32_t (*GetClientObjectFunction)(void);
typedef uint32_t (__attribute__((thiscall)) *GetMainWorldModelFunction)(void* client);
typedef uint32_t (__attribute__((thiscall)) *GetConsoleVariableFunction)(void* client, const char* name);
typedef float (__attribute__((thiscall)) *GetConsoleVariableFloatFunction)(void* client, uint32_t variable);
typedef uint32_t (__attribute__((thiscall)) *SetConsoleVariableFloatFunction)(void* client, const char* name, float value);
typedef void (__attribute__((thiscall)) *PauseGameFunction)(void* shell, uint32_t pause, uint32_t pause_sound);
typedef _Bool (*IsMultiplayerFunction)(void);
typedef uint32_t (__attribute__((thiscall)) *GetObjectFlagsFunction)(void* common, uint32_t object, uint32_t type, uint32_t* flags);
typedef _Bool (__attribute__((thiscall)) *PickupNameFunction)(void* pickup, wchar_t* name, uint32_t capacity);

static uintptr_t game_client = 0;
static uintptr_t client = 0;
static GetObjectPosFunction get_object_pos = NULL;
static IntersectSegmentFunction intersect_segment = NULL;
static GetClientObjectFunction get_client_object = NULL;
static int checked = 0;

static int code_address(uintptr_t address) {
	HMODULE module = NULL;
	return address != 0 && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)address, &module) && module != NULL;
}

void engine_install(uintptr_t game_client_base) {
	game_client = game_client_base;
}

int engine_ready(void) {
	uint32_t object = 0;
	uint32_t vtable = 0;
	uint32_t position_function = 0;
	uint32_t intersect_function = 0;
	uint32_t client_object_function = 0;
	if (checked != 0) {
		return checked > 0;
	}
	if (game_client == 0 || !memory_read_u32(game_client + LTCLIENT_GLOBAL, &object) || object == 0) {
		return 0;
	}
	if (!memory_read_u32(object, &vtable) || !memory_read_u32(vtable + LTCLIENT_SLOT_GET_OBJECT_POS * 4, &position_function) || !memory_read_u32(vtable + LTCLIENT_SLOT_INTERSECT_SEGMENT * 4, &intersect_function) || !memory_read_u32(object + LTCLIENT_GET_CLIENT_OBJECT, &client_object_function) || !code_address(position_function) || !code_address(intersect_function) || !code_address(client_object_function)) {
		checked = -1;
		log_line("engine: its functions aren't where patch 1.08 keeps them, so getting around is off");
		return 0;
	}
	client = object;
	get_object_pos = (GetObjectPosFunction)(uintptr_t)position_function;
	intersect_segment = (IntersectSegmentFunction)(uintptr_t)intersect_function;
	get_client_object = (GetClientObjectFunction)(uintptr_t)client_object_function;
	checked = 1;
	log_line("engine: ready (client %p, GetObjectPos %p, IntersectSegment %p, GetClientObject %p)", (void*)client, (void*)(uintptr_t)position_function, (void*)(uintptr_t)intersect_function, (void*)(uintptr_t)client_object_function);
	return 1;
}

int engine_object_position(uint32_t object, float* position) {
	if (object == 0 || !engine_ready()) {
		return 0;
	}
	return get_object_pos((void*)client, object, position) == 0;
}

int engine_object_user_flags(uint32_t object, uint32_t* flags) {
	uint32_t common = 0;
	uint32_t vtable = 0;
	uint32_t function = 0;
	*flags = 0;
	if (object == 0 || game_client == 0 || !memory_read_u32(game_client + COMMON_LT_GLOBAL, &common) || common == 0 || !memory_read_u32(common, &vtable) || !memory_read_u32(vtable + COMMON_SLOT_GET_OBJECT_FLAGS * 4, &function) || !code_address(function)) {
		return 0;
	}
	return ((GetObjectFlagsFunction)(uintptr_t)function)((void*)(uintptr_t)common, object, OBJECT_FLAGS_USER, flags) == 0;
}

int engine_pickup_name(uintptr_t pickup_effect, wchar_t* name, uint32_t capacity) {
	uintptr_t function = game_client + PICKUP_GET_NAME;
	if (capacity == 0) {
		return 0;
	}
	name[0] = 0;
	if (game_client == 0 || pickup_effect == 0 || !code_address(function)) {
		return 0;
	}
	if (!((PickupNameFunction)function)((void*)pickup_effect, name, capacity)) {
		name[0] = 0;
		return 0;
	}
	name[capacity - 1] = 0;
	return name[0] != 0;
}

uint32_t engine_client_object(void) {
	if (!engine_ready()) {
		return 0;
	}
	return get_client_object();
}

uint32_t engine_main_world(void) {
	static uint32_t logged = 0;
	uint32_t vtable = 0;
	uint32_t function = 0;
	if (!engine_ready() || !memory_read_u32(client, &vtable) || !memory_read_u32(vtable + LTCLIENT_SLOT_MAIN_WORLD_MODEL * 4, &function) || !code_address(function)) {
		return 0;
	}
	uint32_t world = ((GetMainWorldModelFunction)(uintptr_t)function)((void*)client);
	if (world != logged) {
		logged = world;
		log_line("engine: the level's own geometry is object %08X", world);
	}
	return world;
}

// One of ILTClient's virtual functions, checked to point into a loaded module.
static uintptr_t client_slot(int slot) {
	uint32_t vtable = 0;
	uint32_t function = 0;
	if (!engine_ready() || !memory_read_u32(client, &vtable) || !memory_read_u32(vtable + (uint32_t)slot * 4, &function) || !code_address(function)) {
		return 0;
	}
	return function;
}

int engine_console_float(const char* name, float* value) {
	uintptr_t find = client_slot(LTCLIENT_SLOT_GET_CONSOLE_VARIABLE);
	uintptr_t read = client_slot(LTCLIENT_SLOT_GET_CONSOLE_FLOAT);
	if (find == 0 || read == 0) {
		return 0;
	}
	uint32_t variable = ((GetConsoleVariableFunction)find)((void*)client, name);
	if (variable == 0) {
		return 0;
	}
	*value = ((GetConsoleVariableFloatFunction)read)((void*)client, variable);
	return 1;
}

int engine_set_console_float(const char* name, float value) {
	uintptr_t set = client_slot(LTCLIENT_SLOT_SET_CONSOLE_FLOAT);
	return set != 0 && ((SetConsoleVariableFloatFunction)set)((void*)client, name, value) == 0;
}

int engine_intersect(const float* from, const float* to, uint32_t flags, EngineObjectFilter filter, void* user, float* hit, uint32_t* object) {
	// IntersectQuery and IntersectInfo, laid out as the game's own crosshair ray fills them (CTargetMgr::CheckForIntersect): the filter goes where the game puts its own, with its data beside it.
	uint8_t query[INTERSECT_QUERY_BYTES];
	uint8_t info[INTERSECT_INFO_BYTES];
	if (!engine_ready()) {
		return 0;
	}
	memset(query, 0, sizeof(query));
	memset(info, 0, sizeof(info));
	memcpy(query + QUERY_FROM, from, 12);
	memcpy(query + QUERY_TO, to, 12);
	memcpy(query + QUERY_FLAGS, &flags, 4);
	if (filter) {
		uint32_t filter_address = (uint32_t)(uintptr_t)filter;
		uint32_t user_address = (uint32_t)(uintptr_t)user;
		memcpy(query + QUERY_HIT_FILTER, &filter_address, 4);
		memcpy(query + QUERY_HIT_FILTER_DATA, &user_address, 4);
	}
	if (!intersect_segment((void*)client, query, info)) {
		return 0;
	}
	memcpy(hit, info + INFO_POINT, 12);
	memcpy(object, info + INFO_OBJECT, 4);
	return 1;
}

static uintptr_t client_shell(void) {
	uint32_t shell = 0;
	if (game_client == 0 || !memory_read_u32(game_client + CLIENT_SHELL_GLOBAL, &shell)) {
		return 0;
	}
	return shell;
}

int engine_game_paused(void) {
	uintptr_t shell = client_shell();
	uint8_t paused = 0;
	return shell != 0 && memory_read_u8(shell + SHELL_GAME_PAUSED, &paused) && paused != 0;
}

int engine_pause_game(int pause) {
	uintptr_t shell = client_shell();
	uint32_t vtable = 0;
	uint32_t function = 0;
	if (shell == 0 || !memory_read_u32(shell, &vtable) || vtable != game_client + CLIENT_SHELL_VTABLE || !memory_read_u32(vtable + SHELL_SLOT_PAUSE_GAME * 4, &function) || !code_address(function)) {
		log_line("engine: can't pause the game (the client shell isn't where patch 1.08 keeps it)");
		return 0;
	}
	((PauseGameFunction)(uintptr_t)function)((void*)shell, pause ? 1u : 0u, pause ? 1u : 0u);
	return 1;
}

int engine_multiplayer(void) {
	uintptr_t function = game_client + MULTIPLAYER_CHECK;
	if (game_client == 0 || !code_address(function)) {
		return 0;
	}
	return ((IsMultiplayerFunction)function)() ? 1 : 0;
}

// The engine's sound manager, as the game's own CClientSoundMgr::PlaySound fetches it (g_pLTClient's SoundMgr(), slot 18), with the slot asked for checked to point into a loaded module.
typedef uintptr_t (__attribute__((thiscall)) *SoundManagerFunction)(void* client);
typedef uint32_t (__attribute__((thiscall)) *PlaySoundFunction)(void* manager, void* info, uint32_t* handle);
typedef uint32_t (__attribute__((thiscall)) *KillSoundFunction)(void* manager, uint32_t handle);
typedef uint32_t (__attribute__((thiscall)) *SetSoundVolumeFunction)(void* manager, uint32_t handle, uint32_t volume, float fade_seconds);
typedef uint32_t (__attribute__((thiscall)) *SetSoundPositionFunction)(void* manager, uint32_t handle, const float* position, uint32_t teleport);
typedef uint32_t (__attribute__((thiscall)) *GetSoundDurationFunction)(void* manager, uint32_t handle, float* seconds);

static uintptr_t sound_slot(int slot, uintptr_t* manager) {
	uint32_t vtable = 0;
	uint32_t function = 0;
	uint32_t manager_function = 0;
	*manager = 0;
	if (!engine_ready() || !memory_read_u32(client, &vtable) || !memory_read_u32(vtable + LTCLIENT_SLOT_SOUND_MANAGER * 4, &manager_function) || !code_address(manager_function)) {
		return 0;
	}
	*manager = ((SoundManagerFunction)(uintptr_t)manager_function)((void*)client);
	if (*manager == 0 || !memory_read_u32(*manager, &vtable) || !memory_read_u32(vtable + (uint32_t)slot * 4, &function) || !code_address(function)) {
		return 0;
	}
	return function;
}

int engine_sound_play(void* info, uint32_t* handle, uint32_t* result) {
	uintptr_t manager = 0;
	uintptr_t function = sound_slot(SOUND_SLOT_PLAY, &manager);
	*handle = 0;
	*result = 0xFFFFFFFFu;
	if (function == 0) {
		return 0;
	}
	*result = ((PlaySoundFunction)function)((void*)manager, info, handle);
	return *result == 0;
}

int engine_sound_kill(uint32_t handle) {
	uintptr_t manager = 0;
	uintptr_t function = handle == 0 ? 0 : sound_slot(SOUND_SLOT_KILL, &manager);
	return function != 0 && ((KillSoundFunction)function)((void*)manager, handle) == 0;
}

int engine_sound_volume(uint32_t handle, int volume, float fade_seconds) {
	uintptr_t manager = 0;
	uintptr_t function = handle == 0 ? 0 : sound_slot(SOUND_SLOT_SET_VOLUME, &manager);
	uint32_t level = volume < 0 ? 0u : (volume > 100 ? 100u : (uint32_t)volume);
	return function != 0 && ((SetSoundVolumeFunction)function)((void*)manager, handle, level, fade_seconds) == 0;
}

// Moved as a teleport, so the engine gives the move no speed (and no Doppler shift): the mod's constant sounds follow the listener, they don't fly.
int engine_sound_position(uint32_t handle, const float* position) {
	uintptr_t manager = 0;
	uintptr_t function = handle == 0 ? 0 : sound_slot(SOUND_SLOT_SET_POSITION, &manager);
	return function != 0 && ((SetSoundPositionFunction)function)((void*)manager, handle, position, 1) == 0;
}

int engine_sound_duration(uint32_t handle, float* seconds) {
	uintptr_t manager = 0;
	uintptr_t function = handle == 0 ? 0 : sound_slot(SOUND_SLOT_DURATION, &manager);
	*seconds = -1.0f;
	return function != 0 && ((GetSoundDurationFunction)function)((void*)manager, handle, seconds) == 0;
}

int engine_keep_game_keys_off(void) {
	uint8_t enabled = 0;
	uint8_t off = 0;
	uintptr_t flag = game_client + BIND_MANAGER_INSTANCE + BIND_INPUT_ENABLED;
	if (game_client == 0 || !memory_read_u8(flag, &enabled) || !enabled) {
		return 0;
	}
	return memory_write(flag, &off, 1);
}
