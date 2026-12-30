// settings.c keeps the mod's settings in fear_access_settings.txt beside the plugin: one "name = value" line each, with a comment saying what it is, rewritten whole when the player leaves the Accessibility page. A missing file or line keeps the default; anything unreadable is logged and ignored.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "log.h"
#include "settings.h"

Settings settings = { .wall_sounds = 50, .movement_sounds = 100, .aim_sound = 50, .tips = 1, .steady_aim = 1, .keys_seeded = 0 };

static void log_settings(const char* what) {
	log_line("settings: %s wall sounds %d, movement sounds %d, aim sound %d, steady aim %s, tips %s", what, settings.wall_sounds, settings.movement_sounds, settings.aim_sound, settings.steady_aim ? "on" : "off", settings.tips ? "on" : "off");
}

static wchar_t settings_path[MAX_PATH];

static int clamp_volume(int value) {
	return value < 0 ? 0 : (value > 100 ? 100 : value);
}

void settings_load(const wchar_t* plugin_folder) {
	char line[256];
	_snwprintf(settings_path, MAX_PATH, L"%ls\\fear_access_settings.txt", plugin_folder);
	settings_path[MAX_PATH - 1] = L'\0';
	FILE* file = _wfopen(settings_path, L"r");
	if (file == NULL) {
		log_settings("none saved yet, so the defaults:");
		return;
	}
	while (fgets(line, sizeof(line), file) != NULL) {
		char name[64];
		int value = 0;
		if (line[0] == '#' || sscanf(line, " %63[a-z_] = %d", name, &value) != 2) {
			continue;
		}
		if (strcmp(name, "wall_sounds") == 0) {
			settings.wall_sounds = clamp_volume(value);
		} else if (strcmp(name, "movement_sounds") == 0) {
			settings.movement_sounds = clamp_volume(value);
		} else if (strcmp(name, "aim_sound") == 0) {
			settings.aim_sound = clamp_volume(value);
		} else if (strcmp(name, "steady_aim") == 0) {
			settings.steady_aim = value != 0;
		} else if (strcmp(name, "tips") == 0) {
			settings.tips = value != 0;
		} else if (strcmp(name, "keys_seeded") == 0) {
			settings.keys_seeded = value != 0;
		} else {
			log_line("settings: ignored an unknown line, %s", name);
		}
	}
	fclose(file);
	log_settings("read:");
}

void settings_save(void) {
	if (!settings_path[0]) {
		return;
	}
	FILE* file = _wfopen(settings_path, L"w");
	if (file == NULL) {
		log_line("settings: couldn't write %ls (error %lu)", settings_path, GetLastError());
		return;
	}
	fprintf(file, "# F.E.A.R. Access settings, changed on the Accessibility page of the game's Options.\n");
	fprintf(file, "# Wall sounds: the hiss beside you and the hum ahead, 0 to 100 (50 is the usual level).\n");
	fprintf(file, "wall_sounds = %d\n", settings.wall_sounds);
	fprintf(file, "# Movement sounds: the whoosh, pop and thump as you walk, 0 to 100.\n");
	fprintf(file, "movement_sounds = %d\n", settings.movement_sounds);
	fprintf(file, "# Aim sound: the tone and beeps that say whether your view is on the thing you picked, 0 to 100 (50 is the usual level, 0 turns it off).\n");
	fprintf(file, "aim_sound = %d\n", settings.aim_sound);
	fprintf(file, "# Steady aim: 1 and firing doesn't move your view; 0 and each shot kicks it, as the game does for everyone.\n");
	fprintf(file, "steady_aim = %d\n", settings.steady_aim ? 1 : 0);
	fprintf(file, "# Tips: 1 to hear each one-time tip, 0 for none.\n");
	fprintf(file, "tips = %d\n", settings.tips ? 1 : 0);
	fprintf(file, "# Whether the usual keys have been given to the mod's actions in the game's Controls (1 after the first start; 0 gives them again where they're unbound).\n");
	fprintf(file, "keys_seeded = %d\n", settings.keys_seeded ? 1 : 0);
	fclose(file);
	log_settings("saved:");
}
