// plugin.c is where F.E.A.R. Access starts: DxWrapper or EchoPatch loads this .asi (from the game folder, its scripts folder or EchoPatch's plugins folder), and it waits for the game code (GameClient.dll) to load, checks it's a version we know, and switches on the menu reader and the readers for play.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdint.h>
#include <wchar.h>

#include "build_108.h"
#include "controls.h"
#include "game.h"
#include "hidden.h"
#include "log.h"
#include "menus.h"
#include "options.h"
#include "settings.h"
#include "speech.h"

// The words after the number are what the setup shows a person about this build (tools/make_installer.py cuts them out of the plugin: the number, a blank and one pair of brackets with no bracket inside), so they must say honestly how far the build has been run in the game.
#define PLUGIN_NUMBER "0.0.24"
#define PLUGIN_VERSION PLUGIN_NUMBER " (nobody has played or heard this build yet. The last one a person played was 0.0.17. What came after it up to 0.0.20 was run in the game by a test script that pressed real keys: the steadier aim, the name of what blocks you, the mod's keys in the game's Controls and its page in the game's Options. The rest has only been run where nobody sees or hears it, with the game's sound off, and checked by its log: help and tips that name the keys set in Controls, words for story sequences and rides, a word for low things in the way, the aim sound, the steady aim switch, and new sounds for the sound check, for a wall that closes in and for being blocked)"

// Which commit this build was made from. The build scripts write build_stamp.h (tools/build_stamp.py) just before they compile; a build made some other way says "unknown". The setup wizard looks for the words "fear_access_build" in an installed plugin to say which build is there: after them come the version, the build number (how many commits the source had, so a larger number is a newer build), the commit (with a "+" if the source had changes that weren't committed) and the commit's date.
#if defined(__has_include)
#if __has_include("build_stamp.h")
#include "build_stamp.h"
#endif
#endif
#ifndef BUILD_COMMIT
#define BUILD_COMMIT "unknown"
#define BUILD_NUMBER "0"
#define BUILD_DATE "unknown"
#endif
static const char build_stamp[] = "fear_access_build " PLUGIN_NUMBER " " BUILD_NUMBER " " BUILD_COMMIT " " BUILD_DATE;

#define GAME_CLIENT_POLL_MS 100
#define GAME_CLIENT_WAIT_LIMIT_MS (5 * 60 * 1000)

static HMODULE plugin_module = NULL;
static LONG started = 0;
static wchar_t plugin_folder[MAX_PATH];

// GameClient.dll is pulled out of the archives under a temporary name, so it's recognised by its exports instead: the client has GetBuildNumber and SetMasterDatabase, and only the server has ObjectDLLSetup.
static HMODULE find_game_client(wchar_t* path, size_t path_capacity) {
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
	if (snapshot == INVALID_HANDLE_VALUE) {
		return NULL;
	}
	MODULEENTRY32W module;
	module.dwSize = sizeof(module);
	HMODULE found = NULL;
	for (BOOL more = Module32FirstW(snapshot, &module); more && !found; more = Module32NextW(snapshot, &module)) {
		HMODULE handle = module.hModule;
		if (GetProcAddress(handle, "GetBuildNumber") && GetProcAddress(handle, "SetMasterDatabase") && !GetProcAddress(handle, "ObjectDLLSetup")) {
			found = handle;
			wcsncpy(path, module.szExePath, path_capacity - 1);
			path[path_capacity - 1] = L'\0';
		}
	}
	CloseHandle(snapshot);
	return found;
}

static uint32_t module_timestamp(HMODULE module) {
	const IMAGE_DOS_HEADER* dos_header = (const IMAGE_DOS_HEADER*)module;
	const IMAGE_NT_HEADERS32* nt_headers = (const IMAGE_NT_HEADERS32*)((const BYTE*)module + dos_header->e_lfanew);
	return nt_headers->FileHeader.TimeDateStamp;
}

