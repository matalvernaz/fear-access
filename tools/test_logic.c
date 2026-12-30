// test_logic.c checks the parts of the plugin that are plain logic, with no game and no Windows in them, so build.cmd and build.sh can run them on every build. Each part is fed made-up moments (or ones taken from a session's log, where it says so) and must answer as written here. Passing says the logic does what was meant; it says nothing about how it sounds or feels in the game.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "../src/plugin/aimcue.h"
#include "../src/plugin/blocker.h"
#include "../src/plugin/keytext.h"
#include "../src/plugin/scenes.h"

static int failures = 0;

static void expect(int ok, const char* what) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	failures += !ok;
}

// A moment at which the game's flags change.
typedef struct Moment {
	uint32_t at;
	int story;
	int may_move;
	int carried;
} Moment;

// A line the player should hear, and the stretch of time it must fall in.
typedef struct Heard {
	int line;
	uint32_t from;
	uint32_t to;
} Heard;

// Steps the scene logic through a timeline one frame (16 ms) at a time from start to end, and checks that exactly the expected lines came, each in its window.
static void scenes_case(const char* what, uint32_t start, uint32_t end, const Moment* moments, int moment_count, const Heard* heard, int heard_count) {
	Scenes scenes;
	int story = 0;
	int may_move = 1;
	int carried = 0;
	int next = 0;
	int said = 0;
	int ok = 1;
	char detail[256] = "";
	scenes_reset(&scenes);
	for (uint32_t elapsed = 0; elapsed <= end - start; elapsed += 16) {
		uint32_t now = start + elapsed;
		while (next < moment_count && moments[next].at - start <= elapsed) {
			story = moments[next].story;
			may_move = moments[next].may_move;
			carried = moments[next].carried;
			next += 1;
		}
		int line = scenes_step(&scenes, story, may_move, carried, now);
		if (line == SCENE_LINE_NONE) {
			continue;
		}
		if (said >= heard_count || line != heard[said].line || elapsed < heard[said].from - start || elapsed > heard[said].to - start) {
			ok = 0;
			snprintf(detail, sizeof(detail), " (unexpected \"%s\" %u ms in)", scenes_text(line), (unsigned)elapsed);
		}
		said += 1;
	}
	if (said != heard_count) {
		ok = 0;
		snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail), " (%d lines, %d expected)", said, heard_count);
	}
	printf("%s scenes: %s%s\n", ok ? "ok  " : "FAIL", what, detail);
	failures += !ok;
}

static void test_scenes(void) {
	// As a played session's log had it: the opening's story mode came on 98 ms after play started, and ended 78 s after that, three skips in.
	const Moment opening[] = { { 0, 0, 1, 0 }, { 98, 1, 1, 0 }, { 78053, 0, 1, 0 } };
	const Heard opening_heard[] = { { SCENE_LINE_STORY, 98 + 300, 98 + 300 + 32 }, { SCENE_LINE_BACK, 78053 + 700, 78053 + 700 + 32 } };
	scenes_case("a new game: nothing for play starting, then the opening sequence and its end", 0, 90000, opening, 3, opening_heard, 2);

	// The same if the opening also locks the player's input, a few frames before or after story mode starts: still one line each way.
	const Moment locked_opening[] = { { 0, 0, 1, 0 }, { 50, 0, 0, 0 }, { 98, 1, 0, 0 }, { 78000, 1, 1, 0 }, { 78053, 0, 1, 0 } };
	const Heard locked_heard[] = { { SCENE_LINE_STORY, 50 + 300, 50 + 300 + 32 }, { SCENE_LINE_BACK, 78053 + 700, 78053 + 700 + 32 } };
	scenes_case("an opening that locks the input first: named as a story sequence, said once", 0, 90000, locked_opening, 5, locked_heard, 2);

	const Moment loaded[] = { { 0, 0, 1, 0 } };
	scenes_case("a save loaded into free play: nothing said", 0, 20000, loaded, 1, NULL, 0);

	const Moment into_scene[] = { { 0, 1, 0, 0 }, { 30000, 0, 1, 0 } };
	const Heard into_scene_heard[] = { { SCENE_LINE_STORY, 300, 332 }, { SCENE_LINE_BACK, 30700, 30732 } };
	scenes_case("a level that starts inside a sequence", 0, 40000, into_scene, 2, into_scene_heard, 2);

	// Cameras handing over through a frame or two of freedom, and scenes back to back half a second apart.
	const Moment cuts[] = { { 0, 0, 1, 0 }, { 2000, 1, 0, 0 }, { 5000, 0, 1, 0 }, { 5032, 1, 0, 0 }, { 9000, 0, 1, 0 }, { 9500, 1, 0, 0 }, { 15000, 0, 1, 0 } };
	const Heard cuts_heard[] = { { SCENE_LINE_STORY, 2300, 2332 }, { SCENE_LINE_BACK, 15700, 15732 } };
	scenes_case("cuts and back-to-back scenes: one start, one end", 0, 20000, cuts, 7, cuts_heard, 2);

	const Moment stun[] = { { 0, 0, 1, 0 }, { 3000, 0, 0, 0 }, { 3200, 0, 1, 0 } };
	scenes_case("input locked for a fifth of a second: not news", 0, 10000, stun, 3, NULL, 0);

	const Moment lock[] = { { 0, 0, 1, 0 }, { 3000, 0, 0, 0 }, { 6000, 0, 1, 0 } };
	const Heard lock_heard[] = { { SCENE_LINE_TAKEN, 3300, 3332 }, { SCENE_LINE_BACK, 6700, 6732 } };
	scenes_case("input locked for three seconds with no story sequence", 0, 10000, lock, 3, lock_heard, 2);

	const Moment lock_then_story[] = { { 0, 0, 1, 0 }, { 3000, 0, 0, 0 }, { 5000, 1, 0, 0 }, { 8000, 0, 0, 0 }, { 9000, 0, 1, 0 } };
	const Heard lock_then_story_heard[] = { { SCENE_LINE_TAKEN, 3300, 3332 }, { SCENE_LINE_BACK, 9700, 9732 } };
	scenes_case("a lock that turns into a sequence and outlasts it: still one start, and the end only when both are over", 0, 12000, lock_then_story, 5, lock_then_story_heard, 2);

	// The millisecond clock wraps after 49 days: the same opening across the wrap.
	const uint32_t near_wrap = 0xFFFFFFFFu - 1000u;
	const Moment wrapped[] = { { near_wrap, 0, 1, 0 }, { near_wrap + 98, 1, 1, 0 }, { near_wrap + 5000, 0, 1, 0 } };
	const Heard wrapped_heard[] = { { SCENE_LINE_STORY, near_wrap + 398, near_wrap + 430 }, { SCENE_LINE_BACK, near_wrap + 5700, near_wrap + 5732 } };
	scenes_case("the clock wrapping in the middle of a sequence", near_wrap, near_wrap + 8000, wrapped, 3, wrapped_heard, 2);

	// The first new game started in a hidden run (Dec 29): the opening's story mode ended with the player still in the car that drives into the alley, and the game went on carrying the player for seven and a half seconds with the walking keys dead. The controls are back when the ride is over, not before.
	const Moment ride_after[] = { { 0, 0, 1, 0 }, { 98, 1, 1, 1 }, { 20000, 0, 1, 1 }, { 27500, 0, 1, 0 } };
	const Heard ride_after_heard[] = { { SCENE_LINE_STORY, 98 + 300, 98 + 300 + 32 }, { SCENE_LINE_BACK, 27500 + 700, 27500 + 700 + 32 } };
	scenes_case("a ride that outlasts the opening sequence: the controls are back only when the ride ends", 0, 35000, ride_after, 4, ride_after_heard, 2);

	const Moment ride_alone[] = { { 0, 0, 1, 0 }, { 4000, 0, 1, 1 }, { 9000, 0, 1, 0 } };
	const Heard ride_alone_heard[] = { { SCENE_LINE_TAKEN, 4300, 4332 }, { SCENE_LINE_BACK, 9700, 9732 } };
	scenes_case("a ride with no story sequence: the game has the controls, then they're back", 0, 12000, ride_alone, 3, ride_alone_heard, 2);

	const Moment ride_then_story[] = { { 0, 0, 1, 1 }, { 6000, 1, 0, 1 }, { 15000, 0, 1, 0 } };
	const Heard ride_then_story_heard[] = { { SCENE_LINE_TAKEN, 300, 332 }, { SCENE_LINE_BACK, 15700, 15732 } };
	scenes_case("a level that starts on a ride which turns into a sequence: one start, one end", 0, 20000, ride_then_story, 3, ride_then_story_heard, 2);

	expect(strcmp(scenes_text(SCENE_LINE_STORY), "Story sequence.") == 0 && scenes_text(SCENE_LINE_NONE)[0] == '\0', "scenes: each line has its words, and no line has none");
}

