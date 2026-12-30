// aimcue.h: the aim sound's logic: once the player has faced a thing to shoot or break, which sound says where the view is against it, and when. Plain logic with no game in it, so tools/test_logic.c runs it offline; nav.c feeds it the view and the thing once a frame, and audio.c plays what it asks for.
//
// Why: every shot in F.E.A.R. kicks the view, and nothing brings it back. A sighted player sees the crosshair leave the target and pulls it back without thinking. This is that, for the ear, so the kick can be told instead of being taken away from a player who can't see it.
//
// While the view's own line is on the thing: a soft two-note tone, again and again. Once it's off: short beeps instead, from the side the thing is on, rising if the thing is above the view, falling if it's below, flat if it's level with it, and coming faster the closer the view is. The change from the tone to the beeps, or back, is heard at once. Every sound is a short one-off, because the game's sound engine can't change a playing sound's pitch, and one-off cues are what the help can play while it has the game paused.
//
// The sound has a session. It starts when a turn ends on the thing, or when a shot is fired with the view near the picked thing. It goes on while there is something to tell, and ends by itself when nothing has happened for a while or the view has been turned well away, so it is never a drone.

#pragma once

#include <stdint.h>

enum AimSound {
	AIM_SOUND_NONE,

	// The view's own line is on the thing.
	AIM_SOUND_ON,

	// It's off, and the thing is above the view, below it, or level with it and to one side.
	AIM_SOUND_UP,
	AIM_SOUND_DOWN,
	AIM_SOUND_LEVEL,
	AIM_SOUND_COUNT
};

enum AimEnd {
	AIM_END_NONE,

	// Nothing has happened for a while: no shot, the view neither left the thing nor came back to it, and while off it the view didn't move against it.
	AIM_END_QUIET,

	// The view has been turned well away from the thing.
	AIM_END_AWAY
};

// How often the tone repeats while the view is on the thing, and the beeps' slowest and fastest pace, at these angles between the view and the thing's middle and beyond.
#define AIM_ON_EVERY_MS 280
#define AIM_BEEP_SLOWEST_MS 520
#define AIM_BEEP_FASTEST_MS 150
#define AIM_FAR_DEGREES 12.0f
#define AIM_NEAR_DEGREES 1.0f

// No two sounds closer together than this, however fast the view flickers on and off the thing's edge.
#define AIM_MINIMUM_GAP_MS 110

// The session ends this long after the last shot or the last time the view left the thing or came back to it, or once the view has been this far from it for this long.
#define AIM_QUIET_AFTER_MS 8000
#define AIM_AWAY_DEGREES 35.0f
#define AIM_AWAY_MS 600

// However often the view flickers on and off the thing's edge, a session that has seen no shot for this long is over.
#define AIM_LONGEST_MS 30000

// While the view is off the thing, the thing moving this far against the view (up, down or sideways) since the session last had a reason to go on is another reason: the player is steering back to it, or it is moving. The first run in the game (Dec 29) went silent eight seconds after the view left a board, with the view still being steered, and would have said nothing when it came back onto the board.
#define AIM_SEARCH_DEGREES 1.0f

// A beep rises or falls when the thing is at least this far above or below the view, and at least this share of how far it is to the side. Otherwise it's flat.
#define AIM_RISE_FLOOR_DEGREES 0.2f
#define AIM_RISE_SHARE 0.35f

// Where a beep sounds from: the thing's angle to the side, made this many times wider so a few degrees can be heard, up to this far round. Under the floor it sounds from straight ahead.
#define AIM_PAN_GAIN 8.0f
#define AIM_PAN_MOST_DEGREES 80.0f
#define AIM_SIDE_FLOOR_DEGREES 0.15f

typedef struct AimCue {
	int live;

	// When the session last had a reason to go on, and when it started or last saw a shot.
	uint32_t renewed;
	uint32_t anchored;

	// The last sound played, and when (sounded is 0 until the session's first).
	int sounded;
	int last_sound;
	uint32_t last_at;

	// Whether the view was well away at the last step, and since when.
	int away;
	uint32_t away_since;

	// While the view is off the thing: where the thing was against the view when the session last had a reason to go on (searching is 0 until that has been noted).
	int searching;
	float searched_side;
	float searched_rise;
} AimCue;

typedef struct AimCueInput {
	// The view's own line is on the thing.
	int on_target;

	// Where the thing's middle is against the view, in degrees: to the right of it (negative: to the left), above it (negative: below), and the whole angle between them.
	float side_degrees;
	float rise_degrees;
	float off_degrees;
} AimCueInput;

typedef struct AimCueOutput {
	// One of AimSound: AIM_SOUND_NONE on most frames.
	int sound;

	// Where it sounds from, in degrees to the right of straight ahead (negative: to the left).
	float pan_degrees;

	// One of AimEnd: not AIM_END_NONE when the session has just ended.
	int ended;
} AimCueOutput;

// A session starts, and its first sound comes at the next step.
void aimcue_start(AimCue* cue, uint32_t now);

// A shot was fired: the session has a reason to go on.
void aimcue_renew(AimCue* cue, uint32_t now);

void aimcue_stop(AimCue* cue);

// Once a frame while a session is live. now is a millisecond clock (it may wrap).
void aimcue_step(AimCue* cue, const AimCueInput* input, uint32_t now, AimCueOutput* output);

// How long between beeps with the view this far off the thing's middle.
uint32_t aimcue_beep_every(float off_degrees);

// Whose tilt was that? After an aim the mod levels the view again once the player walks on, unless the player has tilted the view themselves since: their own tilt is never touched. With the game's kick back, a shot tilts the view too, and that isn't the player's doing. The kick comes in the frame the weapon fires; the mod learns of a shot from the ammo count, which may be a frame earlier or later. So whatever the view does just after a shot is the shot's, and a tilt with no shot known yet waits a moment for one to turn up.
enum AimTilt {
	// The view is where the aim left it.
	AIM_TILT_SAME,

	// It has moved, and it isn't known yet whose doing that was: do nothing this frame.
	AIM_TILT_WAIT,

	// A shot's kick: take the view as it is now for where the aim left it.
	AIM_TILT_KICK,

	// The player's own: leave the view alone from here on.
	AIM_TILT_OWN
};

#define AIM_KICK_AFTER_SHOT_MS 300
#define AIM_KICK_GRACE_MS 250

// tilted: the view's tilt is no longer where the aim left it, and has been so for tilted_ms. shot_known and since_shot_ms: the last shot seen. kicks: whether shots kick the view at all (they don't while steady aim is on, and then a tilt is the player's own at once, as it always was).
int aimcue_tilt(int tilted, uint32_t tilted_ms, int shot_known, uint32_t since_shot_ms, int kicks);
