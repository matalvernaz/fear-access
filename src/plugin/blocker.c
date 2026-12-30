// blocker.c: see blocker.h.

#include "blocker.h"

// The walls' own three rays, as heights over the player's middle (walls.c's ray_heights), and how close to one of them an extra ray would be wasted.
static const float main_rays[3] = { 0.0f, 40.0f, 82.0f };
#define NEAR_MAIN_RAY_CM 10.0f
#define LOW_SPACING_CM 14.0f
#define OVER_STEP_CM 8.0f
#define UNDER_TOP_CM 3.0f
#define SAME_THING_CM 30.0f

float blocker_middle(float floor_below_cm) {
	return floor_below_cm >= 45.0f && floor_below_cm <= 110.0f ? floor_below_cm : 90.0f;
}

int blocker_probes(float middle_cm, float headroom_cm, BlockerProbe* probes, int capacity) {
	int count = 0;
	middle_cm = blocker_middle(middle_cm);

	// The body reaches about as far above its middle as its middle is over the floor, less where the ceiling is lower.
	float top = middle_cm + (headroom_cm < middle_cm ? headroom_cm : middle_cm) - UNDER_TOP_CM;

	// Low: from just over what the engine steps up by itself, to just under the middle ray.
	for (float height = BLOCKER_STEP_CM + OVER_STEP_CM; height <= middle_cm - NEAR_MAIN_RAY_CM && count < capacity; height += LOW_SPACING_CM) {
		probes[count].height = height;
		probes[count].low = 1;
		count += 1;
	}

	// The gaps between the three main rays, where the body reaches that high.
	for (int ray = 0; ray < 2 && count < capacity; ray++) {
		float height = middle_cm + (main_rays[ray] + main_rays[ray + 1]) / 2.0f;
		if (height <= top) {
			probes[count].height = height;
			probes[count].low = 0;
			count += 1;
		}
	}
	return count;
}

int blocker_verdict(const BlockerProbe* probes, const float* distances, int count, int* which) {
	int nearest_low = -1;
	int nearest_part = -1;
	for (int probe = 0; probe < count; probe++) {
		if (distances[probe] < 0.0f) {
			continue;
		}
		if (probes[probe].low) {
			if (nearest_low < 0 || distances[probe] < distances[nearest_low]) {
				nearest_low = probe;
			}
		} else if (nearest_part < 0 || distances[probe] < distances[nearest_part]) {
			nearest_part = probe;
		}
	}

	if (nearest_part < 0) {
		*which = nearest_low;
		return nearest_low >= 0 ? BLOCKER_LOW : BLOCKER_NOTHING;
	}

	// What stops the player is the nearest thing. A low hit well in front of anything higher is a low thing of its own, with something else beyond it; a higher hit at about the same distance, or nearer, means the thing reaches up past the middle.
	if (nearest_low >= 0 && distances[nearest_low] + SAME_THING_CM < distances[nearest_part]) {
		*which = nearest_low;
		return BLOCKER_LOW;
	}
	*which = nearest_part;
	return BLOCKER_PART;
}