// Whether the probes are exactly the expected heights, with the expected ones marked low.
static int probes_are(float middle, float headroom, const float* heights, const int* low, int count) {
	BlockerProbe probes[BLOCKER_MAXIMUM_PROBES];
	int made = blocker_probes(middle, headroom, probes, BLOCKER_MAXIMUM_PROBES);
	if (made != count) {
		return 0;
	}
	for (int probe = 0; probe < count; probe++) {
		if (probes[probe].height < heights[probe] - 0.01f || probes[probe].height > heights[probe] + 0.01f || probes[probe].low != low[probe]) {
			return 0;
		}
	}
	return 1;
}

static void test_blocker(void) {
	BlockerProbe probes[BLOCKER_MAXIMUM_PROBES];
	int which = -2;

	// Standing, the middle is 90 cm up and the walls' own rays are at 90, 130 and 172: three low probes between the step height and the middle, and one in each gap above.
	const float standing[] = { 48.0f, 62.0f, 76.0f, 110.0f, 151.0f };
	const int standing_low[] = { 1, 1, 1, 0, 0 };
	expect(probes_are(90.0f, 400.0f, standing, standing_low, 5), "blocker: standing, probes at 48, 62 and 76 cm (low) and at 110 and 151");

	// Crouched, the middle is 61 cm up and the body ends at about 122: one low probe, and the one gap the body reaches.
	const float crouched[] = { 48.0f, 81.0f };
	const int crouched_low[] = { 1, 0 };
	expect(probes_are(61.0f, 400.0f, crouched, crouched_low, 2), "blocker: crouched, probes at 48 cm (low) and at 81");

	// Standing under a ceiling 30 cm over the middle (a duct): nothing above the middle fits.
	const float under[] = { 48.0f, 62.0f, 76.0f, 110.0f };
	const int under_low[] = { 1, 1, 1, 0 };
	expect(probes_are(90.0f, 30.0f, under, under_low, 4), "blocker: under a low ceiling, no probe above it");
	expect(probes_are(250.0f, 400.0f, standing, standing_low, 5) && probes_are(-1.0f, 400.0f, standing, standing_low, 5), "blocker: in the air or with no floor found, the standing probes");

	int count = blocker_probes(90.0f, 400.0f, probes, BLOCKER_MAXIMUM_PROBES);
	int no_probe_low_enough_for_a_step = 1;
	for (int probe = 0; probe < count; probe++) {
		no_probe_low_enough_for_a_step &= probes[probe].height > BLOCKER_STEP_CM;
	}
	expect(no_probe_low_enough_for_a_step, "blocker: no probe at or under the height the engine steps up by itself, so stairs aren't blockers");

	const float nothing[] = { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };
	expect(blocker_verdict(probes, nothing, count, &which) == BLOCKER_NOTHING && which == -1, "blocker: nothing found is nothing");

	// A crate 70 cm tall, 35 cm ahead: the two lowest probes hit it.
	const float crate[] = { 35.0f, 35.0f, -1.0f, -1.0f, -1.0f };
	expect(blocker_verdict(probes, crate, count, &which) == BLOCKER_LOW && (which == 0 || which == 1), "blocker: a crate under the middle is something low");

	// A rail at 110 cm, 40 cm ahead, with nothing below it.
	const float rail[] = { -1.0f, -1.0f, -1.0f, 40.0f, -1.0f };
	expect(blocker_verdict(probes, rail, count, &which) == BLOCKER_PART && which == 3, "blocker: a rail between the middle and the chest is not low");

	// A thing that leans: found low at 30 cm and higher up at 45 cm, so one thing reaching past the middle.
	const float leaning[] = { 30.0f, 34.0f, 38.0f, 45.0f, -1.0f };
	expect(blocker_verdict(probes, leaning, count, &which) == BLOCKER_PART && which == 3, "blocker: found low and, just behind, higher up: not only low");

	// A low thing at 30 cm with something else higher up 75 cm away: the low thing is what stops the player.
	const float two_things[] = { 30.0f, -1.0f, -1.0f, 75.0f, -1.0f };
	expect(blocker_verdict(probes, two_things, count, &which) == BLOCKER_LOW && which == 0, "blocker: a low thing well in front of a higher one is something low");
}

// From this moment of an aim session, the view is like this against the thing; shot says a shot is fired at that moment.
typedef struct AimMoment {
	uint32_t at;
	int on_target;
	float side;
	float rise;
	float off;
	int shot;
} AimMoment;

