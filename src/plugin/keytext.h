// keytext.h: the words for a key, and texts that name keys. Plain logic, with no game and no Windows in it (tools/test_logic.c checks it); controls.c reads the player's bindings and keys.c says the texts.
//
// The mod's spoken texts never name a key themselves, because the player can change every key in the game's Controls. They name the action between bars, exactly as the game's own hint texts do ("Press |Forward| to move forward."), with the action's name from the game's command list: "Forward", "Alt-Fire", "CenterView", or one of the mod's own, like "AccessFaceThing". keytext_expand puts the player's keys for the action in its place at the moment the text is said.

#pragma once

#include <stdint.h>
#include <wchar.h>

// The engine's kinds of device, and of the controls on one (ILTInput's EDeviceCategory and EDeviceObjectCategory).
enum KeyDevice { KEY_DEVICE_KEYBOARD, KEY_DEVICE_MOUSE, KEY_DEVICE_GAMEPAD };
enum KeyObject { KEY_OBJECT_AXIS, KEY_OBJECT_BUTTON, KEY_OBJECT_POV, KEY_OBJECT_RUMBLE };

// The game's own words for a control that isn't a keyboard key, from its string database: the Controls screen builds "Mouse Button 0" and "Mouse Wheel Up" from them. keytext_default_words has them as the English game does, for when they can't be read.
typedef struct KeyWords {
	const wchar_t* mouse;
	const wchar_t* wheel_up;
	const wchar_t* wheel_down;
	const wchar_t* button;
	const wchar_t* gamepad;
} KeyWords;

extern const KeyWords keytext_default_words;

// One control an action is bound to, as the engine describes it.
typedef struct KeyControl {
	int device;
	int object;
	// The engine's own name for the control ("W", "Button 0", "Wheel") and the name the game shows for it, which may be empty.
	const wchar_t* name;
	const wchar_t* display;
	// A keyboard key's scan code, which tells the number pad's minus, plus and star from the main keys'.
	uint32_t code;
	// The lowest value at which the binding counts as on: below zero is the mouse wheel turned down.
	float on_from;
} KeyControl;

#define KEYTEXT_ACTION_CAPACITY 64
#define KEYTEXT_WORDS_CAPACITY 160

// What is said in place of an action that has no key: the word the game's own Controls screen shows on such a row.
#define KEYTEXT_NO_KEY L"unassigned"

// A keyboard key's name in words a screen reader says properly: the engine names some keys by their sign (";", "'", "-") and some by a short form ("Esc", "Ctrl", "Num 7"), and a screen reader may say nothing at all for a sign on its own. Any other name comes through as it is.
void keytext_key(const wchar_t* name, uint32_t code, wchar_t* out, int capacity);

// A control's name as the game's Controls screen shows it (CScreenConfigure::GetControlName: a key by its name, a mouse button as "Mouse Button 0", the wheel as "Mouse Wheel Up" or "Mouse Wheel Down"), with keyboard keys made speakable.
void keytext_control(const KeyControl* control, const KeyWords* words, wchar_t* out, int capacity);

// Adds one more control's name to a list of them: "W", then "W or Up".
void keytext_join(wchar_t* list, int capacity, const wchar_t* name);

// The key the game gives an action on a new profile (its default profile database), in the same words, for when the player's bindings can't be read. NULL for an action the mod's texts never name, or one that starts without a key.
const wchar_t* keytext_default_key(const wchar_t* action);

// What a lookup answers for an action: it isn't one the game knows (the placeholder stays as written), it has no key, or its keys are in the buffer.
enum { KEYTEXT_UNKNOWN = -1, KEYTEXT_UNBOUND = 0, KEYTEXT_FOUND = 1 };
typedef int (*KeyLookup)(const wchar_t* action, wchar_t* out, int capacity, void* user);

// Copies text to out with every |Action| replaced by the lookup's words for it, or by "unassigned". Words that land at the start of a sentence get a capital. Returns how many placeholders were replaced; unbound, if given, gets how many of them had no key. The result always ends properly, cut short if out is too small.
int keytext_expand(const wchar_t* text, KeyLookup lookup, void* user, wchar_t* out, int capacity, int* unbound);
