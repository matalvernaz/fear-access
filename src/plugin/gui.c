// gui.c reads the game's GUI controls into words: text controls, lists, column rows, cycles, sliders, edit fields, windows and picture buttons. The menu screens (menus.c) and play (game.c) both use it.
// Where each value lives was found in patch 1.08's GameClient.dll and checked against its code by tools/gen_build_header.py.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include "build_108.h"
#include "gui.h"
#include "log.h"
#include "memory.h"

#define MAXIMUM_NESTING 4
#define MAXIMUM_COLUMNS 8
#define MAXIMUM_CONTROLS 512

// Unknown control classes are logged once each, so a menu we can't read yet shows up in the log without flooding it.
static char unknown_classes[32][64];
static int unknown_class_count = 0;

void copy_text(wchar_t* destination, const wchar_t* source, size_t capacity) {
	wcsncpy(destination, source, capacity - 1);
	destination[capacity - 1] = L'\0';
}

int is_blank(const wchar_t* text) {
	for (; *text; text++) {
		if (!iswspace(*text)) {
			return 0;
		}
	}
	return 1;
}

void append_part(wchar_t* text, size_t capacity, const wchar_t* part) {
	if (!part || !part[0]) {
		return;
	}
	size_t used = wcslen(text);
	if (used > 0 && used + 2 < capacity) {
		wcscat(text, L", ");
		used += 2;
	}
	if (used + 1 < capacity) {
		wcsncat(text, part, capacity - used - 1);
	}
}

static void note_unknown_class(uintptr_t control) {
	char class_name[64];
	if (!rtti_class_name(control, class_name, sizeof(class_name))) {
		strcpy(class_name, "(no class name)");
	}
	for (int index = 0; index < unknown_class_count; index++) {
		if (strcmp(unknown_classes[index], class_name) == 0) {
			return;
		}
	}
	if (unknown_class_count < 32) {
		strcpy(unknown_classes[unknown_class_count], class_name);
		unknown_class_count += 1;
	}
	log_line("can't read a %s control yet", class_name);
}

// A CLTGUIString keeps its text in a std::wstring 0x30 bytes in.
int read_gui_string(uintptr_t gui_string, wchar_t* buffer, size_t capacity) {
	return memory_read_wstring(gui_string + GUISTRING_TEXT, buffer, capacity);
}

int read_text(uintptr_t text_control, wchar_t* buffer, size_t capacity) {
	return read_gui_string(text_control + TEXTCTRL_STRING, buffer, capacity);
}

int control_flag(uintptr_t control, uint32_t offset) {
	uint8_t value = 0;
	if (!memory_read_u8(control + offset, &value)) {
		return -1;
	}
	return value != 0;
}

// Fixed text on a screen (a heading, the current profile, a popup's message) is a text control that's disabled and drawn in one colour; a greyed-out choice has distinct colours.
int is_static_label(uintptr_t control) {
	uint32_t colours[3];
	if (control_flag(control, CONTROL_ENABLED) != 0) {
		return 0;
	}
	if (!memory_read(control + CONTROL_COLOR_SELECTED, colours, sizeof(colours))) {
		return 0;
	}
	return colours[0] == colours[1] && colours[1] == colours[2] && rtti_is(control, "CLTGUITextCtrl");
}

int read_pointer_array(uintptr_t object, uint32_t first_offset, uint32_t last_offset, uint32_t* first, uint32_t* count) {
	uint32_t last = 0;
	if (!memory_read_u32(object + first_offset, first) || !memory_read_u32(object + last_offset, &last)) {
		return 0;
	}
	if (*first == 0 || last < *first || (last - *first) % 4 != 0) {
		return 0;
	}
	*count = (last - *first) / 4;
	return *count > 0 && *count <= MAXIMUM_CONTROLS;
}

uintptr_t pointer_at(uint32_t first, uint32_t index) {
	uint32_t value = 0;
	if (!memory_read_u32(first + index * 4u, &value)) {
		return 0;
	}
	return value;
}