typedef struct AimHeard {
	uint32_t at;
	int sound;
	float pan;
} AimHeard;

#define AIM_HEARD_MOST 512
#define FRAME_MS 16

// Runs an aim session one frame at a time from start to end (elapsed times, the session starting at clock), keeping each sound with when it came. Returns how many; ended and ended_at say why and when the session ended (AIM_END_NONE if it was still live at the end).
static int aim_run(uint32_t clock, uint32_t end, const AimMoment* moments, int moment_count, AimHeard* heard, int* ended, uint32_t* ended_at) {
	AimCue cue;
	AimCueInput input = { 1, 0.0f, 0.0f, 0.0f };
	AimCueOutput output;
	int next = 0;
	int count = 0;
	*ended = AIM_END_NONE;
	*ended_at = 0;
	aimcue_start(&cue, clock);
	for (uint32_t elapsed = 0; elapsed <= end; elapsed += FRAME_MS) {
		while (next < moment_count && moments[next].at <= elapsed) {
			input.on_target = moments[next].on_target;
			input.side_degrees = moments[next].side;
			input.rise_degrees = moments[next].rise;
			input.off_degrees = moments[next].off;
			if (moments[next].shot) {
				aimcue_renew(&cue, clock + elapsed);
			}
			next += 1;
		}
		aimcue_step(&cue, &input, clock + elapsed, &output);
		if (output.sound != AIM_SOUND_NONE && count < AIM_HEARD_MOST) {
			heard[count].at = elapsed;
			heard[count].sound = output.sound;
			heard[count].pan = output.pan_degrees;
			count += 1;
		}
		if (output.ended != AIM_END_NONE && *ended == AIM_END_NONE) {
			*ended = output.ended;
			*ended_at = elapsed;
		}
	}
	return count;
}

// Whether every sound from index first on is this one, each coming every to every + one frame after the one before.
static int aim_steady(const AimHeard* heard, int first, int count, int sound, uint32_t every) {
	for (int index = first; index < count; index++) {
		if (heard[index].sound != sound) {
			return 0;
		}
		if (index > first && (heard[index].at - heard[index - 1].at < every || heard[index].at - heard[index - 1].at > every + FRAME_MS)) {
			return 0;
		}
	}
	return count > first;
}

static int near(float value, float wanted) {
	return value > wanted - 0.01f && value < wanted + 0.01f;
}

