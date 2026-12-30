// recoil.h: steady aim. While it's on (the Accessibility page's choice), the view stays where the player put it when a shot is fired; while it's off, shots kick the view as the game has it. game.c calls recoil_tick once a frame during play.

#pragma once

#include <stdint.h>

void recoil_install(uintptr_t game_client_base);

void recoil_tick(int free_to_move);

// The game's own measure of how much recent firing has widened the next shot's spread (CPlayerMgr's m_fCurrentRecoil), for the log. Returns 0 if it can't be read.
int recoil_value(float* value);