int group_label(uint32_t first, uint32_t index, wchar_t* text, size_t capacity) {
	text[0] = L'\0';
	while (index-- > 0) {
		uintptr_t control = pointer_at(first, index);
		if (control == 0 || control_flag(control, CONTROL_VISIBLE) != 1 || !is_static_label(control)) {
			continue;
		}
		if (read_text(control, text, capacity) > 0 && !is_blank(text)) {
			return 1;
		}
		text[0] = L'\0';
	}
	return 0;
}

static int describe_list(uintptr_t list, wchar_t* text, size_t capacity, int depth) {
	uint32_t first = 0;
	uint32_t count = 0;
	uint32_t current = 0;
	if (!read_pointer_array(list, LIST_ITEMS_FIRST, LIST_ITEMS_LAST, &first, &count) || !memory_read_u32(list + LIST_CURRENT_INDEX, &current) || current >= count) {
		return 0;
	}
	uintptr_t item = pointer_at(first, current);
	return item != 0 && describe_control(item, text, capacity, depth + 1);
}

// A window (the profile list, a popup, an in-game menu) passes keys to its selected control, so that's what to describe.
static int describe_window(uintptr_t window, wchar_t* text, size_t capacity, int depth) {
	uint32_t first = 0;
	uint32_t count = 0;
	uint32_t current = 0;
	if (!read_pointer_array(window, WINDOW_CONTROLS_FIRST, WINDOW_CONTROLS_LAST, &first, &count) || !memory_read_u32(window + WINDOW_CURRENT_INDEX, &current) || current >= count) {
		return 0;
	}
	uintptr_t control = pointer_at(first, current);
	return control != 0 && describe_control(control, text, capacity, depth + 1);
}

static int describe_columns(uintptr_t row, wchar_t* text, size_t capacity) {
	uint32_t first = 0;
	uint32_t count = 0;
	if (!read_pointer_array(row, COLUMNS_FIRST, COLUMNS_LAST, &first, &count) || count > MAXIMUM_COLUMNS) {
		return 0;
	}
	for (uint32_t index = 0; index < count; index++) {
		uintptr_t column = pointer_at(first, index);
		wchar_t part[TEXT_CAPACITY];
		if (column != 0 && read_text(column, part, TEXT_CAPACITY) > 0) {
			append_part(text, capacity, part);
		}
	}
	return text[0] != L'\0';
}

static int describe_cycle(uintptr_t cycle, wchar_t* text, size_t capacity) {
	wchar_t header[TEXT_CAPACITY];
	wchar_t value[TEXT_CAPACITY];
	uint32_t first = 0;
	uint32_t last = 0;
	uint8_t selected = 0;
	header[0] = L'\0';
	value[0] = L'\0';
	read_gui_string(cycle + CYCLE_HEADER_STRING, header, TEXT_CAPACITY);
	if (memory_read_u32(cycle + CYCLE_STRINGS_FIRST, &first) && memory_read_u32(cycle + CYCLE_STRINGS_LAST, &last) && memory_read_u8(cycle + CYCLE_SELECTED_INDEX, &selected)) {
		uint32_t count = (last - first) / 4;
		uint32_t value_string = 0;
		if (first != 0 && last >= first && selected < count && memory_read_u32(first + selected * 4u, &value_string) && value_string != 0) {
			read_gui_string(value_string, value, TEXT_CAPACITY);
		}
	}
	append_part(text, capacity, header);
	append_part(text, capacity, value);
	return text[0] != L'\0';
}

static int describe_slider(uintptr_t slider, wchar_t* text, size_t capacity) {
	wchar_t label[TEXT_CAPACITY];
	wchar_t display[TEXT_CAPACITY];
	int32_t minimum = 0;
	int32_t maximum = 0;
	int32_t position = 0;
	label[0] = L'\0';
	display[0] = L'\0';
	read_gui_string(slider + SLIDER_LABEL_STRING, label, TEXT_CAPACITY);
	read_gui_string(slider + SLIDER_DISPLAY_STRING, display, TEXT_CAPACITY);
	append_part(text, capacity, label);

	// Some sliders print their own value (like "50%"); for the rest, say where the slider sits.
	if (display[0]) {
		append_part(text, capacity, display);
	} else if (memory_read(slider + SLIDER_MINIMUM, &minimum, 4) && memory_read(slider + SLIDER_MAXIMUM, &maximum, 4) && memory_read(slider + SLIDER_POSITION, &position, 4)) {
		wchar_t value[64];
		if (maximum > minimum) {
			int percent = (int)(((int64_t)(position - minimum) * 100) / (maximum - minimum));
			_snwprintf(value, 64, L"%d percent", percent);
		} else {
			_snwprintf(value, 64, L"%d", position);
		}
		append_part(text, capacity, value);
	}
	return text[0] != L'\0';
}

