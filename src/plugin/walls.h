// walls.h: passive sounds for the space around the player while walking (walls drawing closer, sides opening and closing, being blocked), played by the game's own sound engine, and the semicolon key that speaks the distances around. game.c drives it during play.

#pragma once

#include <stdint.h>
#include <wchar.h>

void walls_install(uintptr_t game_client_base);

// The help's sound list plays the constant wall sounds as for a wall half a metre away: at this share of their loudest, from that far.
#define WALL_DEMO_PRESENCE 0.5625f
#define WALL_DEMO_DISTANCE_CM 50.0f

// A ray between two points that looks past the player's own objects, and past every character too if asked. Returns 1 on a hit, with its point and object (0 for the level itself). Game thread only.
int walls_cast(const float* from, const float* to, int past_characters, float* hit, uint32_t* object);

// Returns 1 if the key is the walls' (handled on the next tick).
int walls_key(int key);

void walls_tick(int free_to_move);

