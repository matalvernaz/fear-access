// menus.h: reading the game's menus aloud. Install once GameClient.dll is loaded; it returns how many menu screens it hooked.

#pragma once

#include <stdint.h>

int menus_install(uintptr_t game_client_base);

// The one CInterfaceMgr, checked against its vtable (0 if it isn't there yet), and its game state (GS_PLAYING is 1, GS_SCREEN 6; -1 if it can't be read).
uintptr_t menus_interface_manager(void);
int menus_game_state(void);

// Popup message boxes. The poll runs once a frame (from the menu screens, and from play in game.c); it returns 1 on the frame a popup closed.
int menus_poll_popups(void);
int menus_popup_visible(void);
