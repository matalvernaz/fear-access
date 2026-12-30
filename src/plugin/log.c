// log.c writes the plugin's log file. It's the first thing to read after any problem in the game.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <share.h>
#include <stdarg.h>
#include <stdio.h>

#include "log.h"

static FILE* log_file = NULL;
static CRITICAL_SECTION log_lock;

void log_open(const wchar_t* folder) {
	wchar_t path[MAX_PATH];
	wchar_t previous[MAX_PATH];
	InitializeCriticalSection(&log_lock);
	if (_snwprintf(path, MAX_PATH, L"%ls\\fear_access.log", folder) < 0 || _snwprintf(previous, MAX_PATH, L"%ls\\fear_access.previous.log", folder) < 0) {
		return;
	}

	// The last session's log is kept beside the new one, so a crash's evidence survives starting the game again.
	MoveFileExW(path, previous, MOVEFILE_REPLACE_EXISTING);

	// Shared, so the log can be opened while the game is still running.
	log_file = _wfsopen(path, L"w", _SH_DENYNO);
}

void log_line(const char* format, ...) {
	if (!log_file) {
		return;
	}
	SYSTEMTIME now;
	GetLocalTime(&now);
	EnterCriticalSection(&log_lock);
	fprintf(log_file, "[%02d:%02d:%02d.%03d] ", now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
	va_list arguments;
	va_start(arguments, format);
	vfprintf(log_file, format, arguments);
	va_end(arguments);
	fputc('\n', log_file);
	fflush(log_file);
	LeaveCriticalSection(&log_lock);
}
