// test_names.c checks the plugin's name lookup (src/plugin/names.c) against a level table offline, with positions the game itself reported in a scan of the first level (build 0.0.5, Nov 13): Betters' spawn point and the car door's centre. Usage: test_names.exe <folder holding fear_access_levels>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../src/plugin/names.h"

void log_line(const char* format, ...) {
	va_list arguments;
	va_start(arguments, format);
	vprintf(format, arguments);
	va_end(arguments);
	putchar('\n');
}

void speech_say(const char* text, int interrupt) {
	(void)interrupt;
	printf("say: %s\n", text);
}

static int check(const char* what, int kinds, float x, float y, float z, float max_cm, const char* expected) {
	float position[3] = { x, y, z };
	float distance = 0.0f;
	const char* name = names_find(kinds, position, max_cm, NULL, &distance);
	int ok = expected == NULL ? name == NULL : (name != NULL && strcmp(name, expected) == 0);
	printf("%s %s: %s (%.0f cm)\n", ok ? "ok  " : "FAIL", what, name ? name : "(none)", name ? distance : 0.0f);
	return ok;
}

int wmain(int argc, wchar_t** argv) {
	if (argc < 2) {
		printf("Usage: test_names.exe <folder holding fear_access_levels>\n");
		return 2;
	}
	names_install(argv[1]);
	names_level("Worlds\\Release\\Intro");
	int ok = 1;
	ok &= check("Betters' spawn point", NAME_CHARACTER, 4200.0f, -1456.0f, -2225.0f, 50.0f, "Betters");
	ok &= check("the car door's centre", NAME_DOOR | NAME_USABLE, 4156.0f, -1466.0f, -2112.0f, 500.0f, "car door");
	ok &= check("no character where the car door is", NAME_CHARACTER, 4156.0f, -1466.0f, -2112.0f, 50.0f, NULL);
	names_level("Intro.World00p");
	ok &= check("the same level named differently", NAME_CHARACTER, 4200.0f, -1456.0f, -2225.0f, 50.0f, "Betters");

	// Three things matching the same door: only the nearest keeps it; one with no match takes nothing.
	const char* door = names_find(NAME_DOOR | NAME_USABLE, (const float[3]) { 4156.0f, -1466.0f, -2112.0f }, 500.0f, NULL, NULL);
	const char* claims[4] = { door, door, NULL, door };
	const float claim_cm[4] = { 120.0f, 79.0f, 0.0f, 300.0f };
	int loses[4];
	names_resolve_claims(claims, claim_cm, 4, loses);
	int claims_ok = loses[0] == 1 && loses[1] == 0 && loses[2] == 0 && loses[3] == 1;
	printf("%s one door, three claims: the nearest keeps it (%d %d %d %d)\n", claims_ok ? "ok  " : "FAIL", loses[0], loses[1], loses[2], loses[3]);
	ok &= claims_ok;
	// The loose boards the first level tells you to break: in the table as a breakable thing.
	int kind = 0;
	float position[3];
	const char* name = NULL;
	int boards = 0;
	for (int index = 0; names_entry(index, &kind, position, &name); index++) {
		if (kind == NAME_BREAKABLE && strcmp(name, "loose board") == 0 && position[0] > 1200.0f && position[0] < 1300.0f) {
			boards += 1;
		}
	}
	printf("%s the first level's three loose boards are in its table, one entry each (%d)\n", boards == 3 ? "ok  " : "FAIL", boards);
	ok &= boards == 3;
	printf(ok ? "PASS\n" : "FAIL\n");
	return ok ? 0 : 1;
}
