// memory.c reads the game's memory through ReadProcessMemory on our own process: an address that isn't readable just fails the read instead of crashing the game.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

#include "memory.h"

// Visual C++ 2003's std::wstring: an allocator slot, a 16-byte union (8 characters inline, or a pointer), the length, then the capacity.
#define WSTRING_BUFFER_OFFSET 4
#define WSTRING_SIZE_OFFSET 20
#define WSTRING_CAPACITY_OFFSET 24
#define WSTRING_INLINE_CHARACTERS 8
#define STRING_INLINE_CHARACTERS 16
#define WSTRING_SANE_LENGTH 4096

int memory_read(uintptr_t address, void* buffer, size_t size) {
	if (address < 0x10000) {
		return 0;
	}
	SIZE_T copied = 0;
	if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)address, buffer, size, &copied)) {
		return 0;
	}
	return copied == size;
}

int memory_write(uintptr_t address, const void* buffer, size_t size) {
	if (address < 0x10000) {
		return 0;
	}
	SIZE_T copied = 0;
	if (!WriteProcessMemory(GetCurrentProcess(), (LPVOID)address, buffer, size, &copied)) {
		return 0;
	}
	return copied == size;
}

int memory_read_u32(uintptr_t address, uint32_t* value) {
	return memory_read(address, value, sizeof(*value));
}

int memory_read_u16(uintptr_t address, uint16_t* value) {
	return memory_read(address, value, sizeof(*value));
}

int memory_read_u8(uintptr_t address, uint8_t* value) {
	return memory_read(address, value, sizeof(*value));
}

int memory_read_string(uintptr_t address, char* buffer, size_t buffer_length) {
	uint32_t length = 0;
	uint32_t capacity = 0;
	if (buffer_length == 0) {
		return -1;
	}
	buffer[0] = '\0';
	if (!memory_read_u32(address + WSTRING_SIZE_OFFSET, &length) || !memory_read_u32(address + WSTRING_CAPACITY_OFFSET, &capacity) || length > capacity || length > WSTRING_SANE_LENGTH) {
		return -1;
	}
	uintptr_t characters = address + WSTRING_BUFFER_OFFSET;
	if (capacity >= STRING_INLINE_CHARACTERS) {
		uint32_t pointer = 0;
		if (!memory_read_u32(characters, &pointer)) {
			return -1;
		}
		characters = pointer;
	}
	size_t to_copy = length;
	if (to_copy >= buffer_length) {
		to_copy = buffer_length - 1;
	}
	if (to_copy > 0 && !memory_read(characters, buffer, to_copy)) {
		buffer[0] = '\0';
		return -1;
	}
	buffer[to_copy] = '\0';
	return (int)to_copy;
}

int memory_read_wstring(uintptr_t address, wchar_t* buffer, size_t buffer_length) {
	uint32_t length = 0;
	uint32_t capacity = 0;
	if (buffer_length == 0) {
		return -1;
	}
	buffer[0] = L'\0';
	if (!memory_read_u32(address + WSTRING_SIZE_OFFSET, &length)) {
		return -1;
	}
	if (!memory_read_u32(address + WSTRING_CAPACITY_OFFSET, &capacity)) {
		return -1;
	}

	// A real string never holds more than it has room for, and menu text is never this long.
	if (length > capacity || length > WSTRING_SANE_LENGTH) {
		return -1;
	}
	uintptr_t characters = address + WSTRING_BUFFER_OFFSET;
	if (capacity >= WSTRING_INLINE_CHARACTERS) {
		uint32_t pointer = 0;
		if (!memory_read_u32(characters, &pointer)) {
			return -1;
		}
		characters = pointer;
	}
	size_t to_copy = length;
	if (to_copy >= buffer_length) {
		to_copy = buffer_length - 1;
	}
	if (to_copy > 0 && !memory_read(characters, buffer, to_copy * sizeof(wchar_t))) {
		buffer[0] = L'\0';
		return -1;
	}
	buffer[to_copy] = L'\0';
	return (int)to_copy;
}

// The type descriptor's name is ".?AVName@@"; this trims it to "Name".
static int read_type_name(uint32_t type_descriptor, char* buffer, size_t buffer_length) {
	char decorated[160];
	memset(decorated, 0, sizeof(decorated));
	if (!memory_read(type_descriptor + 8, decorated, sizeof(decorated) - 1)) {
		return 0;
	}
	if (strncmp(decorated, ".?AV", 4) != 0 && strncmp(decorated, ".?AU", 4) != 0) {
		return 0;
	}
	char* end = strstr(decorated, "@@");
	if (!end) {
		return 0;
	}
	*end = '\0';
	strncpy(buffer, decorated + 4, buffer_length - 1);
	buffer[buffer_length - 1] = '\0';
	return 1;
}

int rtti_vtable_class_name(uintptr_t vtable, char* buffer, size_t buffer_length) {
	uint32_t locator = 0;
	uint32_t type_descriptor = 0;
	if (!memory_read_u32(vtable - 4, &locator)) {
		return 0;
	}
	if (!memory_read_u32(locator + 12, &type_descriptor)) {
		return 0;
	}
	return read_type_name(type_descriptor, buffer, buffer_length);
}

int rtti_class_name(uintptr_t object, char* buffer, size_t buffer_length) {
	uint32_t vtable = 0;
	if (!memory_read_u32(object, &vtable)) {
		return 0;
	}
	return rtti_vtable_class_name(vtable, buffer, buffer_length);
}

int rtti_is(uintptr_t object, const char* class_name) {
	uint32_t vtable = 0;
	uint32_t locator = 0;
	uint32_t hierarchy = 0;
	uint32_t base_count = 0;
	uint32_t base_array = 0;
	if (!memory_read_u32(object, &vtable)) {
		return 0;
	}
	if (!memory_read_u32(vtable - 4, &locator)) {
		return 0;
	}
	if (!memory_read_u32(locator + 16, &hierarchy)) {
		return 0;
	}
	if (!memory_read_u32(hierarchy + 8, &base_count)) {
		return 0;
	}
	if (!memory_read_u32(hierarchy + 12, &base_array)) {
		return 0;
	}
	if (base_count > 64) {
		return 0;
	}

	// The hierarchy lists the class itself first, then every class it derives from.
	for (uint32_t index = 0; index < base_count; index++) {
		uint32_t base_descriptor = 0;
		uint32_t type_descriptor = 0;
		char name[128];
		if (!memory_read_u32(base_array + index * 4, &base_descriptor)) {
			return 0;
		}
		if (!memory_read_u32(base_descriptor, &type_descriptor)) {
			return 0;
		}
		if (read_type_name(type_descriptor, name, sizeof(name)) && strcmp(name, class_name) == 0) {
			return 1;
		}
	}
	return 0;
}
