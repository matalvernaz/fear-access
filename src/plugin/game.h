// game.h: reading the game during play. Install once GameClient.dll is loaded, after the menus; it returns how many of its two hooks went in.

#pragma once

#include <stdint.h>
#include <wchar.h>

int game_install(uintptr_t game_client_base, const wchar_t* plugin_folder);

// The ammo as the HUD prints it: what's loaded and what's left besides. Returns 0 while the HUD shows none (unarmed, a scene).
int game_ammo(int* loaded, int* reserve);

// Whether the game moves the player along just now: 1 on a ride (the car into the first level's alley), 2 in an animation the level plays on the player's body (getting out of that car), 3 for both, 0 on foot, -1 before the first look.
int game_carried(void);

// One of the mod's own keys pressed some other way than the keyboard (the test channel): acts as it would in free play.
void game_mod_key(int key);
