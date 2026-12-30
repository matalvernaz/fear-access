// dev.c is for testing the mod in the game with no one at the keyboard (tools/drive/drive.py). It does nothing unless a file named fear_access_dev.txt sits beside the plugin when the game starts or the game was started as a hidden test run (hidden.h), and it never speaks.
// While on, ten times a second it writes where the player is and what they look at to fear_access_dev_state.txt (one line, ending in "ok" so a reader can tell a whole line from half of one), logs a "dev:" line when that changes, and carries out requests left in fear_access_dev_request.txt (one per line, the file removed once read):
//   face <yaw> <pitch>             turn the view (degrees; yaw 0 along +Z, growing to the right; pitch positive down)
//   state                          log the state line now
//   ray <x> <y> <z> <x> <y> <z>    cast a ray between two points and log what it hits
//   key <virtual key>              press one of the mod's own keys, as if on the keyboard
//   hold <scan code> <ms>          hidden runs: hold a key of the test's keyboard for that long (hidden.c, part 4); 0 lets go of it
//   holdcommand <command> <ms>     hidden runs: hold every control bound to one of the game's commands (the GAME_COMMAND_ numbers in build_108.h)
//   release                        hidden runs: let go of everything the test holds
// Requests run on the game thread, from the HUD's update, like everything else that calls the engine. The last three and "state" are also taken while a menu is up (dev_frame).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "dev.h"
#include "game.h"
#include "hidden.h"
#include "log.h"
#include "nav.h"
#include "recoil.h"
#include "walls.h"

#define STATE_MS 100
#define VIEW_RAY_CM 6000.0f
#define PI 3.14159265f

static int on = 0;
static wchar_t state_path[MAX_PATH];
static wchar_t state_temporary_path[MAX_PATH];
static wchar_t request_path[MAX_PATH];
static DWORD last_state = 0;
static float logged_position[3];
static float logged_yaw = 1000.0f;
static float logged_pitch = 1000.0f;
static DWORD logged_at = 0;

void dev_install(const wchar_t* plugin_folder) {
	wchar_t flag[MAX_PATH];
	if (_snwprintf(flag, MAX_PATH, L"%ls\\fear_access_dev.txt", plugin_folder) < 0) {
		return;
	}
	if (!hidden_run() && GetFileAttributesW(flag) == INVALID_FILE_ATTRIBUTES) {
		return;
	}
	_snwprintf(state_path, MAX_PATH, L"%ls\\fear_access_dev_state.txt", plugin_folder);
	_snwprintf(state_temporary_path, MAX_PATH, L"%ls\\fear_access_dev_state.tmp", plugin_folder);
	_snwprintf(request_path, MAX_PATH, L"%ls\\fear_access_dev_request.txt", plugin_folder);
	state_path[MAX_PATH - 1] = L'\0';
	state_temporary_path[MAX_PATH - 1] = L'\0';
	request_path[MAX_PATH - 1] = L'\0';
	on = 1;
	log_line("dev: on (%s): state is written to fear_access_dev_state.txt and requests are read from fear_access_dev_request.txt", hidden_run() ? "a hidden test run" : "fear_access_dev.txt is there");
}

int dev_on(void) {
	return on;
}

// What the view is on: the first solid thing along it, with its name if the mod has one.
static void view_hit(const float* eye, float yaw, float pitch, float* distance, uint32_t* object, char* what, size_t what_capacity) {
	float direction[3] = { sinf(yaw) * cosf(pitch), -sinf(pitch), cosf(yaw) * cosf(pitch) };
	float to[3] = { eye[0] + direction[0] * VIEW_RAY_CM, eye[1] + direction[1] * VIEW_RAY_CM, eye[2] + direction[2] * VIEW_RAY_CM };
	float hit[3];
	wchar_t name[64];
	*distance = -1.0f;
	*object = 0;
	_snprintf(what, what_capacity, "nothing");
	if (!walls_cast(eye, to, 0, hit, object)) {
		return;
	}
	float dx = hit[0] - eye[0];
	float dy = hit[1] - eye[1];
	float dz = hit[2] - eye[2];
	*distance = sqrtf(dx * dx + dy * dy + dz * dz);
	nav_name_hit(*object, hit, name, 64);
	_snprintf(what, what_capacity, "%ls", name);
	what[what_capacity - 1] = '\0';
	for (char* letter = what; *letter; letter++) {
		if (*letter == ' ') {
			*letter = '_';
		}
	}
}

static void state_line(char* line, size_t capacity, int free_to_move) {
	float position[3] = { 0.0f, 0.0f, 0.0f };
	float eye[3] = { 0.0f, 0.0f, 0.0f };
	float yaw = 0.0f;
	float pitch = 0.0f;
	float body_yaw = 0.0f;
	float distance = -1.0f;
	float aim_degrees = -1.0f;
	float aim_miss = -1.0f;
	uint32_t player_object = 0;
	uint32_t object = 0;
	uint32_t picked = 0;
	char what[96] = "nothing";
	int loaded = -1;
	int reserve = -1;
	int known = nav_player_pose(position, &body_yaw, &player_object) && nav_view(eye, &yaw, &pitch);
	if (known) {
		view_hit(eye, yaw, pitch, &distance, &object, what, sizeof(what));
		picked = nav_picked(&aim_degrees, &aim_miss);
	}
	float recoil = -1.0f;
	game_ammo(&loaded, &reserve);
	recoil_value(&recoil);
	_snprintf(line, capacity, "t=%lu known=%d free=%d pos=%.1f,%.1f,%.1f eye=%.1f,%.1f,%.1f yaw=%.2f pitch=%.2f hit=%.0f obj=%08X what=%s picked=%08X aimerr=%.2f aimmiss=%.0f ammo=%d reserve=%d recoil=%.3f ride=%d ok", (unsigned long)GetTickCount(), known, free_to_move, position[0], position[1], position[2], eye[0], eye[1], eye[2], yaw * 180.0f / PI, pitch * 180.0f / PI, distance, object, what, picked, aim_degrees, aim_miss, loaded, reserve, recoil, game_carried());
	line[capacity - 1] = '\0';
}