static void test_aimcue(void) {
	static AimHeard heard[AIM_HEARD_MOST];
	int ended = 0;
	uint32_t ended_at = 0;
	int count = 0;

	// A turn ends on the thing and nothing more happens: the tone at once, then steadily, and the session ends by itself.
	const AimMoment on[] = { { 0, 1, 0.0f, 0.0f, 0.0f, 0 } };
	count = aim_run(1000, 12000, on, 1, heard, &ended, &ended_at);
	expect(count > 20 && heard[0].at == 0 && aim_steady(heard, 0, count, AIM_SOUND_ON, AIM_ON_EVERY_MS), "aim sound: on the thing, the tone at once and then steadily, and nothing else");
	expect(ended == AIM_END_QUIET && ended_at >= AIM_QUIET_AFTER_MS && ended_at <= AIM_QUIET_AFTER_MS + FRAME_MS && heard[count - 1].at < ended_at, "aim sound: with nothing more to tell it ends by itself, and is silent after");

	// A shot kicks the view up a degree and a half, one frame after a tone: the thing is now below the view. The beep doesn't wait for the tone's turn to come round, nor for its own pace: only for the least gap after that tone.
	const AimMoment kicked[] = { { 0, 1, 0.0f, 0.0f, 0.0f, 0 }, { 880, 0, 0.0f, -1.5f, 1.5f, 1 } };
	count = aim_run(1000, 4000, kicked, 2, heard, &ended, &ended_at);
	int first_beep = -1;
	for (int index = 0; index < count && first_beep < 0; index++) {
		first_beep = heard[index].sound != AIM_SOUND_ON ? index : -1;
	}
	expect(first_beep > 0 && heard[first_beep].sound == AIM_SOUND_DOWN && heard[first_beep - 1].at == 864 && heard[first_beep].at >= 864 + AIM_MINIMUM_GAP_MS && heard[first_beep].at < 864 + AIM_MINIMUM_GAP_MS + FRAME_MS && near(heard[first_beep].pan, 0.0f), "aim sound: kicked up off the thing, a falling beep from straight ahead comes at once");
	expect(first_beep > 0 && aim_steady(heard, first_beep, count, AIM_SOUND_DOWN, aimcue_beep_every(1.5f)), "aim sound: and falling beeps go on at the pace for that angle");

	const AimMoment above[] = { { 0, 0, 0.0f, 2.0f, 2.0f, 0 } };
	count = aim_run(0, 1000, above, 1, heard, &ended, &ended_at);
	expect(count > 1 && heard[0].at == 0 && aim_steady(heard, 0, count, AIM_SOUND_UP, aimcue_beep_every(2.0f)) && near(heard[0].pan, 0.0f), "aim sound: the thing above the view, rising beeps");

	// Level with the view and 2 degrees to the right: flat beeps from 16 degrees to the right. Far to the left: from as far left as beeps go.
	const AimMoment right[] = { { 0, 0, 2.0f, 0.0f, 2.0f, 0 } };
	count = aim_run(0, 1000, right, 1, heard, &ended, &ended_at);
	expect(count > 1 && aim_steady(heard, 0, count, AIM_SOUND_LEVEL, aimcue_beep_every(2.0f)) && near(heard[0].pan, 2.0f * AIM_PAN_GAIN), "aim sound: the thing level and to the right, flat beeps from the right, wider than the angle itself");
	const AimMoment left[] = { { 0, 0, -20.0f, 0.5f, 20.0f, 0 } };
	count = aim_run(0, 2000, left, 1, heard, &ended, &ended_at);
	expect(count > 1 && heard[0].sound == AIM_SOUND_LEVEL && near(heard[0].pan, -AIM_PAN_MOST_DEGREES), "aim sound: far to the left, flat beeps from as far left as they go");

	// To the right and lower by more than a third as much: falling, and from the right. Almost level, straight on, yet the line isn't on it (something in the way): flat, from ahead.
	const AimMoment both[] = { { 0, 0, 2.9f, -1.07f, 3.1f, 0 } };
	count = aim_run(0, 1000, both, 1, heard, &ended, &ended_at);
	expect(count > 0 && heard[0].sound == AIM_SOUND_DOWN && near(heard[0].pan, 2.9f * AIM_PAN_GAIN), "aim sound: lower and to the right, a falling beep from the right");
	const AimMoment covered[] = { { 0, 0, 0.05f, 0.1f, 0.11f, 0 } };
	count = aim_run(0, 1000, covered, 1, heard, &ended, &ended_at);
	expect(count > 1 && aim_steady(heard, 0, count, AIM_SOUND_LEVEL, AIM_BEEP_FASTEST_MS) && near(heard[0].pan, 0.0f), "aim sound: straight at the thing but not on it, fast flat beeps from ahead");

	// The beeps' pace: fastest near, slowest far, never faster as the view gets further off.
	int paced = aimcue_beep_every(0.0f) == AIM_BEEP_FASTEST_MS && aimcue_beep_every(AIM_NEAR_DEGREES) == AIM_BEEP_FASTEST_MS && aimcue_beep_every(AIM_FAR_DEGREES) == AIM_BEEP_SLOWEST_MS && aimcue_beep_every(90.0f) == AIM_BEEP_SLOWEST_MS;
	for (float off = 0.0f; off < 20.0f; off += 0.25f) {
		paced &= aimcue_beep_every(off + 0.25f) >= aimcue_beep_every(off);
	}
	expect(paced && AIM_BEEP_FASTEST_MS >= AIM_MINIMUM_GAP_MS, "aim sound: beeps come fastest near the thing and slowest far from it");

	// Off the thing, then back on it one frame after a beep: the tone comes as soon as the least gap allows, not when the tone's own turn would come round.
	const AimMoment back[] = { { 0, 0, 0.0f, -6.0f, 6.0f, 0 }, { 976, 1, 0.0f, 0.0f, 0.2f, 0 } };
	count = aim_run(0, 3000, back, 2, heard, &ended, &ended_at);
	int first_tone = -1;
	for (int index = 0; index < count && first_tone < 0; index++) {
		first_tone = heard[index].sound == AIM_SOUND_ON ? index : -1;
	}
	expect(first_tone > 0 && heard[first_tone - 1].at == 960 && heard[first_tone].at >= 960 + AIM_MINIMUM_GAP_MS && heard[first_tone].at < 960 + AIM_MINIMUM_GAP_MS + FRAME_MS && aim_steady(heard, first_tone, count, AIM_SOUND_ON, AIM_ON_EVERY_MS), "aim sound: back on the thing, the tone at once");

	// The view flickering on and off the thing's edge every frame for 40 seconds: never a flood, and not for ever.
	static AimMoment flicker[2600];
	for (int index = 0; index < 2600; index++) {
		flicker[index].at = (uint32_t)index * FRAME_MS;
		flicker[index].on_target = index % 2;
		flicker[index].side = 0.0f;
		flicker[index].rise = -0.6f;
		flicker[index].off = 0.6f;
		flicker[index].shot = 0;
	}
	count = aim_run(0, 2599 * FRAME_MS, flicker, 2600, heard, &ended, &ended_at);
	int spaced = count > 10 && count < AIM_HEARD_MOST;
	for (int index = 1; index < count; index++) {
		spaced &= heard[index].at - heard[index - 1].at >= AIM_MINIMUM_GAP_MS;
	}
	expect(spaced, "aim sound: a view flickering on and off the edge never makes two sounds closer than the least gap");
	expect(ended == AIM_END_QUIET && ended_at >= AIM_LONGEST_MS && ended_at <= AIM_LONGEST_MS + FRAME_MS, "aim sound: and even that ends once no shot has come for long enough");

	// A shot seven seconds in keeps the session going: it ends that long after the shot, not after the start.
	const AimMoment fired[] = { { 0, 1, 0.0f, 0.0f, 0.0f, 0 }, { 7008, 1, 0.0f, 0.0f, 0.0f, 1 } };
	count = aim_run(0, 20000, fired, 2, heard, &ended, &ended_at);
	expect(ended == AIM_END_QUIET && ended_at >= 7008 + AIM_QUIET_AFTER_MS && ended_at <= 7008 + AIM_QUIET_AFTER_MS + FRAME_MS, "aim sound: a shot keeps it going");

	// Off the thing and steering back to it, a degree and a half every five seconds: each move is a reason to go on, so the session ends eight seconds after the last move, not after the view left the thing. Then the same with moves too small to count, which add up to nothing: it ends eight seconds after the view left.
	const AimMoment steering[] = { { 0, 1, 0.0f, 0.0f, 0.0f, 0 }, { 1008, 0, 0.0f, -6.0f, 6.0f, 0 }, { 6000, 0, 0.0f, -4.5f, 4.5f, 0 }, { 11008, 0, 1.5f, -4.5f, 4.7f, 0 } };
	count = aim_run(0, 28000, steering, 4, heard, &ended, &ended_at);
	expect(ended == AIM_END_QUIET && ended_at >= 11008 + AIM_QUIET_AFTER_MS && ended_at <= 11008 + AIM_QUIET_AFTER_MS + FRAME_MS && heard[count - 1].at > 18000, "aim sound: off the thing, a view steered toward it keeps the sound going until eight seconds after it last moved");
	const AimMoment resting[] = { { 0, 1, 0.0f, 0.0f, 0.0f, 0 }, { 1008, 0, 0.0f, -6.0f, 6.0f, 0 }, { 4000, 0, 0.3f, -6.4f, 6.4f, 0 }, { 7008, 0, 0.0f, -6.0f, 6.0f, 0 } };
	count = aim_run(0, 20000, resting, 4, heard, &ended, &ended_at);
	expect(ended == AIM_END_QUIET && ended_at >= 1008 + AIM_QUIET_AFTER_MS && ended_at <= 1008 + AIM_QUIET_AFTER_MS + FRAME_MS, "aim sound: off the thing with the view at rest, give or take half a degree, it ends as before");

	// Steered back onto the thing after ten seconds off it: the tone comes at once, because the session is still there to give it.
	const AimMoment steered_back[] = { { 0, 1, 0.0f, 0.0f, 0.0f, 0 }, { 1008, 0, 0.0f, -6.0f, 6.0f, 0 }, { 5008, 0, 0.0f, -4.0f, 4.0f, 0 }, { 9008, 0, 0.0f, -2.0f, 2.0f, 0 }, { 11008, 1, 0.0f, 0.0f, 0.0f, 0 } };
	count = aim_run(0, 12000, steered_back, 5, heard, &ended, &ended_at);
	int tone_back = -1;
	for (int index = 0; index < count; index++) {
		if (heard[index].at >= 11008 && heard[index].sound == AIM_SOUND_ON) {
			tone_back = index;
			break;
		}
	}
	expect(ended == AIM_END_NONE && tone_back > 0 && heard[tone_back].at < 11008 + AIM_MINIMUM_GAP_MS + AIM_BEEP_FASTEST_MS + FRAME_MS, "aim sound: steered back onto the thing after ten seconds off it, the tone says so at once");

	// Turned well away and kept there: over. Swung past for a moment and back: not over.
	const AimMoment away[] = { { 0, 1, 0.0f, 0.0f, 0.0f, 0 }, { 2000, 0, 50.0f, 0.0f, 50.0f, 0 } };
	count = aim_run(0, 6000, away, 2, heard, &ended, &ended_at);
	expect(ended == AIM_END_AWAY && ended_at >= 2000 + AIM_AWAY_MS && ended_at <= 2000 + AIM_AWAY_MS + 2 * FRAME_MS && heard[count - 1].at < ended_at, "aim sound: turned well away, it ends");
	const AimMoment swing[] = { { 0, 1, 0.0f, 0.0f, 0.0f, 0 }, { 2000, 0, 50.0f, 0.0f, 50.0f, 0 }, { 2300, 0, 10.0f, 0.0f, 10.0f, 0 } };
	count = aim_run(0, 6000, swing, 3, heard, &ended, &ended_at);
	expect(ended == AIM_END_NONE && heard[count - 1].at > 5000, "aim sound: swung past for a moment and back, it goes on");

	// The millisecond clock wrapping in the middle of a session changes nothing.
	count = aim_run(0xFFFFFFFFu - 3000u, 12000, on, 1, heard, &ended, &ended_at);
	expect(count > 20 && heard[0].at == 0 && aim_steady(heard, 0, count, AIM_SOUND_ON, AIM_ON_EVERY_MS) && ended == AIM_END_QUIET && ended_at >= AIM_QUIET_AFTER_MS && ended_at <= AIM_QUIET_AFTER_MS + FRAME_MS, "aim sound: the clock wrapping in the middle of a session");

	// A session that was never started, or was stopped, makes no sound.
	AimCue stopped;
	AimCueInput input = { 1, 0.0f, 0.0f, 0.0f };
	AimCueOutput output;
	aimcue_start(&stopped, 5000);
	aimcue_stop(&stopped);
	aimcue_renew(&stopped, 5100);
	aimcue_step(&stopped, &input, 5200, &output);
	expect(output.sound == AIM_SOUND_NONE && output.ended == AIM_END_NONE && !stopped.live, "aim sound: stopped, it stays silent, and a shot doesn't wake it");

	// Whose tilt was that?
	expect(aimcue_tilt(0, 0, 0, 0, 1) == AIM_TILT_SAME && aimcue_tilt(0, 0, 1, 5000, 1) == AIM_TILT_SAME, "tilt: the view where the aim left it is nothing to decide");
	expect(aimcue_tilt(1, 0, 0, 0, 0) == AIM_TILT_OWN && aimcue_tilt(1, 0, 1, 50, 0) == AIM_TILT_OWN, "tilt: with steady aim on, a tilt is the player's own at once, shot or no shot");
	expect(aimcue_tilt(1, 16, 1, 50, 1) == AIM_TILT_KICK && aimcue_tilt(0, 0, 1, 50, 1) == AIM_TILT_KICK && aimcue_tilt(1, 16, 1, AIM_KICK_AFTER_SHOT_MS, 1) == AIM_TILT_KICK, "tilt: with the kick on, whatever the view does just after a shot is the shot's");
	expect(aimcue_tilt(1, 100, 0, 0, 1) == AIM_TILT_WAIT && aimcue_tilt(1, 100, 1, 2000, 1) == AIM_TILT_WAIT, "tilt: a tilt with no shot known yet waits a moment for one");
	expect(aimcue_tilt(1, AIM_KICK_GRACE_MS, 0, 0, 1) == AIM_TILT_OWN && aimcue_tilt(1, 5000, 1, 2000, 1) == AIM_TILT_OWN, "tilt: and is the player's own if none turns up");
}

