// speech.c keeps a short queue of things to say and a background thread that feeds them to fear_access_speech.exe over a named pipe, starting the helper when it isn't running.
//
// The game's thread never waits on the pipe: if the helper is slow or missing, lines wait in the queue (or are dropped once it's full) and the game carries on.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "hidden.h"
#include "log.h"
#include "speech.h"

#define QUEUE_CAPACITY 32
#define LINE_CAPACITY 2048
#define HELPER_RESTART_INTERVAL_MS 5000

typedef struct QueuedLine {
	int interrupt;
	char text[LINE_CAPACITY];
} QueuedLine;

static QueuedLine queue[QUEUE_CAPACITY];
static int queue_start = 0;
static int queue_count = 0;

// Goes up whenever an interrupting line empties the queue, so the sender never removes a line it didn't send.
static unsigned int queue_generation = 0;
static CRITICAL_SECTION queue_lock;
static HANDLE queue_signal = NULL;
static wchar_t helper_path[MAX_PATH];
static HANDLE pipe = INVALID_HANDLE_VALUE;
static DWORD last_helper_start = 0;
static int helper_ever_started = 0;

static void start_helper(void) {
	DWORD now = GetTickCount();
	if (helper_ever_started && now - last_helper_start < HELPER_RESTART_INTERVAL_MS) {
		return;
	}
	helper_ever_started = 1;
	last_helper_start = now;

	wchar_t command_line[MAX_PATH + 64];
	_snwprintf(command_line, MAX_PATH + 64, L"\"%ls\" --parent %lu", helper_path, GetCurrentProcessId());
	STARTUPINFOW startup;
	PROCESS_INFORMATION process;
	ZeroMemory(&startup, sizeof(startup));
	ZeroMemory(&process, sizeof(process));
	startup.cb = sizeof(startup);
	if (!CreateProcessW(helper_path, command_line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &startup, &process)) {
		log_line("couldn't start the speech helper (error %lu); is fear_access_speech.exe next to the plugin?", GetLastError());
		return;
	}
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	log_line("started the speech helper");
}

static int connect_pipe(void) {
	if (pipe != INVALID_HANDLE_VALUE) {
		return 1;
	}
	pipe = CreateFileW(L"\\\\.\\pipe\\fear_access", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	if (pipe != INVALID_HANDLE_VALUE) {
		log_line("connected to the speech helper");
		return 1;
	}

	// Not there yet: start it (at most every few seconds) and let the caller try again shortly.
	start_helper();
	return 0;
}

static int send_line(const QueuedLine* line) {
	char message[LINE_CAPACITY + 4];
	int length = snprintf(message, sizeof(message), "%c|%s\n", line->interrupt ? 'I' : 'Q', line->text);
	if (length <= 0) {
		return 1;
	}
	DWORD written = 0;
	if (!WriteFile(pipe, message, (DWORD)length, &written, NULL)) {
		log_line("lost the speech helper (error %lu); reconnecting", GetLastError());
		CloseHandle(pipe);
		pipe = INVALID_HANDLE_VALUE;
		return 0;
	}
	return 1;
}

static DWORD WINAPI speech_thread(LPVOID unused) {
	(void)unused;
	while (1) {
		WaitForSingleObject(queue_signal, 1000);
		while (1) {
			QueuedLine line;
			unsigned int generation_when_copied;
			EnterCriticalSection(&queue_lock);
			if (queue_count == 0) {
				LeaveCriticalSection(&queue_lock);
				break;
			}
			line = queue[queue_start];
			generation_when_copied = queue_generation;
			LeaveCriticalSection(&queue_lock);

			// Keep the line queued until it's actually sent, so a helper that's still starting doesn't lose the first words.
			if (!connect_pipe()) {
				Sleep(250);
				continue;
			}
			if (!send_line(&line)) {
				continue;
			}
			EnterCriticalSection(&queue_lock);
			if (queue_count > 0 && queue_generation == generation_when_copied) {
				queue_start = (queue_start + 1) % QUEUE_CAPACITY;
				queue_count -= 1;
			}
			LeaveCriticalSection(&queue_lock);
		}
	}
	return 0;
}

void speech_start(const wchar_t* plugin_folder) {
	InitializeCriticalSection(&queue_lock);
	queue_signal = CreateEventW(NULL, FALSE, FALSE, NULL);
	_snwprintf(helper_path, MAX_PATH, L"%ls\\fear_access_speech.exe", plugin_folder);

	// A hidden test run must not be heard: the helper is what reaches the screen reader, and the thread below is the only thing that starts it or writes to it, so in such a run the thread never starts. speech_say still logs every line.
	if (hidden_run()) {
		log_line("speech: this is a hidden test run, so every line goes to this log only and the speech helper isn't started");
		return;
	}
	HANDLE thread = CreateThread(NULL, 0, speech_thread, NULL, 0, NULL);
	if (thread) {
		CloseHandle(thread);
	}
}

void speech_say(const char* utf8_text, int interrupt) {
	if (!utf8_text || !utf8_text[0]) {
		return;
	}
	log_line("say%s: %s", interrupt ? "" : " (queued)", utf8_text);
	if (hidden_run()) {
		return;
	}
	EnterCriticalSection(&queue_lock);

	// Something that interrupts makes everything still waiting out of date.
	if (interrupt) {
		queue_count = 0;
		queue_generation += 1;
	}
	if (queue_count == QUEUE_CAPACITY) {
		queue_start = (queue_start + 1) % QUEUE_CAPACITY;
		queue_count -= 1;
	}
	int slot = (queue_start + queue_count) % QUEUE_CAPACITY;
	queue[slot].interrupt = interrupt;
	strncpy(queue[slot].text, utf8_text, LINE_CAPACITY - 1);
	queue[slot].text[LINE_CAPACITY - 1] = '\0';

	// The pipe protocol is one line per message, so line breaks inside the text become spaces.
	for (char* character = queue[slot].text; *character; character++) {
		if (*character == '\n' || *character == '\r') {
			*character = ' ';
		}
	}
	queue_count += 1;
	LeaveCriticalSection(&queue_lock);
	SetEvent(queue_signal);
}

void speech_say_wide(const wchar_t* text, int interrupt) {
	// Room for any text that fits a line once converted; a longer one (a long briefing) is cut at a whole character rather than dropped.
	char utf8[LINE_CAPACITY * 3];
	int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, sizeof(utf8), NULL, NULL);
	if (length <= 0) {
		log_line("couldn't convert a line for speech (error %lu)", GetLastError());
		return;
	}
	if (length > LINE_CAPACITY) {
		int cut = LINE_CAPACITY - 1;
		while (cut > 0 && ((unsigned char)utf8[cut] & 0xC0) == 0x80) {
			cut -= 1;
		}
		utf8[cut] = '\0';
		log_line("a line was too long to speak whole; it was cut after %d bytes", cut);
	}
	speech_say(utf8, interrupt);
}
