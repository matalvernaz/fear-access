// hidden.h: a test run of the game that the person at the computer neither sees nor hears (tools/drive/drive.py start --hidden), so the mod can be tested while they do something else. The game runs on a desktop of its own, and in such a run the mod says nothing through the screen reader, takes its window as the one in front, and has its test channel on.

#pragma once

#include <stdint.h>

// 1 if this game was started as a hidden test run. It is told by the launch alone: the test tool starts the game with FEAR_ACCESS_HIDDEN_RUN=1 in the game's own environment. No file can switch it on, so a run that died can't leave a player with a game that doesn't speak.
int hidden_run(void);

// Called once as the plugin loads, before the game has started its renderer or its input. In a hidden run it gets between the game's program and Windows in four places (hidden.c says why for each): the game's Direct3D device gets a reset that works on the kind of device a hidden desktop allows, the game's changes to the session's Sticky Keys, Toggle Keys and Filter Keys are held back, so is its low-level keyboard hook, and nothing in the game's process can cage the pointer. Outside a hidden run it does nothing at all.
void hidden_early_install(void);

// Writes to the log which of those went in. Called once the log is open, after the lines every hidden run's log begins with.
void hidden_report(void);

// Whether a key is down right now. Windows answers that, except in a hidden test run: there it has no answer (GetAsyncKeyState gives nothing on a desktop that isn't the one in use), and no key is down that the test didn't press. The test presses keys by posting key messages to the game's window, so the mod's key hooks tell hidden_note_key of every press and release the game is given, and in a hidden run the answer comes from those.
int hidden_key_down_now(int virtual_key);
void hidden_note_key(int virtual_key, int down);

// The game's actions (walking, Fire, the rows in its Controls list) aren't read from key messages but from the engine's input devices, once a frame. In a hidden run the devices are the test's (hidden.c, part 4): the real keyboard and mouse never reach the game, and a key is held only because the test asked. hidden_game_code is told where the game's code is once the mod has found it; hidden_frame is called once a frame from wherever the mod runs once a frame, and puts the test's devices in at the first chance. Both do nothing outside a hidden run.
void hidden_game_code(uintptr_t game_client_base);
void hidden_frame(void);

// The test holds a keyboard key (named by its scan code as DirectInput has it: 0x11 is W, 0xC8 the Up arrow), or every control bound to one of the game's commands, for a number of milliseconds; none at all lets go. A hold always ends by itself. Each returns how many controls are now held for it; 0 also outside a hidden run.
int hidden_hold_key(uint32_t scan_code, uint32_t milliseconds);
int hidden_hold_command(uint32_t command, uint32_t milliseconds);
void hidden_release_keys(void);