// Key names. A made-up player's keys: Forward on two keys, Fire on none, and a few more.
typedef struct Lookups {
	int calls;
	wchar_t last[KEYTEXT_ACTION_CAPACITY + 8];
} Lookups;

static void wide_copy(wchar_t* out, int capacity, const wchar_t* text) {
	int at = 0;
	while (text[at] && at < capacity - 1) {
		out[at] = text[at];
		at += 1;
	}
	out[at] = L'\0';
}

static int made_up_keys(const wchar_t* action, wchar_t* out, int capacity, void* user) {
	static const struct {
		const wchar_t* action;
		const wchar_t* keys;
	} keys[] = { { L"Forward", L"W or Up" }, { L"Backward", L"S" }, { L"AccessSurroundings", L"semicolon" }, { L"Alt-Fire", L"Enter" }, { L"Weapon_0", L"1" }, { L"Strafe Right", L"numpad 6" } };
	Lookups* lookups = (Lookups*)user;
	if (lookups != NULL) {
		lookups->calls += 1;
		wide_copy(lookups->last, KEYTEXT_ACTION_CAPACITY + 8, action);
	}
	for (size_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index++) {
		if (wcscmp(action, keys[index].action) == 0) {
			wide_copy(out, capacity, keys[index].keys);
			return KEYTEXT_FOUND;
		}
	}
	if (wcscmp(action, L"Fire") == 0) {
		return KEYTEXT_UNBOUND;
	}

	// Found, but with no words: counts as no key.
	if (wcscmp(action, L"Empty") == 0) {
		return KEYTEXT_FOUND;
	}

	// The longest name an action can have.
	if (wcslen(action) == KEYTEXT_ACTION_CAPACITY - 1) {
		wide_copy(out, capacity, L"long");
		return KEYTEXT_FOUND;
	}
	return KEYTEXT_UNKNOWN;
}

static void expand_case(const char* what, const wchar_t* text, const wchar_t* expected, int replaced, int unbound) {
	wchar_t out[512];
	int no_key = -1;
	int count = keytext_expand(text, made_up_keys, NULL, out, 512, &no_key);
	int ok = wcscmp(out, expected) == 0 && count == replaced && no_key == unbound;
	if (!ok) {
		printf("     got \"%ls\" (%d replaced, %d with no key)\n", out, count, no_key);
	}
	expect(ok, what);
}

static int key_is(const wchar_t* name, uint32_t code, const wchar_t* expected) {
	wchar_t out[64];
	keytext_key(name, code, out, 64);
	if (wcscmp(out, expected) != 0) {
		printf("     the key \"%ls\" (code %u) came out as \"%ls\", not \"%ls\"\n", name, (unsigned)code, out, expected);
		return 0;
	}
	return 1;
}

