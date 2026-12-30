// tips.h: one-time tips. The first time something comes up (a wall sound, a whoosh, the first moment of play), a short line says what it means, and never again: the tips said are kept in fear_access_tips.txt beside the plugin (delete it to hear them all again).

#pragma once

#include <wchar.h>

void tips_install(const wchar_t* plugin_folder);

// Says the tip now (queued after whatever is being said) if it hasn't been said before. Returns 1 if it was said.
int tips_show(const char* id, const char* text);

// The same, but held until play is free and the keyboard has been quiet for a moment: NVDA cuts speech off at every key press, so a tip said while walking would be lost. Nothing is marked as said until it's spoken.
void tips_later(const char* id, const char* text);

// A reminder said once each time the game is started, not once ever: it waits for free play and a quiet keyboard like a held tip, but is never written to the tips file. For the one line a player coming back after weeks still needs, which key opens the help: with a line said once ever, a launch six weeks later said nothing about how to play.
void tips_each_launch(const char* id, const char* text);

// Every key the game gets, so tips_later waits for a quiet keyboard.
void tips_key(void);

// Once a frame during play: says the oldest held tip when it's a good moment.
void tips_tick(int free_to_move);
