// help.c is F1, the mod's help. In play, F1 opens a help menu and pauses the game exactly as the game pauses for its own popups (CMessageBox: pause only if it isn't paused already, unpause only what it paused). While the game is paused its key bindings, mouse and sounds stop, and game.c hands the help every key press and release before the game sees it, so the arrows move through the help instead of turning you. Up and Down move through a section (Page Down and Page Up too), Left and Right change section, Home and End go to its first and last entry, Enter plays the sound an entry describes, and Escape or F1 closes the help and the game carries on. In a menu or popup, F1 says the keys that work there.
// The sections below are the one place the mod's keys and sounds are listed for the player. No entry names a key the player can change: it names the action between bars (keytext.h), and the key the player has for it goes in as the entry is said. The keys that can't be changed are written out: F1, Escape, F5, F9, and the help's own.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

#include "audio.h"
#include "engine.h"
#include "gui.h"
#include "help.h"
#include "hidden.h"
#include "keys.h"
#include "log.h"
#include "nav.h"
#include "settings.h"
#include "speech.h"
#include "walls.h"

enum GlossarySound { SOUND_NONE, SOUND_SIDE, SOUND_AHEAD, SOUND_OPENING, SOUND_CLOSING, SOUND_BLOCKED, SOUND_AIM_ON, SOUND_AIM_OFF };

typedef struct HelpEntry {
	const wchar_t* text;
	int sound;
} HelpEntry;

static const HelpEntry mod_keys[] = {
	{ L"F1 opens this help and pauses the game. Up and Down move through it, Left and Right change section, Enter plays a sound, and Escape or F1 closes it. In a menu, F1 says the keys that work there.", SOUND_NONE },
	{ L"|AccessNextThing| and |AccessPreviousThing| step through things near you, nearest first: doors, switches, people, pickups, and boards or vent covers you can break, with their distance and direction, and what is in the way if something is. Locked ones say so. A door that's opened elsewhere opens by a switch or by itself, so Use, |Activate|, does nothing on it. Break boards and vent covers with Melee, |Alt-Fire|, or shoot them with Fire, |Fire|.", SOUND_NONE },
	{ L"|AccessFaceThing| turns you to face the thing you picked and aims at it, up or down too, so a shot or a hit lands on it, then says it again. For a board or an enemy it adds clear shot, or in reach when a Melee hit will land, or what is in the way, and the aim sound then tells you whether your view is still on it. When a board breaks, the next one of its stack is picked for you. When you walk on, your view goes level again.", SOUND_NONE },
	{ L"Firing doesn't move your view while Steady aim is on, in Options, Accessibility. With it off, each shot kicks your view up a little, as the game does for everyone, and the aim sound tells you when your view has left the thing you picked.", SOUND_NONE },
	{ L"|AccessSurroundings| says how far the walls are around you, and the floor below. A door, a board or another thing the scanner knows is named.", SOUND_NONE },
	{ L"|AccessStatus| says your health, armour and ammo.", SOUND_NONE },
	{ L"These keys are yours to change, like the game's own: open Options, Controls, Configure controls, then Status. This help always says the keys you have set.", SOUND_NONE },
};

static const HelpEntry sounds[] = {
	{ L"A soft hiss on one side is a wall beside you, louder as you get closer. Enter plays it on the left, then on the right.", SOUND_SIDE },
	{ L"A low hum is a wall ahead. It gets louder as you get closer. Enter plays it.", SOUND_AHEAD },
	{ L"A whoosh on one side means the space opens up there, like a doorway. Enter plays it.", SOUND_OPENING },
	{ L"A soft pop on one side means a wall closes in again there. Enter plays it.", SOUND_CLOSING },
	{ L"A thump means something is stopping you as you walk forward. If it's a thing and not a wall, its name is said after it, or something low for a thing that only comes up to your legs or waist. Enter plays it.", SOUND_BLOCKED },
	{ L"A soft tone, again and again, after |AccessFaceThing|: your view is on the thing you picked. It stops by itself after a few seconds, and a shot starts it again. Enter plays it.", SOUND_AIM_ON },
	{ L"Short beeps in the tone's place: your view has left the thing. A rising beep means the thing is above your view, a falling beep means it is below, and a flat beep means it is level with it. They come from the side it is on, and faster as your view gets closer. |AccessFaceThing| aims at it again. Enter plays falling, then flat, then rising.", SOUND_AIM_OFF },
};

