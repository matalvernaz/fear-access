// engine.h: the few calls the mod makes into the game engine (ILTClient): an object's position, the player's object, and a ray test against the world. All of them run on the game thread only.

#pragma once

#include <stdint.h>

void engine_install(uintptr_t game_client_base);

// 1 once the engine's functions have been found and checked (they must point into a loaded module).
int engine_ready(void);

int engine_object_position(uint32_t object, float* position);

// An object's user flags (ILTCommon::GetObjectFlags with OFT_User), as the game's own target manager reads them: USER_FLAG_CAN_ACTIVATE (build_108.h) is what makes a thing usable. Returns 1 if the engine answered.
int engine_object_user_flags(uint32_t object, uint32_t* flags);

// A pickup's name as the game's own pickup prompt shows it (CPickupItemFX::GetName: a weapon's short name, a gear item's name), from the pickup's effect. Returns 1 with a name; ammo and weapon mods have none.
int engine_pickup_name(uintptr_t pickup_effect, wchar_t* name, uint32_t capacity);
uint32_t engine_client_object(void);

// The level's own geometry as an object (ILTClient::GetMainWorldModel): a ray that stops on a wall, floor or ceiling reports this object, and one that stops on a door, a board or a crate reports another. 0 if the engine can't be asked.
uint32_t engine_main_world(void);

// The game's console variables (ILTClient::GetConsoleVariable, GetConsoleVariableFloat and SetConsoleVariableFloat), read and set the way the game's own code does (its VarTrack). Reading returns 0 if the game has no variable of that name yet. A value set this way lasts until the game closes; the game only saves its display settings.
int engine_console_float(const char* name, float* value);
int engine_set_console_float(const char* name, float value);

// A ray from one point to another. flags as the engine's IntersectQuery (INTERSECT_OBJECTS 1, IGNORE_NONSOLID 2); filter, if given, is asked about each object hit and returns 0 to look past it. Returns 1 on a hit, with its point and object.
typedef _Bool (*EngineObjectFilter)(uint32_t object, void* user);
int engine_intersect(const float* from, const float* to, uint32_t flags, EngineObjectFilter filter, void* user, float* hit, uint32_t* object);

// Pausing the game as its own popups do (CGameClientShell::PauseGame): the game, its sounds and its key bindings stop; keys still reach the mod. engine_game_paused says whether the game is paused already.
int engine_pause_game(int pause);
int engine_game_paused(void);

// Whether this is a multiplayer game (the game's own IsMultiplayerGameClient). Pausing there doesn't stop the match, so the help stays shut.
int engine_multiplayer(void);

// While the help has the game paused: switches the game's key bindings off again if the game has switched them back on (its player update can, before the server's pause arrives). Returns 1 if it had to.
int engine_keep_game_keys_off(void);

// The game's sound engine (ILTClientSoundMgr, g_pLTClient's SoundMgr()), for audio.c. Game thread only. Each returns 1 if the engine answered LT_OK. info is a PlaySoundInfo laid out as build_108.h says; play writes the handle (with the GETHANDLE flag) and the engine's result code. volume is 0 to 100; a fade time of 0 sets it at once.
int engine_sound_play(void* info, uint32_t* handle, uint32_t* result);
int engine_sound_kill(uint32_t handle);
int engine_sound_volume(uint32_t handle, int volume, float fade_seconds);
int engine_sound_position(uint32_t handle, const float* position);
int engine_sound_duration(uint32_t handle, float* seconds);