// An edit field says so, then what's in it (as Wandsong does).
int describe_edit(uintptr_t edit, wchar_t* text, size_t capacity) {
	wchar_t value[TEXT_CAPACITY];
	if (memory_read_wstring(edit + EDIT_TEXT, value, TEXT_CAPACITY) < 0) {
		value[0] = L'\0';
	}
	append_part(text, capacity, L"edit field");
	append_part(text, capacity, value[0] ? value : L"empty");
	return 1;
}

static int read_texture_button(uintptr_t button, wchar_t* text, size_t capacity) {
	return read_gui_string(button + TEXTURE_BUTTON_TEXT, text, capacity);
}

int describe_control(uintptr_t control, wchar_t* text, size_t capacity, int depth) {
	text[0] = L'\0';
	if (depth >= MAXIMUM_NESTING) {
		return 0;
	}
	if (rtti_is(control, "CLTGUIWindow")) {
		return describe_window(control, text, capacity, depth);
	}
	if (rtti_is(control, "CLTGUIListCtrl")) {
		return describe_list(control, text, capacity, depth);
	}
	if (rtti_is(control, "CLTGUIColumnCtrl")) {
		return describe_columns(control, text, capacity);
	}
	if (rtti_is(control, "CLTGUISlider")) {
		return describe_slider(control, text, capacity);
	}
	if (rtti_is(control, "CLTGUICycleCtrl")) {
		return describe_cycle(control, text, capacity);
	}
	if (rtti_is(control, "CLTGUIEditCtrl")) {
		return describe_edit(control, text, capacity);
	}
	if (rtti_is(control, "CLTGUITextCtrl")) {
		return read_text(control, text, capacity) > 0;
	}
	if (rtti_is(control, "CLTGUITextureButton")) {
		return read_texture_button(control, text, capacity) > 0;
	}
	note_unknown_class(control);
	return 0;
}

// The fixed text among a window's controls (and those of the lists inside it), in order.
static void collect_fixed_text(uintptr_t holder, uint32_t first_offset, uint32_t last_offset, wchar_t* text, size_t capacity, int depth) {
	uint32_t first = 0;
	uint32_t count = 0;
	if (depth > 1 || !read_pointer_array(holder, first_offset, last_offset, &first, &count)) {
		return;
	}
	for (uint32_t index = 0; index < count && index < 64; index++) {
		uintptr_t control = pointer_at(first, index);
		wchar_t part[LONG_TEXT_CAPACITY];
		part[0] = L'\0';
		if (control == 0 || control_flag(control, CONTROL_VISIBLE) != 1) {
			continue;
		}
		if (rtti_is(control, "CLTGUIListCtrl")) {
			collect_fixed_text(control, LIST_ITEMS_FIRST, LIST_ITEMS_LAST, text, capacity, depth + 1);
		} else if (is_static_label(control)) {
			read_text(control, part, LONG_TEXT_CAPACITY);
		} else if (control_flag(control, CONTROL_ENABLED) == 0 && rtti_is(control, "CLTGUITextureButton")) {
			read_texture_button(control, part, LONG_TEXT_CAPACITY);
		}
		if (part[0] && !is_blank(part)) {
			append_part(text, capacity, part);
		}
	}
}

void window_text(uintptr_t window, wchar_t* text, size_t capacity) {
	text[0] = L'\0';
	collect_fixed_text(window, WINDOW_CONTROLS_FIRST, WINDOW_CONTROLS_LAST, text, capacity, 0);
}