// The game's keys, as the player has them now. Each is named as the game's own Controls screen names it (Forward, Step left, Center view, Use, Melee, SlowMo: its row labels, read from the game's string database), then the key, so a player can find the same words there to change it. An action with no key is said as unassigned, the Controls screen's own word, and keys.c adds where to give it one. Escape, F5 and F9 can't be changed in the game.
static const HelpEntry game_keys[] = {
	{ L"Forward, |Forward|. Backward, |Backward|. Step left, |StrafeLeft|. Step right, |StrafeRight|.", SOUND_NONE },
	{ L"Turn left, |TurnLeft|. Turn right, |TurnRight|. Look up, |LookUp|. Look down, |LookDown|. Center view, |CenterView|, looks straight ahead again.", SOUND_NONE },
	{ L"Jump, |Jump|. Crouch, |Duck|, and the same again stands you up. Lean left, |LeanLeft|. Lean right, |LeanRight|.", SOUND_NONE },
	{ L"Use, |Activate|, opens doors, works switches and picks things up.", SOUND_NONE },
	{ L"Fire, |Fire|. Melee, |Alt-Fire|. Reload, |Reload|. Throw grenade, |ThrowGrenade|. Aim or zoom, |ZoomIn|.", SOUND_NONE },
	{ L"SlowMo, |SlowMo|, slows time. Use medkit, |MedKit|. Flashlight, |Flashlight|.", SOUND_NONE },
	{ L"Next weapon, |NextWeapon|. Previous weapon, |PreviousWeapon|. Weapon slots 1 to 3, |Weapon_0|, |Weapon_1| and |Weapon_2|. Select frag grenade, |Grenade_0|. Select proximity grenade, |Grenade_1|. Select remote bomb, |Grenade_2|.", SOUND_NONE },
	{ L"Mission status, |Mission|, shows the mission and your objective. Escape opens the game menu, to skip a scene, save, load or quit. F5 saves quickly, and F9 loads the quick save.", SOUND_NONE },
	{ L"To change a key, open Options, Controls, Configure controls. Its lists are Movement, Interaction, Inventory and Status. Fire and Melee are in Interaction. Look up, Look down and Center view are in Status, and so are the mod's keys. Mouse Button 0 is the left mouse button and Mouse Button 1 the right one.", SOUND_NONE },
};

static const struct {
	const wchar_t* name;
	const HelpEntry* entries;
	int count;
} sections[] = {
	{ L"Accessibility keys", mod_keys, (int)(sizeof(mod_keys) / sizeof(mod_keys[0])) },
	{ L"Sounds", sounds, (int)(sizeof(sounds) / sizeof(sounds[0])) },
	{ L"Game keys", game_keys, (int)(sizeof(game_keys) / sizeof(game_keys[0])) },
};

#define SECTION_COUNT ((int)(sizeof(sections) / sizeof(sections[0])))

static int open = 0;
static int paused_by_help = 0;
static int section = 0;
static int entry = 0;
static int ticked_while_open = 0;

// Every key the help takes stays the help's from its press until its release (the key-up hook), or until a frame sees it let go, in case the release never comes. So a held F1 or Escape doesn't open and close the help over and over, a key still held when the help closes doesn't reach the game as repeats, and no release of a key pressed in the help reaches the game afterwards (F5's quick save and F9's quick load act on release).
#define KEY_SLOTS 256
static volatile LONG taken[KEY_SLOTS];
static int keys_back_on_logged = 0;

// The glossary's wall sounds play for a moment, then fade: through the help's own constant sound (LOOP_DEMO), as for a wall half a metre away on that side.
#define PI 3.14159265f
#define GLOSSARY_MS 1500
static int glossary_step = 0;
static DWORD glossary_at = 0;
static int glossary_sound = SOUND_NONE;

// The aim sound's two entries play a short run of its one-off cues, a moment apart, from straight ahead.
#define AIM_RUN_MS 320
static const int aim_on_run[] = { CUE_AIM_ON, CUE_AIM_ON, CUE_AIM_ON };
static const int aim_off_run[] = { CUE_AIM_DOWN, CUE_AIM_DOWN, CUE_AIM_LEVEL, CUE_AIM_LEVEL, CUE_AIM_UP, CUE_AIM_UP };