static int control_is(int device, int object, const wchar_t* name, const wchar_t* display, uint32_t code, float on_from, const KeyWords* words, const wchar_t* expected) {
	KeyControl control = { device, object, name, display, code, on_from };
	wchar_t out[96];
	keytext_control(&control, words, out, 96);
	if (wcscmp(out, expected) != 0) {
		printf("     the control \"%ls\" came out as \"%ls\", not \"%ls\"\n", name != NULL ? name : L"(none)", out, expected);
		return 0;
	}
	return 1;
}

// The texts the mod speaks are in its source files. These read every text in them (what stands between double quotes outside a comment) and ask two things of each action named between bars: that it is one the mod can find a key for, and that the text still fits once every key is spelled out.
#define SOURCE_TEXT_CAPACITY 4096
#define MOST_MOD_ACTIONS 16
static const char* const text_sources[] = { "src/plugin/aimcue.c", "src/plugin/audio.c", "src/plugin/blocker.c", "src/plugin/controls.c", "src/plugin/dev.c", "src/plugin/engine.c", "src/plugin/game.c", "src/plugin/gui.c", "src/plugin/help.c", "src/plugin/keys.c", "src/plugin/log.c", "src/plugin/memory.c", "src/plugin/menus.c", "src/plugin/names.c", "src/plugin/nav.c", "src/plugin/options.c", "src/plugin/plugin.c", "src/plugin/recoil.c", "src/plugin/scenes.c", "src/plugin/settings.c", "src/plugin/speech.c", "src/plugin/tips.c", "src/plugin/walls.c" };

typedef struct SourceCheck {
	// The mod's own action names, as controls.c has them.
	char mod_actions[MOST_MOD_ACTIONS][KEYTEXT_ACTION_CAPACITY];
	int mod_action_count;
	int collecting;
	const char* file;
	int named;
	int unknown;
	int too_long;
	int longest;
} SourceCheck;

// A long answer for every action: three keys with long names, as many as the mod ever names for one action.
#define LONGEST_KEYS L"Mouse Wheel Down or Right Control or numpad Delete"

static int source_lookup(const wchar_t* action, wchar_t* out, int capacity, void* user) {
	SourceCheck* check = (SourceCheck*)user;
	char narrow[KEYTEXT_ACTION_CAPACITY];
	int length = 0;
	int known = keytext_default_key(action) != NULL;
	while (action[length] && length < KEYTEXT_ACTION_CAPACITY - 1) {
		narrow[length] = (char)action[length];
		length += 1;
	}
	narrow[length] = '\0';
	for (int index = 0; index < check->mod_action_count && !known; index++) {
		known = strcmp(check->mod_actions[index], narrow) == 0;
	}
	check->named += 1;
	if (!known) {
		check->unknown += 1;
		printf("     %s names |%s|, which is neither one of the mod's actions nor a game action keytext.c knows the usual key of\n", check->file, narrow);
	}
	wide_copy(out, capacity, LONGEST_KEYS);
	return KEYTEXT_FOUND;
}

static void source_text(SourceCheck* check, const char* text, int length) {
	static wchar_t wide[SOURCE_TEXT_CAPACITY];
	static wchar_t spoken[SOURCE_TEXT_CAPACITY * 2];
	if (check->collecting) {
		// One of the mod's own action names: "Access" and then letters, the whole text.
		int letters = length > 6 && length < KEYTEXT_ACTION_CAPACITY && strncmp(text, "Access", 6) == 0;
		for (int index = 0; index < length && letters; index++) {
			letters = (text[index] >= 'A' && text[index] <= 'Z') || (text[index] >= 'a' && text[index] <= 'z');
		}
		if (letters && check->mod_action_count < MOST_MOD_ACTIONS) {
			memcpy(check->mod_actions[check->mod_action_count], text, (size_t)length);
			check->mod_actions[check->mod_action_count][length] = '\0';
			check->mod_action_count += 1;
		}
		return;
	}
	if (memchr(text, '|', (size_t)length) == NULL) {
		return;
	}
	if (length >= SOURCE_TEXT_CAPACITY) {
		check->too_long += 1;
		printf("     %s has a text of %d characters with a bar in it, too long to check\n", check->file, length);
		return;
	}
	for (int index = 0; index < length; index++) {
		wide[index] = (wchar_t)(unsigned char)text[index];
	}
	wide[length] = L'\0';
	int before = check->named;
	keytext_expand(wide, source_lookup, check, spoken, SOURCE_TEXT_CAPACITY * 2, NULL);
	if (check->named > before && (int)wcslen(spoken) > check->longest) {
		check->longest = (int)wcslen(spoken);
	}
}

// Walks one source file and hands over each text between double quotes, skipping comments and single characters in quotes.
static int source_file(SourceCheck* check, const char* path) {
	FILE* file = fopen(path, "rb");
	if (file == NULL) {
		printf("     %s can't be opened (the test runs from the top of the repo)\n", path);
		return 0;
	}
	static char data[512 * 1024];
	size_t size = fread(data, 1, sizeof(data) - 1, file);
	fclose(file);
	data[size] = '\0';
	check->file = path;
	size_t at = 0;
	while (at < size) {
		if (data[at] == '/' && data[at + 1] == '/') {
			while (at < size && data[at] != '\n') {
				at += 1;
			}
		} else if (data[at] == '/' && data[at + 1] == '*') {
			at += 2;
			while (at < size && !(data[at] == '*' && data[at + 1] == '/')) {
				at += 1;
			}
			at += 2;
		} else if (data[at] == '\'') {
			at += 1;
			while (at < size && data[at] != '\'') {
				at += data[at] == '\\' ? 2 : 1;
			}
			at += 1;
		} else if (data[at] == '"') {
			size_t start = ++at;
			while (at < size && data[at] != '"') {
				at += data[at] == '\\' ? 2 : 1;
			}
			if (at <= size) {
				source_text(check, data + start, (int)(at - start));
			}
			at += 1;
		} else {
			at += 1;
		}
	}
	return size > 0 && size < sizeof(data) - 1;
}

static void test_key_texts_in_source(void) {
	static SourceCheck check;
	int read = 1;
	memset(&check, 0, sizeof(check));
	check.collecting = 1;
	read = source_file(&check, "src/plugin/controls.c") && read;
	check.collecting = 0;
	for (size_t index = 0; index < sizeof(text_sources) / sizeof(text_sources[0]); index++) {
		read = source_file(&check, text_sources[index]) && read;
	}
	expect(read, "key texts: every source file of the plugin was read");
	expect(check.mod_action_count == 5, "key texts: controls.c has the mod's five actions by name");
	expect(check.named >= 40 && check.unknown == 0, "key texts: every action the mod's texts name between bars is one of the mod's or one of the game's with a known usual key");

	// help.c gives an entry 1280 characters and keys.c a spoken text 1536, and a text with an unbound action gets a sentence of 99 more.
	if (check.longest >= 1100 || check.too_long > 0) {
		printf("     the longest text with keys in it comes to %d characters\n", check.longest);
	}
	expect(check.longest > 0 && check.longest < 1100 && check.too_long == 0, "key texts: the longest text still fits with three long key names for every action in it");
}

