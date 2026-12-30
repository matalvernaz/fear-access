// help.h: F1, the mod's help. In play, a help menu that pauses the game; in a menu or popup, the keys that work there. game.c gives it every key first while it's open.

#pragma once

int help_is_open(void);

// F1 in play: pause the game and open the help menu.
void help_open_in_play(void);

// Every key while the help menu is open (it takes them all; the game is paused).
void help_menu_key(int key);

// Whether a key is still held down from a press the help took: its repeats are swallowed, so holding F1 doesn't open and close the help over and over, and a key held as the help closes doesn't reach the game.
int help_held(int key);

// A key's release, from the game's key-up: returns 1 if it ends a press the help took, so the game shouldn't hear it.
int help_key_released(int key);

// Closes the help without a word, when play stops under it; unpause says whether to give back the pause it took (not when the game has moved into a menu, which handles pausing itself).
void help_cancel(int unpause);

// F1 in a menu or popup: say the keys that work there.
void help_screen_keys(int popup_visible);

// Once a frame during play: watches F1 and Escape being let go, times the glossary's sounds, and closes the menu if play has stopped under it.
void help_tick(int in_play);
