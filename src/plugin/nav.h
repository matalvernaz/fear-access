// nav.h: getting around. A scanner of nearby things read nearest first with distance and direction, and a key that turns the player to face the selected one. game.c drives it: nav_key on a key during free play, nav_tick once a frame during play.

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

void nav_install(uintptr_t game_client_base);

// Returns 1 if the key is one of the scanner's (it's handled on the next tick).
int nav_key(int key);

// free_to_move: in play, no story scene, no menu or popup up.
void nav_tick(int free_to_move);

// The player's position (the engine's, of the player's own object) and which way the camera faces (yaw in radians, 0 along +Z, growing to the right).
int nav_player_pose(float* position, float* yaw, uint32_t* player_object);

// Where the player hears from: the camera's eye, where the game puts its sound listener every frame, and the yaw it faces. For placing the mod's sounds around the player.
int nav_listener(float* eye, float* yaw);

// The view: the eye (where the crosshair's ray and every shot start), the yaw it looks along and how far it looks down (radians, positive down).
int nav_view(float* eye, float* yaw, float* pitch);

// Sets the view at once. Only the test channel does this (dev.c); the player's own turns go through Home, which glides.
int nav_set_view(float yaw, float pitch);

// What a ray hit, in the scanner's words. The level itself is "wall"; a thing the scanner knows has its name ("door", "loose board", "Betters"); any other solid object is "something solid". point is where the ray hit. Returns one of the NAV_HIT_ values.
enum NavHit { NAV_HIT_LEVEL, NAV_HIT_THING, NAV_HIT_OBJECT };
int nav_name_hit(uint32_t object, const float* point, wchar_t* name, size_t capacity);

// The same, with what tells one such thing from another: "loose board, chest high", "door, locked".
int nav_describe_hit(uint32_t object, const float* point, wchar_t* text, size_t capacity);

// The aim sound's levels, of its loudest: the tone while the view is on the picked thing, and the beeps once it has left. The help's sound list plays them as play does.
#define NAV_AIM_TONE_LEVEL 0.6f
#define NAV_AIM_BEEP_LEVEL 0.9f

// The thing picked in the scanner (0 for none), with how far off it the view points: the angle in degrees, and how far the view's line passes from it in centimetres (-1 each if it isn't in the last scan).
uint32_t nav_picked(float* off_degrees, float* miss_cm);