static void test_keytext(void) {
	// A keyboard key's name, said in words. The engine's names are the ones it gave for a US keyboard.
	expect(key_is(L";", 39, L"semicolon") && key_is(L"'", 40, L"apostrophe") && key_is(L",", 51, L"comma") && key_is(L".", 52, L"period") && key_is(L"/", 53, L"slash") && key_is(L"\\", 43, L"backslash") && key_is(L"[", 26, L"left bracket") && key_is(L"]", 27, L"right bracket") && key_is(L"=", 13, L"equals") && key_is(L"`", 41, L"grave"), "keys: a key named by its sign is said as a word");
	expect(key_is(L"-", 12, L"minus") && key_is(L"-", 74, L"numpad minus") && key_is(L"+", 78, L"numpad plus") && key_is(L"*", 55, L"numpad star") && key_is(L"-", 0, L"minus") && key_is(L"+", 13, L"plus") && key_is(L"*", 9, L"star"), "keys: the number pad's minus, plus and star are told from the main keys' by their code");
	expect(key_is(L"Esc", 1, L"Escape") && key_is(L"Ctrl", 29, L"Control") && key_is(L"Right Ctrl", 157, L"Right Control") && key_is(L"Prnt Scrn", 183, L"Print Screen") && key_is(L"Num 7", 71, L"numpad 7") && key_is(L"Num 0", 82, L"numpad 0") && key_is(L"Num Del", 83, L"numpad Delete") && key_is(L"Num Enter", 156, L"numpad Enter") && key_is(L"Num /", 181, L"numpad slash"), "keys: the engine's short forms are said in full");
	expect(key_is(L"W", 17, L"W") && key_is(L"Right Shift", 54, L"Right Shift") && key_is(L"Page Down", 209, L"Page Down") && key_is(L"Space", 57, L"Space") && key_is(L"Num Lock", 69, L"Num Lock") && key_is(L"Num 12", 0, L"Num 12") && key_is(L"F5", 63, L"F5") && key_is(L"", 0, L""), "keys: any other name comes through as it is");
	{
		wchar_t small[5] = { L'x', L'x', L'x', L'x', L'x' };
		wchar_t none[2] = { L'x', L'\0' };
		keytext_key(L";", 39, small, 5);
		keytext_key(NULL, 0, none, 2);
		expect(wcscmp(small, L"semi") == 0 && none[0] == L'\0', "keys: a short buffer gets what fits, ended properly, and no name gives nothing");
	}

	// A control, as the Controls screen names it.
	const KeyWords* english = &keytext_default_words;
	static const KeyWords german = { L"Maus", L"Rad hoch", L"Rad runter", L"Taste %1!d!", L"Gamepad" };
	static const KeyWords plain = { L"Mouse", L"Wheel Up", L"Wheel Down", L"Button", L"Joystick" };
	static const KeyWords printf_style = { L"Mouse", L"Wheel Up", L"Wheel Down", L"Button %d.", L"Joystick" };
	expect(control_is(KEY_DEVICE_KEYBOARD, KEY_OBJECT_BUTTON, L"W", L"W", 17, 0.1f, english, L"W") && control_is(KEY_DEVICE_KEYBOARD, KEY_OBJECT_BUTTON, L";", L"", 39, 0.1f, english, L"semicolon") && control_is(KEY_DEVICE_KEYBOARD, KEY_OBJECT_BUTTON, L"RSHIFT", L"Right Shift", 54, 0.1f, english, L"Right Shift") && control_is(KEY_DEVICE_KEYBOARD, KEY_OBJECT_BUTTON, L"-", NULL, 74, 0.1f, english, L"numpad minus") && control_is(KEY_DEVICE_KEYBOARD, KEY_OBJECT_BUTTON, NULL, NULL, 0, 0.1f, english, L""), "control: a keyboard key is the name the game shows for it, or its own name when the game shows none");
	expect(control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_BUTTON, L"Button 0", L"Button 0", 0, 0.1f, english, L"Mouse Button 0") && control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_BUTTON, L"Button 1", L"", 0, 0.1f, english, L"Mouse Button 1") && control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_BUTTON, L"Button 12", L"Button 12", 0, 0.1f, english, L"Mouse Button 12"), "control: a mouse button is \"Mouse Button 0\", as the game's Controls screen has it");
	expect(control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_AXIS, L"Wheel", L"Wheel", 0, -99999.0f, english, L"Mouse Wheel Down") && control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_AXIS, L"Wheel", L"Wheel", 0, 0.62f, english, L"Mouse Wheel Up") && control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_AXIS, L"Wheel", L"Wheel", 0, 0.0f, english, L"Mouse Wheel Up"), "control: the wheel is down when the binding switches on below zero and up otherwise (the default profile's two wheel bindings)");
	expect(control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_BUTTON, L"Button 1", L"Button 1", 0, 0.1f, &german, L"Maus Taste 1") && control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_AXIS, L"Wheel", L"Wheel", 0, -1.0f, &german, L"Maus Rad runter"), "control: the words are the game's own, whatever its language");
	expect(control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_BUTTON, L"Button 2", L"Button 2", 0, 0.1f, &plain, L"Mouse Button 2") && control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_BUTTON, L"Button 3", L"Button 3", 0, 0.1f, &printf_style, L"Mouse Button 3.") && control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_BUTTON, L"Left", L"Left button", 0, 0.1f, english, L"Mouse Left button") && control_is(KEY_DEVICE_MOUSE, KEY_OBJECT_POV, L"Hat", L"", 0, 0.1f, english, L"Mouse Hat"), "control: a button text with another placeholder or none still gets its number, and a button with no number keeps its name");
	expect(control_is(KEY_DEVICE_GAMEPAD, KEY_OBJECT_BUTTON, L"Button 3", L"Button 3", 0, 0.1f, english, L"Joystick Button 3") && control_is(KEY_DEVICE_GAMEPAD, KEY_OBJECT_AXIS, L"X Axis", L"", 0, 0.1f, &german, L"Gamepad X Axis"), "control: a game controller's control is the game's word for the controller and the control's name");
	{
		KeyControl wheel = { KEY_DEVICE_MOUSE, KEY_OBJECT_AXIS, L"Wheel", L"Wheel", 0, -1.0f };
		wchar_t small[9];
		keytext_control(&wheel, english, small, 9);
		expect(wcscmp(small, L"Mouse Wh") == 0, "control: a short buffer gets what fits, ended properly");
	}

	// Several keys for one action.
	{
		wchar_t list[32] = L"";
		wchar_t small[8] = L"";
		keytext_join(list, 32, L"W");
		int one = wcscmp(list, L"W") == 0;
		keytext_join(list, 32, L"Up");
		keytext_join(list, 32, L"");
		keytext_join(list, 32, NULL);
		keytext_join(small, 8, L"Space");
		keytext_join(small, 8, L"Enter");
		expect(one && wcscmp(list, L"W or Up") == 0 && wcscmp(small, L"Space o") == 0, "join: \"W\", then \"W or Up\"; nothing is added for no name, and a short buffer is ended properly");
	}

	// The game's usual keys, for when the player's can't be read.
	expect(wcscmp(keytext_default_key(L"Fire"), L"Mouse Button 0") == 0 && wcscmp(keytext_default_key(L"Alt-Fire"), L"Mouse Button 1") == 0 && wcscmp(keytext_default_key(L"NextWeapon"), L"Mouse Wheel Down") == 0 && wcscmp(keytext_default_key(L"PreviousWeapon"), L"Mouse Wheel Up") == 0 && wcscmp(keytext_default_key(L"SlowMo"), L"Control") == 0 && wcscmp(keytext_default_key(L"Activate"), L"F") == 0, "usual keys: the default profile's, in the Controls screen's words");
	expect(wcscmp(keytext_default_key(L"fire"), L"Mouse Button 0") == 0 && wcscmp(keytext_default_key(L"FORWARD"), L"W") == 0 && keytext_default_key(L"AccessFaceThing") == NULL && keytext_default_key(L"Fir") == NULL && keytext_default_key(L"Fires") == NULL && keytext_default_key(L"") == NULL, "usual keys: found whatever the case, as the game finds an action; none for a name that isn't there");

	// Texts that name actions between bars.
	expand_case("expand: the game's own hint text, with two keys on the action", L"Press |Forward| to move forward.", L"Press W or Up to move forward.", 1, 0);
	expand_case("expand: several actions, names with a dash, an underscore and a space", L"Melee, |Alt-Fire|. Slot 1, |Weapon_0|. Back, |Backward|. Odd, |Strafe Right|.", L"Melee, Enter. Slot 1, 1. Back, S. Odd, numpad 6.", 4, 0);
	expand_case("expand: a key's word gets a capital at the start of the text and after a full stop, and nowhere else", L"|AccessSurroundings| says the distances. Then |AccessSurroundings| again.\n|AccessSurroundings| once more! |AccessSurroundings|? |AccessSurroundings|", L"Semicolon says the distances. Then semicolon again.\nSemicolon once more! Semicolon? Semicolon", 5, 0);
	expand_case("expand: an action with no key is said as unassigned, the game's own word for it, and counted", L"Fire, |Fire|. |Fire| fires, and |Forward| walks.", L"Fire, unassigned. Unassigned fires, and W or Up walks.", 3, 2);
	expand_case("expand: an answer with no words in it counts as no key", L"Odd: |Empty|.", L"Odd: unassigned.", 1, 1);
	expand_case("expand: a name that is no action is left as written", L"Use |Nonsense| here, and |forward| too.", L"Use |Nonsense| here, and |forward| too.", 0, 0);
	expand_case("expand: a bar with no partner, bars round something that is no name, and an empty pair are left as written", L"A | B, |Forward, |a+b| |Forward| || |%ls|", L"A | B, |Forward, |a+b| W or Up || |%ls|", 1, 0);
	expand_case("expand: two actions with nothing or a space between them: only the first starts the sentence", L"|Forward||Backward| |AccessSurroundings|", L"W or UpS semicolon", 3, 0);
	expand_case("expand: a text with no bars comes through as it is", L"Nothing nearby.", L"Nothing nearby.", 0, 0);
	expand_case("expand: an empty text", L"", L"", 0, 0);
	{
		wchar_t text[KEYTEXT_ACTION_CAPACITY + 8];
		wchar_t out[96];
		Lookups lookups = { 0, L"" };

		// 63 letters between bars is the longest name there is; 64 is no name at all.
		text[0] = L'|';
		for (int index = 1; index <= KEYTEXT_ACTION_CAPACITY - 1; index++) {
			text[index] = L'A';
		}
		text[KEYTEXT_ACTION_CAPACITY] = L'|';
		text[KEYTEXT_ACTION_CAPACITY + 1] = L'\0';
		int longest = keytext_expand(text, made_up_keys, &lookups, out, 96, NULL) == 1 && wcscmp(out, L"Long") == 0 && lookups.calls == 1 && wcslen(lookups.last) == KEYTEXT_ACTION_CAPACITY - 1;
		text[KEYTEXT_ACTION_CAPACITY] = L'A';
		text[KEYTEXT_ACTION_CAPACITY + 1] = L'|';
		text[KEYTEXT_ACTION_CAPACITY + 2] = L'\0';
		lookups.calls = 0;
		int too_long = keytext_expand(text, made_up_keys, &lookups, out, 96, NULL) == 0 && wcscmp(out, text) == 0 && lookups.calls == 0;
		expect(longest && too_long, "expand: a name of 63 characters is looked up, one of 64 is left as written without asking");
	}
	{
		wchar_t out[8] = { L'x', L'x', L'x', L'x', L'x', L'x', L'x', L'x' };
		wchar_t one[1] = { L'x' };
		int unbound = -1;
		int replaced = keytext_expand(L"Press |Forward| now", made_up_keys, NULL, out, 8, &unbound);
		int cut = replaced == 1 && wcscmp(out, L"Press W") == 0;
		keytext_expand(L"Press |Forward| now", made_up_keys, NULL, one, 1, NULL);
		int nothing = keytext_expand(L"Press |Forward| now", made_up_keys, NULL, out, 0, &unbound) == 0 && unbound == 0 && wcscmp(out, L"Press W") == 0;
		expect(cut && one[0] == L'\0' && nothing, "expand: a short buffer gets what fits, ended properly; one of no size is left alone");
	}
	test_key_texts_in_source();
}

int main(void) {
	test_scenes();
	test_blocker();
	test_aimcue();
	test_keytext();
	printf(failures == 0 ? "PASS\n" : "FAIL (%d)\n", failures);
	return failures == 0 ? 0 : 1;
}