// Room for the longest entry with every key in it spelled out.
#define ENTRY_CAPACITY 1280

static void say_entry(int with_section, int interrupt) {
	static wchar_t words[ENTRY_CAPACITY];
	static wchar_t text[ENTRY_CAPACITY + 96];
	const HelpEntry* item = &sections[section].entries[entry];
	int capacity = (int)(sizeof(text) / sizeof(text[0]));

	// The keys the player has now, each time the entry is said: they may have been changed since the help was last open.
	keys_expand(item->text, words, ENTRY_CAPACITY);
	if (with_section) {
		_snwprintf(text, (size_t)capacity, L"%ls. %ls %d of %d.", sections[section].name, words, entry + 1, sections[section].count);
	} else {
		_snwprintf(text, (size_t)capacity, L"%ls %d of %d.", words, entry + 1, sections[section].count);
	}
	text[capacity - 1] = L'\0';
	speech_say_wide(text, interrupt);
}

static void glossary_play_loop(int sound, float angle) {
	glossary_at = GetTickCount() + GLOSSARY_MS;
	audio_loop(LOOP_DEMO, sound, angle, WALL_DEMO_DISTANCE_CM, WALL_DEMO_PRESENCE);
}

static void stop_glossary(void) {
	audio_stop_loop(LOOP_DEMO);
	glossary_step = 0;
	glossary_sound = SOUND_NONE;
}

// Plays the next cue of an aim entry's run. Returns 0 once the run is over.
static int play_aim_run(void) {
	int on = glossary_sound == SOUND_AIM_ON;
	int count = on ? (int)(sizeof(aim_on_run) / sizeof(aim_on_run[0])) : (int)(sizeof(aim_off_run) / sizeof(aim_off_run[0]));
	if (glossary_step >= count) {
		return 0;
	}
	audio_play(on ? aim_on_run[glossary_step] : aim_off_run[glossary_step], 0.0f, on ? NAV_AIM_TONE_LEVEL : NAV_AIM_BEEP_LEVEL, 1.0f);
	glossary_step += 1;
	glossary_at = GetTickCount() + AIM_RUN_MS;
	return 1;
}

// Each sound as it plays in the game: the side hiss and the ahead hum as for a wall half a metre away, the one-off cues at their own levels and sides.
static void play_glossary(int sound) {
	stop_glossary();
	if (audio_status() < 0) {
		speech_say("The accessibility sounds are off, so there's nothing to play. The log says why.", 1);
		return;
	}
	switch (sound) {
	case SOUND_SIDE:
		glossary_sound = sound;
		glossary_step = 1;
		glossary_play_loop(SOUND_HISS, -PI / 2.0f);
		break;
	case SOUND_AHEAD:
		glossary_sound = sound;
		glossary_step = 1;
		glossary_play_loop(SOUND_HUM, 0.0f);
		break;
	case SOUND_OPENING:
		audio_play(CUE_OPENING, -0.9f, 0.7f, 1.0f);
		break;
	case SOUND_CLOSING:
		audio_play(CUE_CLOSING, -0.9f, 0.6f, 1.0f);
		break;
	case SOUND_BLOCKED:
		audio_play(CUE_BLOCKED, 0.0f, 0.9f, 1.0f);
		break;
	case SOUND_AIM_ON:
	case SOUND_AIM_OFF:
		if (settings.aim_sound <= 0) {
			speech_say("The aim sound is turned off. Its level is Aim sound, on the Accessibility page of the game's Options.", 1);
			break;
		}
		glossary_sound = sound;
		play_aim_run();
		break;
	default:
		break;
	}
}

static void close_help(int announce) {
	stop_glossary();
	open = 0;
	if (paused_by_help) {
		paused_by_help = 0;
		engine_pause_game(0);
	}
	log_line("help: closed");
	if (announce) {
		speech_say("Help closed.", 1);
	}
}

static void take_key(int key) {
	if (key > 0 && key < KEY_SLOTS) {
		InterlockedExchange(&taken[key], 1);
	}
}

int help_is_open(void) {
	return open;
}

