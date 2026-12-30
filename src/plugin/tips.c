// A tip's text names an action between bars where it means a key (keytext.h), and the player's own key for it goes in as the tip is said (keys.c).
//
// tips.c keeps the one-time tips: each has a short id, and the ids already said are one per line in fear_access_tips.txt beside the plugin, read once at start and added to as tips are said. Tips held for later wait in a short list until play is free and no key has been pressed or held for a moment, then come one at a time. A reminder said once each launch waits in the same list and is never written to the file.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "keys.h"
#include "log.h"
#include "settings.h"
#include "tips.h"

#define MAXIMUM_TIPS 64
#define TIP_ID_LENGTH 32
#define MAXIMUM_WAITING 8
#define QUIET_MS 800
#define BETWEEN_TIPS_MS 4000

static wchar_t tips_path[MAX_PATH];
static char seen[MAXIMUM_TIPS][TIP_ID_LENGTH];
static int seen_count = 0;

typedef struct WaitingTip {
	char id[TIP_ID_LENGTH];
	const char* text;
	int each_launch;
} WaitingTip;

static WaitingTip waiting[MAXIMUM_WAITING];
static int waiting_count = 0;
static volatile LONG last_key_at = 0;
static DWORD last_tip_at = 0;

void tips_install(const wchar_t* plugin_folder) {
	char line[TIP_ID_LENGTH + 8];
	_snwprintf(tips_path, MAX_PATH, L"%ls\\fear_access_tips.txt", plugin_folder);
	tips_path[MAX_PATH - 1] = L'\0';
	FILE* file = _wfopen(tips_path, L"r");
	if (!file) {
		return;
	}
	while (seen_count < MAXIMUM_TIPS && fgets(line, sizeof(line), file)) {
		line[strcspn(line, "\r\n")] = '\0';
		if (line[0]) {
			strncpy(seen[seen_count], line, TIP_ID_LENGTH - 1);
			seen[seen_count][TIP_ID_LENGTH - 1] = '\0';
			seen_count += 1;
		}
	}
	fclose(file);
	log_line("tips: %d already said", seen_count);
}

static int already_said(const char* id) {
	for (int index = 0; index < seen_count; index++) {
		if (strcmp(seen[index], id) == 0) {
			return 1;
		}
	}
	return 0;
}

static void mark_said(const char* id) {
	if (seen_count < MAXIMUM_TIPS) {
		strncpy(seen[seen_count], id, TIP_ID_LENGTH - 1);
		seen[seen_count][TIP_ID_LENGTH - 1] = '\0';
		seen_count += 1;
	}
	FILE* file = _wfopen(tips_path, L"a");
	if (file) {
		fprintf(file, "%s\n", id);
		fclose(file);
	}
	log_line("tip: %s", id);
}

// With tips off on the Accessibility page, nothing is said and nothing is marked as said, so turning them on later still has every tip waiting.
int tips_show(const char* id, const char* text) {
	if (!settings.tips || already_said(id)) {
		return 0;
	}
	mark_said(id);
	keys_say(text, 0);
	return 1;
}

static void hold(const char* id, const char* text, int each_launch) {
	if (waiting_count >= MAXIMUM_WAITING) {
		return;
	}
	for (int index = 0; index < waiting_count; index++) {
		if (strcmp(waiting[index].id, id) == 0) {
			return;
		}
	}
	strncpy(waiting[waiting_count].id, id, TIP_ID_LENGTH - 1);
	waiting[waiting_count].id[TIP_ID_LENGTH - 1] = '\0';
	waiting[waiting_count].text = text;
	waiting[waiting_count].each_launch = each_launch;
	waiting_count += 1;
}

void tips_later(const char* id, const char* text) {
	if (!settings.tips || already_said(id)) {
		return;
	}
	hold(id, text, 0);
}

// The caller asks once a launch; with tips off on the Accessibility page it stays unsaid, like every other tip.
void tips_each_launch(const char* id, const char* text) {
	if (!settings.tips) {
		return;
	}
	hold(id, text, 1);
}

void tips_key(void) {
	InterlockedExchange(&last_key_at, (LONG)GetTickCount());
}

void tips_tick(int free_to_move) {
	DWORD now = GetTickCount();

	// Tips turned off while some were waiting: they're dropped unsaid, to come again once tips are back on.
	if (!settings.tips) {
		waiting_count = 0;
		return;
	}
	if (waiting_count == 0 || !free_to_move || now - (DWORD)last_key_at < QUIET_MS || now - last_tip_at < BETWEEN_TIPS_MS) {
		return;
	}

	// While the player holds a key for walking, turning, jumping or firing, NVDA would cut a tip off at the next press. Their own keys for those, whatever they are (keys.c).
	if (keys_busy()) {
		return;
	}
	WaitingTip tip = waiting[0];
	waiting_count -= 1;
	memmove(waiting, waiting + 1, sizeof(WaitingTip) * (size_t)waiting_count);
	last_tip_at = now;
	if (tip.each_launch) {
		log_line("tip: %s (said once each launch)", tip.id);
		keys_say(tip.text, 0);
	} else if (!already_said(tip.id)) {
		mark_said(tip.id);
		keys_say(tip.text, 0);
	}
}
