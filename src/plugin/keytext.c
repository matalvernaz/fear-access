// keytext.c: see keytext.h.

#include <stddef.h>

#include "keytext.h"

const KeyWords keytext_default_words = { L"Mouse", L"Wheel Up", L"Wheel Down", L"Button %1!d!", L"Joystick" };

static int length_of(const wchar_t* text) {
	int length = 0;
	while (text[length]) {
		length += 1;
	}
	return length;
}

// Adds text to the end of what out holds, as far as it fits, and keeps it ended.
static void append(wchar_t* out, int capacity, const wchar_t* text) {
	int at = length_of(out);
	while (*text && at < capacity - 1) {
		out[at++] = *text++;
	}
	out[at] = L'\0';
}

static void append_number(wchar_t* out, int capacity, unsigned number) {
	wchar_t digits[12];
	int count = 0;
	do {
		digits[count++] = (wchar_t)(L'0' + number % 10);
		number /= 10;
	} while (number > 0 && count < 11);
	while (count > 0) {
		wchar_t one[2] = { digits[--count], L'\0' };
		append(out, capacity, one);
	}
}

static int same(const wchar_t* a, const wchar_t* b) {
	while (*a && *a == *b) {
		a += 1;
		b += 1;
	}
	return *a == *b;
}

static wchar_t lower(wchar_t character) {
	return character >= L'A' && character <= L'Z' ? (wchar_t)(character - L'A' + L'a') : character;
}

// The same, whatever the case of the letters A to Z: the game's own lookup of an action's name ignores case.
static int same_action(const wchar_t* a, const wchar_t* b) {
	while (*a && lower(*a) == lower(*b)) {
		a += 1;
		b += 1;
	}
	return lower(*a) == lower(*b);
}

// Where part first comes in text, or -1.
static int find(const wchar_t* text, const wchar_t* part) {
	for (int at = 0; text[at]; at++) {
		int index = 0;
		while (part[index] && text[at + index] == part[index]) {
			index += 1;
		}
		if (!part[index]) {
			return at;
		}
	}
	return -1;
}

// The engine's names that need other words to be said, as it gave them for a US keyboard on Dec 28 (the log lists every key with its code). A row with a code is only for the key with that scan code: the number pad's minus, plus and star are named like the main keys'.
#define CODE_NUMPAD_STAR 55
#define CODE_NUMPAD_MINUS 74
#define CODE_NUMPAD_PLUS 78

static const struct {
	const wchar_t* name;
	uint32_t code;
	const wchar_t* spoken;
} spoken_keys[] = {
	{ L"-", CODE_NUMPAD_MINUS, L"numpad minus" },
	{ L"+", CODE_NUMPAD_PLUS, L"numpad plus" },
	{ L"*", CODE_NUMPAD_STAR, L"numpad star" },
	{ L";", 0, L"semicolon" },
	{ L"'", 0, L"apostrophe" },
	{ L",", 0, L"comma" },
	{ L".", 0, L"period" },
	{ L"/", 0, L"slash" },
	{ L"\\", 0, L"backslash" },
	{ L"[", 0, L"left bracket" },
	{ L"]", 0, L"right bracket" },
	{ L"-", 0, L"minus" },
	{ L"=", 0, L"equals" },
	{ L"+", 0, L"plus" },
	{ L"*", 0, L"star" },
	{ L"`", 0, L"grave" },
	{ L"Esc", 0, L"Escape" },
	{ L"Ctrl", 0, L"Control" },
	{ L"Right Ctrl", 0, L"Right Control" },
	{ L"Prnt Scrn", 0, L"Print Screen" },
	{ L"Num Del", 0, L"numpad Delete" },
	{ L"Num Enter", 0, L"numpad Enter" },
	{ L"Num /", 0, L"numpad slash" },
};

