// settings.h: the player's choices for the mod, changed on the Accessibility page of the game's own Options (options.c) and kept in fear_access_settings.txt beside the plugin.

#pragma once

#include <wchar.h>

typedef struct Settings {
	// Volumes from 0 to 100, as the page's sliders show them. 50 is the level that was tuned by ear on Nov 14; 100 is twice that.
	int wall_sounds;
	int movement_sounds;

	// The aim sound (aimcue.h), 0 to 100 like the two above: 50 is the usual level, and 0 turns it off.
	int aim_sound;

	// The one-time tips: 1 on, 0 off (the page's choice of Off or On).
	unsigned char tips;

	// Steady aim: 1 and firing doesn't move the view (recoil.c takes the game's kick away), 0 and each shot kicks it as the game has it for everyone. On until the aim sound, which is what makes the kick playable without sight, has been heard to work in the game.
	unsigned char steady_aim;

	// Whether the mod has given its actions their usual keys in the game's Controls (once ever, so a key the player clears stays cleared).
	unsigned char keys_seeded;
} Settings;

extern Settings settings;

// Reads the file, or keeps the defaults if there isn't one yet.
void settings_load(const wchar_t* plugin_folder);

// Writes the file (the page calls it as the player leaves it, when the game saves its own options).
void settings_save(void);