void help_cancel(int unpause) {
	if (!open) {
		return;
	}
	if (!unpause && paused_by_help) {
		paused_by_help = 0;
		log_line("help: play stopped under it, and the game handles the pause from here");
	}
	close_help(0);
}

int help_held(int key) {
	return key > 0 && key < KEY_SLOTS && taken[key] != 0;
}

int help_key_released(int key) {
	return key > 0 && key < KEY_SLOTS && InterlockedExchange(&taken[key], 0) != 0;
}

void help_open_in_play(void) {
	take_key(VK_F1);

	// The walls' sounds stop before the game pauses: paused, they'd only come back stale. The walls start them again once play is free.
	audio_stop_loops();
	section = 0;
	entry = 0;
	ticked_while_open = 0;

	// As the game's own popups do: pause only if the game isn't paused already, and so unpause only what the help paused.
	paused_by_help = !engine_game_paused() && engine_pause_game(1);
	open = 1;
	log_line("help: opened (%s)", paused_by_help ? "the help paused the game" : "the game was already paused, or couldn't be");
	speech_say(paused_by_help ? "Help, game paused." : "Help.", 1);
	say_entry(1, 0);
}

void help_menu_key(int key) {
	int count = sections[section].count;
	take_key(key);
	switch (key) {
	case VK_ESCAPE:
	case VK_F1:
		close_help(1);
		return;
	case VK_DOWN:
	case VK_NEXT:
		entry = (entry + 1) % count;
		say_entry(0, 1);
		return;
	case VK_UP:
	case VK_PRIOR:
		entry = (entry + count - 1) % count;
		say_entry(0, 1);
		return;
	case VK_RIGHT:
		section = (section + 1) % SECTION_COUNT;
		entry = 0;
		say_entry(1, 1);
		return;
	case VK_LEFT:
		section = (section + SECTION_COUNT - 1) % SECTION_COUNT;
		entry = 0;
		say_entry(1, 1);
		return;
	case VK_HOME:
		entry = 0;
		say_entry(0, 1);
		return;
	case VK_END:
		entry = count - 1;
		say_entry(0, 1);
		return;
	case VK_RETURN:
	case VK_SPACE:
		if (sections[section].entries[entry].sound != SOUND_NONE) {
			play_glossary(sections[section].entries[entry].sound);
		} else {
			say_entry(0, 1);
		}
		return;
	default:
		return;
	}
}

void help_screen_keys(int popup_visible) {
	if (popup_visible) {
		speech_say("In this popup, the arrow keys pick a button, Enter chooses it, and Escape cancels. If it asks for a name, type it; Backspace deletes.", 1);
	} else {
		speech_say("In menus, Up and Down move, Enter chooses, Left and Right change a setting, and Escape goes back. In play, F1 opens the help.", 1);
	}
}

void help_tick(int in_play) {
	for (int key = 1; key < KEY_SLOTS; key++) {
		if (taken[key] && !hidden_key_down_now(key)) {
			InterlockedExchange(&taken[key], 0);
		}
	}
	if (!open) {
		return;
	}
	if (!ticked_while_open) {
		ticked_while_open = 1;
		log_line("help: the game still updates while the help has it paused");
	}

	// The game's own player update can switch its key bindings back on before the server's pause arrives; while the help has the game paused they stay off.
	if (paused_by_help && engine_keep_game_keys_off() && !keys_back_on_logged) {
		keys_back_on_logged = 1;
		log_line("help: the game switched its keys back on under the help, so the help switched them off again (this is logged once)");
	}

	// A load, a death or a menu under the help ends it, so the game is never left paused.
	if (!in_play) {
		close_help(0);
		return;
	}
	if (glossary_step == 0 || (int)(GetTickCount() - glossary_at) < 0) {
		return;
	}

	if (glossary_sound == SOUND_AIM_ON || glossary_sound == SOUND_AIM_OFF) {
		if (!play_aim_run()) {
			stop_glossary();
		}
		return;
	}

	// The side hiss plays on the left, then on the right.
	if (glossary_sound == SOUND_SIDE && glossary_step == 1) {
		audio_stop_loop(LOOP_DEMO);
		glossary_step = 2;
		glossary_play_loop(SOUND_HISS, PI / 2.0f);
		return;
	}
	stop_glossary();
}
