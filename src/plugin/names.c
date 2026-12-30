// names.c loads the current level's name table, one line per thing: its kind (door, usable or character), its position in the level file, and its plain name. The scanner asks for the nearest name of the right kind: characters match their spawn point exactly, doors and switches the nearest within a few metres, since the game keeps a world model's centre while the file keeps its pivot.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "log.h"
#include "names.h"
#include "speech.h"

#define MAXIMUM_NAMES 4096
#define NAME_LENGTH 48

typedef struct NamedThing {
	int kind;
	float position[3];
	char name[NAME_LENGTH];
} NamedThing;

static wchar_t tables_folder[MAX_PATH];
static NamedThing things[MAXIMUM_NAMES];
static int thing_count = 0;
static char loaded_level[64];

void names_install(const wchar_t* plugin_folder) {
	_snwprintf(tables_folder, MAX_PATH, L"%ls\\fear_access_levels", plugin_folder);
	tables_folder[MAX_PATH - 1] = L'\0';
}

// The level's own name from the game's world name: the part after the last slash, without an extension.
static void level_base(const char* world_name, char* base, size_t capacity) {
	const char* start = world_name;
	for (const char* scan = world_name; *scan; scan++) {
		if (*scan == '\\' || *scan == '/') {
			start = scan + 1;
		}
	}
	size_t length = 0;
	while (start[length] && start[length] != '.' && length + 1 < capacity) {
		base[length] = start[length];
		length += 1;
	}
	base[length] = '\0';
}

void names_level(const char* world_name) {
	char base[64];
	char line[160];
	wchar_t path[MAX_PATH];
	level_base(world_name, base, sizeof(base));
	if (base[0] == '\0' || strcmp(base, loaded_level) == 0) {
		return;
	}
	memcpy(loaded_level, base, sizeof(loaded_level));
	thing_count = 0;
	_snwprintf(path, MAX_PATH, L"%ls\\%hs.txt", tables_folder, base);
	path[MAX_PATH - 1] = L'\0';
	FILE* table = _wfopen(path, L"r");
	if (!table) {
		log_line("names: no table for %s (%ls), so things are named by their kind", base, path);
		speech_say("This level has no name table, so things are named by their kind.", 0);
		return;
	}
	while (thing_count < MAXIMUM_NAMES && fgets(line, sizeof(line), table)) {
		char kind[16];
		NamedThing* thing = &things[thing_count];
		if (line[0] == '#' || sscanf(line, "%15s %f %f %f %47[^\r\n]", kind, &thing->position[0], &thing->position[1], &thing->position[2], thing->name) != 5) {
			continue;
		}
		thing->kind = strcmp(kind, "door") == 0 ? NAME_DOOR : (strcmp(kind, "usable") == 0 ? NAME_USABLE : (strcmp(kind, "character") == 0 ? NAME_CHARACTER : (strcmp(kind, "breakable") == 0 ? NAME_BREAKABLE : 0)));
		if (thing->kind != 0) {
			thing_count += 1;
		}
	}
	fclose(table);
	log_line("names: %d names for %s", thing_count, base);
}

const char* names_find(int kinds, const float* position, float max_cm, int* kind, float* distance) {
	int best = -1;
	float best_distance = max_cm;
	for (int index = 0; index < thing_count; index++) {
		if (!(things[index].kind & kinds)) {
			continue;
		}
		float dx = things[index].position[0] - position[0];
		float dy = things[index].position[1] - position[1];
		float dz = things[index].position[2] - position[2];
		float gap = sqrtf(dx * dx + dy * dy + dz * dz);
		if (gap <= best_distance) {
			best = index;
			best_distance = gap;
		}
	}
	if (best < 0) {
		return NULL;
	}
	if (kind) {
		*kind = things[best].kind;
	}
	if (distance) {
		*distance = best_distance;
	}
	return things[best].name;
}

int names_entry(int index, int* kind, float* position, const char** name) {
	if (index < 0 || index >= thing_count) {
		return 0;
	}
	*kind = things[index].kind;
	position[0] = things[index].position[0];
	position[1] = things[index].position[1];
	position[2] = things[index].position[2];
	*name = things[index].name;
	return 1;
}

void names_resolve_claims(const char* const* claims, const float* claim_cm, int count, int* loses) {
	for (int index = 0; index < count; index++) {
		loses[index] = 0;
		if (claims[index] == NULL) {
			continue;
		}
		for (int other = 0; other < count; other++) {
			if (other == index || claims[other] != claims[index]) {
				continue;
			}
			if (claim_cm[other] < claim_cm[index] || (claim_cm[other] == claim_cm[index] && other < index)) {
				loses[index] = 1;
				break;
			}
		}
	}
}
