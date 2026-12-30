// memory.h: reading the game's objects without ever crashing on a bad pointer, plus the two things we read most: Visual C++ 2003 wide strings and the class name behind any object.

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

int memory_read(uintptr_t address, void* buffer, size_t size);
int memory_read_u32(uintptr_t address, uint32_t* value);
int memory_read_u16(uintptr_t address, uint16_t* value);
int memory_read_u8(uintptr_t address, uint8_t* value);

// Writes the game's memory the same guarded way: a bad address fails the write instead of crashing the game.
int memory_write(uintptr_t address, const void* buffer, size_t size);

// Reads a std::wstring as Visual C++ 2003 lays it out. Returns the length, or -1 if it doesn't look like a string.
int memory_read_wstring(uintptr_t address, wchar_t* buffer, size_t buffer_length);

// The same for a narrow std::string (msvcp71's layout, 16 characters held inline). Returns the length, or -1.
int memory_read_string(uintptr_t address, char* buffer, size_t buffer_length);

// The class an object belongs to, from its vtable's run-time type information, like "CLTGUITextCtrl".
int rtti_class_name(uintptr_t object, char* buffer, size_t buffer_length);

// True if the object is that class or derives from it.
int rtti_is(uintptr_t object, const char* class_name);

// The class a vtable belongs to.
int rtti_vtable_class_name(uintptr_t vtable, char* buffer, size_t buffer_length);