static void write_state(const char* line) {
	HANDLE file = CreateFileW(state_temporary_path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD written = 0;
	if (file == INVALID_HANDLE_VALUE) {
		return;
	}
	WriteFile(file, line, (DWORD)strlen(line), &written, NULL);
	CloseHandle(file);
	MoveFileExW(state_temporary_path, state_path, MOVEFILE_REPLACE_EXISTING);
}

static void run_request(char* line, int in_play) {
	float a[6];
	int key = 0;
	unsigned int number = 0;
	unsigned int milliseconds = 0;
	if (sscanf(line, "holdcommand %u %u", &number, &milliseconds) == 2) {
		int count = hidden_hold_command(number, milliseconds);
		log_line("dev: holdcommand %u for %u ms: %d control(s) %s", number, milliseconds, count, milliseconds ? "held" : "let go");
	} else if (sscanf(line, "hold %u %u", &number, &milliseconds) == 2) {
		int count = hidden_hold_key(number, milliseconds);
		log_line("dev: hold key 0x%02X for %u ms: %s", number, milliseconds, count ? "held" : milliseconds ? "NOT held (no such key, or the test's keyboard isn't in)" : "let go");
	} else if (strncmp(line, "release", 7) == 0) {
		hidden_release_keys();
		log_line("dev: release: nothing is held");
	} else if (!in_play && strncmp(line, "state", 5) != 0) {
		log_line("dev: only during play: %s", line);
	} else if (sscanf(line, "face %f %f", &a[0], &a[1]) == 2) {
		int done = nav_set_view(a[0] * PI / 180.0f, a[1] * PI / 180.0f);
		log_line("dev: face %.1f %.1f: %s", a[0], a[1], done ? "written" : "couldn't be written");
	} else if (strncmp(line, "state", 5) == 0) {
		char state[512];
		state_line(state, sizeof(state), -1);
		log_line("dev: %s", state);
	} else if (sscanf(line, "ray %f %f %f %f %f %f", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) == 6) {
		float hit[3] = { 0.0f, 0.0f, 0.0f };
		uint32_t object = 0;
		wchar_t name[64];
		if (walls_cast(&a[0], &a[3], 0, hit, &object)) {
			float dx = hit[0] - a[0];
			float dy = hit[1] - a[1];
			float dz = hit[2] - a[2];
			nav_name_hit(object, hit, name, 64);
			log_line("dev: ray hits %ls (object %08X) at %.0f %.0f %.0f, %.0f cm along", name, object, hit[0], hit[1], hit[2], sqrtf(dx * dx + dy * dy + dz * dz));
		} else {
			log_line("dev: ray hits nothing");
		}
	} else if (sscanf(line, "key %d", &key) == 1) {
		log_line("dev: key %d", key);
		game_mod_key(key);
	} else if (line[0]) {
		log_line("dev: unknown request: %s", line);
	}
}

static void read_requests(int in_play) {
	char text[2048];
	DWORD size = 0;
	HANDLE file = CreateFileW(request_path, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return;
	}
	if (!ReadFile(file, text, sizeof(text) - 1, &size, NULL)) {
		size = 0;
	}
	CloseHandle(file);
	DeleteFileW(request_path);
	text[size] = '\0';
	for (char* line = strtok(text, "\r\n"); line != NULL; line = strtok(NULL, "\r\n")) {
		run_request(line, in_play);
	}
}

void dev_frame(void) {
	if (on) {
		read_requests(0);
	}
}

void dev_tick(int free_to_move) {
	char line[512];
	DWORD now = GetTickCount();
	if (!on) {
		return;
	}
	read_requests(1);
	if (now - last_state < STATE_MS) {
		return;
	}
	last_state = now;
	state_line(line, sizeof(line), free_to_move);
	write_state(line);

	// The log gets the line when the player has moved or turned, at most twice a second.
	float position[3];
	float eye[3];
	float yaw = 0.0f;
	float pitch = 0.0f;
	float body_yaw = 0.0f;
	uint32_t player_object = 0;
	if (now - logged_at >= 500 && nav_player_pose(position, &body_yaw, &player_object) && nav_view(eye, &yaw, &pitch)) {
		float dx = position[0] - logged_position[0];
		float dy = position[1] - logged_position[1];
		float dz = position[2] - logged_position[2];
		if (dx * dx + dy * dy + dz * dz > 25.0f * 25.0f || fabsf(yaw - logged_yaw) > 0.03f || fabsf(pitch - logged_pitch) > 0.03f) {
			memcpy(logged_position, position, sizeof(logged_position));
			logged_yaw = yaw;
			logged_pitch = pitch;
			logged_at = now;
			log_line("dev: %s", line);
		}
	}
}
