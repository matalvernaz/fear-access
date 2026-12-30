// dev.h: a channel for testing the mod in the game with no one at the keyboard (dev.c, tools/drive/drive.py). Off unless fear_access_dev.txt sits beside the plugin when the game starts; it never speaks.

#pragma once

#include <wchar.h>

void dev_install(const wchar_t* plugin_folder);
int dev_on(void);

// Once a frame during play, on the game thread: writes the state, logs shots, and carries out requests.
void dev_tick(int free_to_move);

// Once a frame while a menu screen or an in-game menu is up, where the HUD's update doesn't run: carries out the requests that need no world (the test's held keys and "state"), so a hidden test can press a key the Controls screen is waiting for.
void dev_frame(void);
