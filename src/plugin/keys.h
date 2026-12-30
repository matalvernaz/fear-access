// keys.h: saying texts that name keys. A text names the action between bars, as the game's own hints do ("Press |Forward| to move forward."), and the player's own key for it goes in at the moment the text is said, so it is right whatever they set in the game's Controls. keytext.h has the rules, controls.c reads the bindings.

#pragma once

#include <wchar.h>

// The text with each |Action| replaced by the player's keys for it. An action with no key reads "no key", and the text then ends by saying where a key can be given.
void keys_expand(const wchar_t* text, wchar_t* out, int capacity);

// Says a text, its keys filled in. Like speech_say and speech_say_wide otherwise.
void keys_say(const char* utf8_text, int interrupt);
void keys_say_wide(const wchar_t* text, int interrupt);

// Whether the player is holding one of their keys for walking, turning, looking, jumping, crouching, firing or a melee hit, whatever keys those are.
int keys_busy(void);
