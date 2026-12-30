// gui.h: reading the game's GUI controls (text, lists, sliders, cycles, edit fields, windows) into words. Shared by the menu screens (menus.c) and play (game.c). Every read goes through memory.c, so a bad pointer only fails the read.

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#define TEXT_CAPACITY 512
#define LONG_TEXT_CAPACITY 1024

void copy_text(wchar_t* destination, const wchar_t* source, size_t capacity);
int is_blank(const wchar_t* text);

// Joins two pieces of text with ", " when both have something in them.
void append_part(wchar_t* text, size_t capacity, const wchar_t* part);

// A CLTGUIString's text, and a CLTGUITextCtrl's.
int read_gui_string(uintptr_t gui_string, wchar_t* buffer, size_t capacity);
int read_text(uintptr_t text_control, wchar_t* buffer, size_t capacity);

// A control's one-byte flag (enabled, visible): 1 or 0, or -1 if it can't be read.
int control_flag(uintptr_t control, uint32_t offset);

// Fixed text (a heading, a popup's message): a text control that's disabled and drawn in one colour.
int is_static_label(uintptr_t control);

// A std::vector of pointers, as its first and last pointers at two offsets in an object. Fails for an empty or implausible one.
int read_pointer_array(uintptr_t object, uint32_t first_offset, uint32_t last_offset, uint32_t* first, uint32_t* count);
uintptr_t pointer_at(uint32_t first, uint32_t index);

// The heading of the group the control at index belongs to: the nearest visible fixed text before it.
int group_label(uint32_t first, uint32_t index, wchar_t* text, size_t capacity);

// Says what a control shows, whatever kind it is (a window or list says its selected item). Returns 0 if it can't tell.
int describe_control(uintptr_t control, wchar_t* text, size_t capacity, int depth);

// An edit field: "edit field" and what's in it.
int describe_edit(uintptr_t edit, wchar_t* text, size_t capacity);

// All the fixed text a window shows, its lists included: labels and disabled picture buttons (like the mission screen's objective).
void window_text(uintptr_t window, wchar_t* text, size_t capacity);