void keytext_key(const wchar_t* name, uint32_t code, wchar_t* out, int capacity) {
	if (capacity <= 0) {
		return;
	}
	out[0] = L'\0';
	if (name == NULL) {
		return;
	}
	for (size_t index = 0; index < sizeof(spoken_keys) / sizeof(spoken_keys[0]); index++) {
		if ((spoken_keys[index].code == 0 || spoken_keys[index].code == code) && same(name, spoken_keys[index].name)) {
			append(out, capacity, spoken_keys[index].spoken);
			return;
		}
	}

	// "Num 7" is the number pad's 7.
	if (name[0] == L'N' && name[1] == L'u' && name[2] == L'm' && name[3] == L' ' && name[4] >= L'0' && name[4] <= L'9' && name[5] == L'\0') {
		append(out, capacity, L"numpad ");
		append(out, capacity, name + 4);
		return;
	}
	append(out, capacity, name);
}

// The number in a mouse button's name ("Button 0"), as the game reads it with swscanf; -1 if it has none.
static int button_number(const wchar_t* name) {
	int number = 0;
	int digits = 0;
	if (name == NULL) {
		return -1;
	}
	while (*name && (*name < L'0' || *name > L'9')) {
		name += 1;
	}
	while (*name >= L'0' && *name <= L'9' && digits < 4) {
		number = number * 10 + (int)(*name - L'0');
		digits += 1;
		name += 1;
	}
	return digits > 0 ? number : -1;
}

// The game's "Button %1!d!" with the number in it. The placeholder is the game's own message format; a text without one gets the number after it.
static void append_button(wchar_t* out, int capacity, const wchar_t* format, unsigned number) {
	static const wchar_t* const placeholders[] = { L"%1!d!", L"%d" };
	for (size_t index = 0; index < sizeof(placeholders) / sizeof(placeholders[0]); index++) {
		int at = find(format, placeholders[index]);
		if (at >= 0) {
			for (int copied = 0; copied < at; copied++) {
				wchar_t one[2] = { format[copied], L'\0' };
				append(out, capacity, one);
			}
			append_number(out, capacity, number);
			append(out, capacity, format + at + length_of(placeholders[index]));
			return;
		}
	}
	append(out, capacity, format);
	append(out, capacity, L" ");
	append_number(out, capacity, number);
}

void keytext_control(const KeyControl* control, const KeyWords* words, wchar_t* out, int capacity) {
	if (capacity <= 0) {
		return;
	}
	out[0] = L'\0';
	const wchar_t* shown = control->display != NULL && control->display[0] ? control->display : (control->name != NULL ? control->name : L"");
	if (control->device == KEY_DEVICE_KEYBOARD) {
		keytext_key(shown, control->code, out, capacity);
		return;
	}
	if (control->device == KEY_DEVICE_MOUSE) {
		int number = button_number(control->name);
		append(out, capacity, words->mouse);
		append(out, capacity, L" ");
		if (control->object == KEY_OBJECT_AXIS) {
			append(out, capacity, control->on_from < 0.0f ? words->wheel_down : words->wheel_up);
		} else if (control->object == KEY_OBJECT_BUTTON && number >= 0) {
			append_button(out, capacity, words->button, (unsigned)number);
		} else {
			append(out, capacity, shown);
		}
		return;
	}

	// A game controller: the game's word for it, then the control's own name.
	append(out, capacity, words->gamepad);
	append(out, capacity, L" ");
	append(out, capacity, shown);
}

void keytext_join(wchar_t* list, int capacity, const wchar_t* name) {
	if (capacity <= 0 || name == NULL || !name[0]) {
		return;
	}
	if (list[0]) {
		append(list, capacity, L" or ");
	}
	append(list, capacity, name);
}

