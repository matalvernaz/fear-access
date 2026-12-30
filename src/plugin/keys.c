// keys.c: see keys.h.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <wchar.h>

#include "controls.h"
#include "hidden.h"
#include "keys.h"
#include "keytext.h"
#include "log.h"
#include "speech.h"

// Room for the longest help entry with every key in it spelled out.
#define SPOKEN_CAPACITY 1536

// Said after a text in which an action had no key.
#define WHERE_TO_SET L" Unassigned means the action has no key yet. Give it one in Options, Controls, Configure controls."

// What was last said for each action, so the log has every name once, and again when the player changes the key: the first game run can then be checked against the Controls screen.
#define LOGGED_ACTIONS 48
#define MOST_LOG_LINES 160
static struct {
	wchar_t action[KEYTEXT_ACTION_CAPACITY];
	wchar_t words[KEYTEXT_WORDS_CAPACITY];
	int answer;
} logged[LOGGED_ACTIONS];
static int logged_count = 0;
static int log_lines = 0;

static void log_answer(const wchar_t* action, const wchar_t* words, int answer, int source) {
	static const char* const sources[] = { "the player's binding", "its fixed key, since it has no binding in the game's Controls", "the game's usual key, since the game's command list or its bindings couldn't be read", "a stand-in, since it is bound but the key's name couldn't be read" };
	int slot = -1;
	for (int index = 0; index < logged_count; index++) {
		if (wcscmp(logged[index].action, action) == 0) {
			slot = index;
			break;
		}
	}
	if (slot >= 0 && logged[slot].answer == answer && wcscmp(logged[slot].words, words) == 0) {
		return;
	}
	if (slot < 0) {
		if (logged_count >= LOGGED_ACTIONS) {
			return;
		}
		slot = logged_count++;
		wcsncpy(logged[slot].action, action, KEYTEXT_ACTION_CAPACITY - 1);
		logged[slot].action[KEYTEXT_ACTION_CAPACITY - 1] = L'\0';
	}
	wcsncpy(logged[slot].words, words, KEYTEXT_WORDS_CAPACITY - 1);
	logged[slot].words[KEYTEXT_WORDS_CAPACITY - 1] = L'\0';
	logged[slot].answer = answer;
	if (log_lines >= MOST_LOG_LINES) {
		return;
	}
	log_lines += 1;
	if (answer == KEYTEXT_FOUND) {
		log_line("keys: |%ls| is said as \"%ls\" (%s)", action, words, sources[source >= 0 && source < 4 ? source : 0]);
	} else if (answer == KEYTEXT_UNBOUND) {
		log_line("keys: |%ls| has no key in the game's Controls, so \"unassigned\" is said", action);
	} else {
		log_line("keys: |%ls| is not an action the game or the mod knows, so the text is said as written", action);
	}
}

static int lookup(const wchar_t* action, wchar_t* out, int capacity, void* user) {
	int source = CONTROLS_KEYS_BOUND;
	(void)user;
	int answer = controls_keys(action, out, capacity, &source);
	log_answer(action, answer == KEYTEXT_FOUND ? out : L"", answer, source);
	return answer;
}

void keys_expand(const wchar_t* text, wchar_t* out, int capacity) {
	int unbound = 0;
	if (capacity <= 0) {
		return;
	}
	keytext_expand(text, lookup, NULL, out, capacity, &unbound);
	if (unbound > 0) {
		int length = (int)wcslen(out);
		wcsncpy(out + length, WHERE_TO_SET, (size_t)(capacity - 1 - length));
		out[capacity - 1] = L'\0';
	}
}

void keys_say_wide(const wchar_t* text, int interrupt) {
	static wchar_t spoken[SPOKEN_CAPACITY];
	if (text == NULL || !text[0]) {
		return;
	}

	// A text that names no action goes through as it is.
	if (wcschr(text, L'|') == NULL) {
		speech_say_wide(text, interrupt);
		return;
	}
	keys_expand(text, spoken, SPOKEN_CAPACITY);
	speech_say_wide(spoken, interrupt);
}

void keys_say(const char* utf8_text, int interrupt) {
	static wchar_t wide[SPOKEN_CAPACITY];
	if (utf8_text == NULL || !utf8_text[0]) {
		return;
	}
	if (strchr(utf8_text, '|') == NULL) {
		speech_say(utf8_text, interrupt);
		return;
	}
	if (MultiByteToWideChar(CP_UTF8, 0, utf8_text, -1, wide, SPOKEN_CAPACITY) <= 0) {
		log_line("keys: a text couldn't be read for its key names (error %lu), so it is said as written", GetLastError());
		speech_say(utf8_text, interrupt);
		return;
	}
	keys_say_wide(wide, interrupt);
}

// The game's commands a player holds while moving and fighting, and the keys the game starts them on, for when no binding can be read.
static const int busy_commands[] = { GAME_COMMAND_FORWARD, GAME_COMMAND_REVERSE, GAME_COMMAND_STRAFE_LEFT, GAME_COMMAND_STRAFE_RIGHT, GAME_COMMAND_TURN_LEFT, GAME_COMMAND_TURN_RIGHT, GAME_COMMAND_LOOK_UP, GAME_COMMAND_LOOK_DOWN, GAME_COMMAND_JUMP, GAME_COMMAND_DUCK, GAME_COMMAND_FIRE, GAME_COMMAND_MELEE };
static const int usual_busy_keys[] = { 'W', 'A', 'S', 'D', VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_SPACE, VK_CONTROL, VK_SHIFT };

int keys_busy(void) {
	static int logged_how = -1;
	int readable = 0;
	for (size_t index = 0; index < sizeof(busy_commands) / sizeof(busy_commands[0]); index++) {
		int held = controls_game_command(busy_commands[index]);
		if (held > 0) {
			return 1;
		}
		if (held == 0) {
			readable = 1;
		}
	}
	if (logged_how != readable) {
		logged_how = readable;
		log_line(readable ? "keys: a held key is told by the player's own bindings for moving, looking, jumping, crouching, Fire and Melee" : "keys: the player's bindings can't be read, so a held key is told by the keys the game starts with (W, A, S, D, the arrows, Space, Control, Shift)");
	}
	if (readable) {
		return 0;
	}
	for (size_t index = 0; index < sizeof(usual_busy_keys) / sizeof(usual_busy_keys[0]); index++) {
		if (hidden_key_down_now(usual_busy_keys[index])) {
			return 1;
		}
	}
	return 0;
}
