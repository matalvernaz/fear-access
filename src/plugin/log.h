// log.h: the plugin's log file, fear_access.log next to the plugin. One timestamped line per event, flushed straight away so a crash loses nothing.

#pragma once

#include <wchar.h>

void log_open(const wchar_t* folder);
void log_line(const char* format, ...);
