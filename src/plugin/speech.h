// speech.h: send text to the player's screen reader through the speech helper program. Safe to call from the game's own thread: it only queues, and a background thread does the talking to the helper.

#pragma once

#include <wchar.h>

void speech_start(const wchar_t* plugin_folder);
void speech_say(const char* utf8_text, int interrupt);
void speech_say_wide(const wchar_t* text, int interrupt);
