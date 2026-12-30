// controls.h: the mod's actions as commands in the game's own Controls list (controls.c, docs/controls.md).

#pragma once

#include <stdint.h>
#include <wchar.h>

#include "build_108.h"

enum ControlAction {
	CONTROL_NEXT,
	CONTROL_PREVIOUS,
	CONTROL_FACE,
	CONTROL_SURROUNDINGS,
	CONTROL_STATUS,
	CONTROL_ACTION_COUNT
};

// From DllMain: asks the loader to say when GameClient.dll maps, so the mod's rows go into the game's command list at the one safe moment.
void controls_early_install(void);

// Once GameClient.dll's hooks are in: logs whether the rows went in, and hooks their names if that hasn't happened yet.
void controls_install(uintptr_t game_client_base);

// Whether one of the game's own commands is held right now, read through the player's own bindings whatever keys they chose (the GAME_COMMAND_ numbers in build_108.h, which the generator reads out of the game's own command list). 1 held, 0 not, -1 if the command has no binding that can be read.
int controls_game_command(int command);

// The keys the player has right now for an action of the game's Controls list, in words for speech, with "or" between two: "W", "Right Shift", "semicolon", "Mouse Button 0". The action is named as the game's hint texts name it ("Forward", "Alt-Fire", "CenterView") or is one of the mod's own ("AccessFaceThing"); case doesn't matter. Answers as keytext.h's lookups do: KEYTEXT_FOUND with the words in out, KEYTEXT_UNBOUND for a game action with no key (a mod action with none still has its fixed key, and that is named), KEYTEXT_UNKNOWN for a name that is no action. source, if given, says where the words came from: the player's own binding; a mod action's fixed key, because it has no binding; the key the game starts the action on, because the game's command list couldn't be read; or a stand-in (the fixed or the starting key again), because the action is bound but the engine wouldn't name the key. keys.c logs which, so a first game run shows whether the names are the player's.
enum { CONTROLS_KEYS_BOUND, CONTROLS_KEYS_FIXED, CONTROLS_KEYS_USUAL, CONTROLS_KEYS_UNNAMED };
int controls_keys(const wchar_t* action, wchar_t* out, int capacity, int* source);

// Whether the player has any binding for an action in the game's Controls (if not, its fixed key works).
int controls_bound(int action);

// Whether a key pressed in play should still act as the mod's fixed key: no if its action has a binding of its own in the game's Controls.
int controls_fixed_key_allowed(int key);

// An action's fixed key (Page Down, Page Up, Home, semicolon, apostrophe).
int controls_fixed_key(int action);

// Each menu frame (game thread): hooks the actions' names if that hasn't happened yet, and logs the keyboard's keys once.
void controls_menu_frame(void);

// Once a frame: a bit per action whose binding was pressed since the last frame (only counted in play).
int controls_poll(int in_play);

// At the first menu, once ever: gives each unbound action its usual key, if no game command uses it, and saves the profile as the Controls screen does.
void controls_seed_defaults(void);
