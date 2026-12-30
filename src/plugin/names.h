// names.h: the names of things in the level being played, from its table (tools/make_level_names.py, installed in fear_access_levels beside the plugin), matched to what the scanner finds by position.

#pragma once

#include <wchar.h>

enum NameKind {
	NAME_DOOR = 1,
	NAME_USABLE = 2,
	NAME_CHARACTER = 4,
	NAME_BREAKABLE = 8,
};

void names_install(const wchar_t* plugin_folder);

// The level being played, by the world name the game keeps (a path like Worlds\Release\Intro): loads its table.
void names_level(const char* world_name);

// The nearest named thing of the given kinds (NAME_ flags) within max_cm of a position, or NULL. kind and distance (either may be NULL) say which kind it was and how far.
const char* names_find(int kinds, const float* position, float max_cm, int* kind, float* distance);

// The table's entries one by one, for things the game has no live list of (boards and vent covers): returns 0 past the end.
int names_entry(int index, int* kind, float* position, const char** name);

// Each door or switch in the table belongs to one thing in the game. claims[i] is the table name thing i matched (NULL for none) and claim_cm[i] how far it was; of several things that matched the same name, only the nearest keeps it, and loses[i] is set to 1 for each that gives it up.
void names_resolve_claims(const char* const* claims, const float* claim_cm, int count, int* loses);