static DWORD WINAPI start_thread(LPVOID unused) {
	(void)unused;
	wchar_t executable[MAX_PATH];
	GetModuleFileNameW(NULL, executable, MAX_PATH);
	log_open(plugin_folder);
	log_line("F.E.A.R. Access %s starting in %ls", PLUGIN_VERSION, executable);
	log_line("%s", build_stamp);
	if (hidden_run()) {
		log_line("hidden test run: started by the test tool on a desktop nobody sees; nothing is spoken, and the test channel is on");
	}
	speech_start(plugin_folder);
	hidden_report();
	settings_load(plugin_folder);

	// Nothing is said on load: the mod should feel part of the game. The game's own first menu, read aloud, is the sign that it's there; anything that goes wrong is still said.

	// Wait for the game code. It loads a second or two after the game starts.
	wchar_t client_path[MAX_PATH];
	HMODULE game_client = NULL;
	DWORD waited = 0;
	while (!game_client && waited < GAME_CLIENT_WAIT_LIMIT_MS) {
		game_client = find_game_client(client_path, MAX_PATH);
		if (!game_client) {
			Sleep(GAME_CLIENT_POLL_MS);
			waited += GAME_CLIENT_POLL_MS;
		}
	}
	if (!game_client) {
		log_line("GameClient.dll never loaded, so the menus can't be read");
		return 0;
	}
	uint32_t timestamp = module_timestamp(game_client);
	log_line("GameClient.dll found at %ls, base %p, build timestamp %u", client_path, (void*)game_client, timestamp);

	// Every offset we use belongs to patch 1.08's GameClient.dll. On anything else, stay out of the way and say why.
	if (timestamp != GAMECLIENT_108_TIMESTAMP) {
		log_line("this isn't patch 1.08's GameClient.dll (expected timestamp %u); menus won't be read", GAMECLIENT_108_TIMESTAMP);
		speech_say("This version of F.E.A.R. isn't supported yet, so menus won't be read. Please send fear_access.log from the game's scripts folder.", 0);
		return 0;
	}
	options_install((uintptr_t)game_client);
	int hooked = menus_install((uintptr_t)game_client);
	if (hooked == 0) {
		speech_say("F.E.A.R. Access couldn't hook the menus. Please send fear_access.log from the game's scripts folder.", 0);
	}
	if (game_install((uintptr_t)game_client, plugin_folder) < 2) {
		speech_say("F.E.A.R. Access couldn't hook everything it reads during play. Please send fear_access.log from the game's scripts folder.", 0);
	}
	controls_install((uintptr_t)game_client);
	return 0;
}

static void start_once(void) {
	if (InterlockedExchange(&started, 1) != 0) {
		return;
	}

	// Two loaders (DxWrapper and EchoPatch) can each load their own copy from different folders. Only the first copy in the process runs; a second would hook every menu twice.
	wchar_t instance_name[64];
	_snwprintf(instance_name, 64, L"Local\\FearAccessPlugin-%lu", GetCurrentProcessId());
	HANDLE instance = CreateMutexW(NULL, FALSE, instance_name);
	if (instance && GetLastError() == ERROR_ALREADY_EXISTS) {
		CloseHandle(instance);
		return;
	}

	// Before anything else, the loader is asked to say when GameClient.dll maps: the mod's actions must join the game's command list at the moment the game builds it, which comes before the start thread could ever find the DLL.
	controls_early_install();

	// A hidden test run gets between the game and Windows before the game starts its renderer and its input (hidden.c). Nothing happens here in a run a person plays.
	hidden_early_install();

	// The plugin's folder holds the speech helper and the log.
	GetModuleFileNameW(plugin_module, plugin_folder, MAX_PATH);
	wchar_t* last_slash = wcsrchr(plugin_folder, L'\\');
	if (last_slash) {
		*last_slash = L'\0';
	}
	HANDLE thread = CreateThread(NULL, 0, start_thread, NULL, 0, NULL);
	if (thread) {
		CloseHandle(thread);
	}
}

// DxWrapper calls this after loading a plugin. DllMain starts everything anyway, so it's only here to be found.
__declspec(dllexport) void InitializeASI(void) {
	start_once();
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
	(void)reserved;
	if (reason == DLL_PROCESS_ATTACH) {
		plugin_module = instance;
		DisableThreadLibraryCalls(instance);
		start_once();
	}
	return TRUE;
}
