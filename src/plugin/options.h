// options.h: the mod's settings on an Accessibility page in the game's own Options, made from the game's own controls (options.c). menus.c calls it from its OnFocus hook, before the game's own OnFocus.

#pragma once

#include <stdint.h>

void options_install(uintptr_t game_client_base);

// A screen is gaining or losing focus (before the game's own OnFocus runs): the first time the Options screen gains it, the page and its item are added; the page itself loads its settings on the way in and saves them on the way out.
void options_before_focus(uintptr_t screen, const char* class_name, int focus);