// Patch 1.08's default profile (profiledatabase/Defaults.Gamdb00p, category Bindings), for the actions the mod's texts name.
static const struct {
	const wchar_t* action;
	const wchar_t* key;
} default_keys[] = {
	{ L"Forward", L"W" }, { L"Backward", L"S" }, { L"StrafeLeft", L"A" }, { L"StrafeRight", L"D" },
	{ L"TurnLeft", L"Left" }, { L"TurnRight", L"Right" }, { L"LookUp", L"Up" }, { L"LookDown", L"Down" }, { L"CenterView", L"End" },
	{ L"Jump", L"Space" }, { L"Duck", L"C" }, { L"LeanLeft", L"Q" }, { L"LeanRight", L"E" },
	{ L"Activate", L"F" }, { L"Fire", L"Mouse Button 0" }, { L"Alt-Fire", L"Mouse Button 1" }, { L"Reload", L"R" }, { L"ThrowGrenade", L"G" }, { L"ZoomIn", L"Shift" },
	{ L"SlowMo", L"Control" }, { L"MedKit", L"Z" }, { L"Flashlight", L"X" },
	{ L"NextWeapon", L"Mouse Wheel Down" }, { L"PreviousWeapon", L"Mouse Wheel Up" },
	{ L"Weapon_0", L"1" }, { L"Weapon_1", L"2" }, { L"Weapon_2", L"3" }, { L"Grenade_0", L"4" }, { L"Grenade_1", L"5" }, { L"Grenade_2", L"6" },
	{ L"Mission", L"M" }, { L"Status", L"Tab" },
};

const wchar_t* keytext_default_key(const wchar_t* action) {
	for (size_t index = 0; index < sizeof(default_keys) / sizeof(default_keys[0]); index++) {
		if (same_action(action, default_keys[index].action)) {
			return default_keys[index].key;
		}
	}
	return NULL;
}

// What an action's name may hold: the game's are letters, digits, a dash or an underscore ("Alt-Fire", "Weapon_0"), and one has a space.
static int action_character(wchar_t character) {
	return (character >= L'A' && character <= L'Z') || (character >= L'a' && character <= L'z') || (character >= L'0' && character <= L'9') || character == L'-' || character == L'_' || character == L' ';
}

int keytext_expand(const wchar_t* text, KeyLookup lookup, void* user, wchar_t* out, int capacity, int* unbound) {
	int replaced = 0;
	int length = 0;
	int sentence_start = 1;
	if (unbound != NULL) {
		*unbound = 0;
	}
	if (capacity <= 0) {
		return 0;
	}
	while (*text && length < capacity - 1) {
		if (*text == L'|') {
			int size = 0;
			while (text[1 + size] && text[1 + size] != L'|' && action_character(text[1 + size]) && size < KEYTEXT_ACTION_CAPACITY) {
				size += 1;
			}
			if (size > 0 && size < KEYTEXT_ACTION_CAPACITY && text[1 + size] == L'|') {
				wchar_t action[KEYTEXT_ACTION_CAPACITY];
				wchar_t words[KEYTEXT_WORDS_CAPACITY];
				for (int index = 0; index < size; index++) {
					action[index] = text[1 + index];
				}
				action[size] = L'\0';
				words[0] = L'\0';
				int found = lookup(action, words, KEYTEXT_WORDS_CAPACITY, user);
				if (found != KEYTEXT_UNKNOWN) {
					words[KEYTEXT_WORDS_CAPACITY - 1] = L'\0';
					if (found == KEYTEXT_UNBOUND || !words[0]) {
						words[0] = L'\0';
						append(words, KEYTEXT_WORDS_CAPACITY, KEYTEXT_NO_KEY);
						if (unbound != NULL) {
							*unbound += 1;
						}
					}
					if (sentence_start && words[0] >= L'a' && words[0] <= L'z') {
						words[0] = (wchar_t)(words[0] - L'a' + L'A');
					}
					for (int index = 0; words[index] && length < capacity - 1; index++) {
						out[length++] = words[index];
					}
					replaced += 1;
					sentence_start = 0;
					text += size + 2;
					continue;
				}
			}
		}
		if (*text == L'.' || *text == L'!' || *text == L'?') {
			sentence_start = 1;
		} else if (*text != L' ' && *text != L'\n' && *text != L'\r' && *text != L'\t') {
			sentence_start = 0;
		}
		out[length++] = *text++;
	}
	out[length] = L'\0';
	return replaced;
}
