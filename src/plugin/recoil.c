// recoil.c is steady aim: while it's on, the view stays where the player put it when a shot is fired.
//
// Every shot in F.E.A.R. kicks the view: CPlayerMgr::StartWeaponRecoil turns the camera by a random amount in the frame the weapon fires, mostly upward (the pistol: between 2.1 degrees up and 0.7 down, and up to 0.46 to either side), and nothing ever turns it back. A sighted player pulls the crosshair down again without thinking. A player who can't see it can't: measured in the game on Dec 28, six pistol shots with no key touched left the view 7 degrees high, a metre above a target 8 metres away. The first ten shots anybody fired with this mod were lost, partly this way.
//
// The game has its own console variables for this, read on every shot. The kick is the weapon's kick times CamRecoilScale; the kick times CamRecoilFactor is then added to a running recoil value, which widens the spread of the next shots and fades with time. So with steady aim on, the mod makes CamRecoilScale a thousand times smaller and CamRecoilFactor a thousand times larger: the view moves a thousandth as far, and the spread grows exactly as the game has it (their product is unchanged), so firing fast still costs accuracy as it does for everyone. Nothing is patched; the variables last until the game closes, and the game doesn't save them.
//
// Steady aim is a choice on the Accessibility page, since a player may want the recoil told and not taken away. With it off, the mod puts the game's own two values back and every shot kicks as the game has it; the aim sound (aimcue.h) is then what tells the player that the view has left the thing they picked.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>

#include "build_108.h"
#include "engine.h"
#include "log.h"
#include "memory.h"
#include "recoil.h"
#include "settings.h"
#include "tips.h"

#define KICK_SHARE 0.001f
#define CHECK_MS 5000

static uintptr_t game_client = 0;

// Whether the game's two variables hold the mod's values now, what the mod set them to, and what the game had before.
static int applied = 0;
static float set_scale = -1.0f;
static float set_factor = -1.0f;
static float stock_scale = -1.0f;
static float stock_factor = -1.0f;
static int failure_logged = 0;
static int off_logged = 0;
static int last_wanted = -1;
static DWORD last_check = 0;

void recoil_install(uintptr_t game_client_base) {
	game_client = game_client_base;
}

int recoil_value(float* value) {
	uint32_t player_manager = 0;
	return game_client != 0 && memory_read_u32(game_client + PLAYER_MANAGER_GLOBAL, &player_manager) && player_manager != 0 && memory_read(player_manager + PLAYER_CURRENT_RECOIL, value, 4);
}

static int same(float a, float b) {
	return fabsf(a - b) <= 0.0001f * fmaxf(fabsf(a), fabsf(b));
}

// Steady aim was turned off: the game's own values go back. If the game has set its variables afresh since (they no longer hold what the mod set), they're the game's own already and are left alone.
static void give_back(float scale, float factor) {
	applied = 0;
	if (!same(scale, set_scale) || !same(factor, set_factor)) {
		log_line("recoil: steady aim is off, and the game's CamRecoilScale (%g) and CamRecoilFactor (%g) are no longer what the mod set, so they're left as they are", scale, factor);
	} else if (!engine_set_console_float("CamRecoilScale", stock_scale) || !engine_set_console_float("CamRecoilFactor", stock_factor)) {
		log_line("recoil: steady aim is off, but the game didn't take its own values back for CamRecoilScale and CamRecoilFactor, so the view may still not kick");
		return;
	} else {
		log_line("recoil: steady aim is off, so a shot kicks the view as the game has it again (CamRecoilScale back to %g, CamRecoilFactor back to %g)", stock_scale, stock_factor);
	}
	tips_later("steady_aim_off", "With Steady aim off, each shot kicks your view, as the game does for everyone. The aim sound tells you when your view has left the thing you picked, and |AccessFaceThing| aims at it again.");
}

// Checked at the first free moment, at once when the player has changed the setting, and every few seconds besides, in case the game sets its variables afresh (they're made when the player manager starts).
void recoil_tick(int free_to_move) {
	float scale = 0.0f;
	float factor = 0.0f;
	int wanted = settings.steady_aim != 0;
	DWORD now = GetTickCount();
	if (!free_to_move) {
		return;
	}
	int changed = wanted != last_wanted;
	last_wanted = wanted;
	if (!wanted && !applied) {
		if (!off_logged) {
			off_logged = 1;
			log_line("recoil: steady aim is off, so shots kick the view as the game has it");
		}
		return;
	}
	if (!changed && last_check != 0 && now - last_check < CHECK_MS) {
		return;
	}
	last_check = now;
	if (!engine_console_float("CamRecoilScale", &scale) || !engine_console_float("CamRecoilFactor", &factor)) {
		if (!failure_logged) {
			failure_logged = 1;
			log_line("recoil: the game's CamRecoilScale and CamRecoilFactor can't be read, so shots kick the view as the game has it");
		}
		return;
	}
	if (!wanted) {
		give_back(scale, factor);
		return;
	}
	// Already the mod's values: nothing to do. (Also if they were never given back: making them smaller a second time would be wrong.)
	if (set_scale >= 0.0f && same(scale, set_scale) && same(factor, set_factor)) {
		if (!applied) {
			applied = 1;
			off_logged = 0;
			log_line("recoil: steady aim is on, and the game's CamRecoilScale and CamRecoilFactor still hold the mod's values");
		}
		return;
	}
	if (scale <= 0.0f || factor <= 0.0f) {
		if (!failure_logged) {
			failure_logged = 1;
			log_line("recoil: the game's CamRecoilScale is %g and CamRecoilFactor %g, which the mod leaves alone", scale, factor);
		}
		return;
	}
	float new_scale = scale * KICK_SHARE;
	float new_factor = factor / KICK_SHARE;
	if (!engine_set_console_float("CamRecoilScale", new_scale) || !engine_set_console_float("CamRecoilFactor", new_factor)) {
		if (!failure_logged) {
			failure_logged = 1;
			log_line("recoil: the game didn't take new values for CamRecoilScale and CamRecoilFactor, so shots kick the view as the game has it");
		}
		return;
	}
	applied = 1;
	off_logged = 0;
	stock_scale = scale;
	stock_factor = factor;
	set_scale = new_scale;
	set_factor = new_factor;
	log_line("recoil: steady aim is on, so a shot now kicks the view a thousandth as far (CamRecoilScale %g to %g) and widens the next shots' spread as before (CamRecoilFactor %g to %g)", scale, new_scale, factor, new_factor);
}
