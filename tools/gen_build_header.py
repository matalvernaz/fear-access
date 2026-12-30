# gen_build_header.py writes src/plugin/build_108.h: where the menu code and data live in patch 1.08's GameClient.dll, found through its RTTI and checked against the SDK source, so the plugin can hook menus without guessing.
#
# Usage: ~/venvs/zig/bin/python -I tools/gen_build_header.py <GameClient.dll from FEARE_8.Arch00> <output header>
#
# Every fact below was read from the DLL or checked against its code; the checks fail loudly if a different build is passed in.

import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import pe

EXPECTED_TIMESTAMP = 1156541223

# CBaseScreen's virtual functions, numbered in the order BaseScreen.h declares them (checked by disassembly below).
SLOT_ESCAPE = 5
SLOT_UPDATE = 7
SLOT_ON_FOCUS = 8
SLOT_HANDLE_KEY_DOWN = 10

# Render's slot in every GUI control's vtable, the in-game menus included.
MENU_SLOT_RENDER = 4

# Globals, as offsets from GameClient.dll's base: g_pInterfaceMgr, g_pPlayerMgr, g_pPlayerStats, g_pGameMsgs, and the Credits singleton with its construction flag.
INTERFACE_MANAGER_GLOBAL = 0x1ABEB0
PLAYER_MANAGER_GLOBAL = 0x1ACAC4
PLAYER_STATS_GLOBAL = 0x1ACF28
GAME_MESSAGES_GLOBAL = 0x1ABD58
CREDITS_INSTANCE = 0x1ABFCC
CREDITS_GUARD = 0x1ABFEC
CLIENT_SHELL_GLOBAL = 0x1A4FE8
LTCLIENT_GLOBAL = 0x1A5418

# The special effects manager inside CGameClientShell: one list per effect type, 16 bytes each.
SFX_LISTS = 0x60E8
MULTIPLAYER_CHECK = 0x24450
COMMON_LT_GLOBAL = 0x1AFA44
PICKUP_GET_NAME = 0x9F9C0
MISSION_MANAGER_GLOBAL = 0x1AC5E0
BIND_MANAGER_INSTANCE = 0x1A4060
PLAYER_MAY_MOVE = 0x88
# The way from the player manager to whether the game carries the player along: its move manager, that one's vehicle manager, and the physics model there (1 is a ride, the SDK's PPM_LURE; 0 is on foot).
PLAYER_MOVE_MANAGER = 0x14
MOVE_VEHICLE_MANAGER = 0x3D8
VEHICLE_PHYSICS_MODEL = 0x18
PHYSICS_MODEL_LURE = 1
# The player body manager (one instance, made the first time the game asks for it) and its flag for an animation the level plays on the player's body.
BODY_MANAGER_INSTANCE = 0x1A3560
BODY_MANAGER_GUARD = 0x1A3B50
BODY_PLAYING_SPECIAL = 0x59C
BIND_INPUT_ENABLED = 0x4C
SFX_LIST_BYTES = 16
SFX_CHARACTER = 11

# The Accessibility page in the game's Options (docs/options.md): the game's operator new, CBaseScreen's constructor and the helpers that build a screen, as offsets from GameClient.dll's base, and the slots used.
GAME_OPERATOR_NEW = 0x16BE1A
SCREEN_CONSTRUCTOR = 0x9930
SCREEN_CREATE_TITLE = 0x6430
SCREEN_CREATE_TEXT = 0x6B90
SCREEN_CREATE_CYCLE = 0x7BB0
SCREEN_CREATE_SLIDER = 0x7CA0
SCREEN_ADD_CONTROL = 0xA2D0
SCREEN_REMOVE_CONTROL = 0x8760
SCREEN_USE_BACK = 0xA380
SCREEN_SLOT_INIT = 2
SCREEN_SLOT_BUILD = 4
SCREEN_SLOT_UPDATE_DATA = 26
MANAGER_SLOT_GET_SCREEN = 27
CYCLE_SLOT_ADD_STRING = 55
ACCESSIBILITY_SCREEN = 39

# The mod's actions in the game's Controls list (docs/controls.md): the command list and its one builder, the bind manager's functions, the engine's input and the current profile.
INIT_COMMANDS = 0xC8090
INIT_COMMANDS_CALL = 0xCB8EB
COMMAND_ARRAY = 0x1AD04C
COMMAND_PUSH_BACK = 0xC7710
COMMAND_DATA_VTABLE = 0x17EE58
STRING_EDIT_GLOBAL = 0x1B04A0
BIND_GET_VALUE = 0xA4A0
BIND_SET_BINDING = 0xBC40
BIND_GET_DEVICE_BINDING = 0xA760
INPUT_GLOBAL = 0x1ACFCC
CURRENT_PROFILE_GLOBAL = 0x1ACFD0
PROFILE_APPLY_BINDINGS = 0xC5BF0
PROFILE_SET_BINDINGS = 0xCA350
PROFILE_SAVE = 0xC6E60

# Naming a key as the Controls screen does (docs/controls.md): the game's LoadString, and the screen's own function that names a binding's control (CScreenConfigure::GetControlName), which the checks below read the engine's description layout from.
LOAD_STRING = 0x4E20
CONTROL_NAME = 0xD2800
INPUT_SLOT_DEVICE_DESCRIPTION = 3
INPUT_SLOT_OBJECT_DESCRIPTION = 7

# What a hidden test run answers in place of the real devices (src/plugin/hidden.c): whether a device is ready, one control's value, and a row of controls' values. BIND_INPUT_GLOBAL is the bind manager's own pointer to the engine's input, SCREEN_CONFIGURE_INPUT_GLOBAL the Controls screen's, and DEVICE_VALUES_CALL the place where that screen, taking a new key, asks for one control's value.
INPUT_SLOT_DEVICE_READY = 6
INPUT_SLOT_OBJECT_VALUE = 11
INPUT_SLOT_DEVICE_VALUES = 12
BIND_INPUT_GLOBAL = 0x1A404C
SCREEN_CONFIGURE_INPUT_GLOBAL = 0x1ADC88
DEVICE_VALUES_CALL = 0xD4408
DESCRIPTION_NAME_CHARACTERS = 261
DESCRIPTION_DISPLAY_NAME = 522
DESCRIPTION_CATEGORY = 1044
KEY_WORD_IDS = ("IDS_DEVICE_MOUSE", "IDS_WHEEL_UP", "IDS_WHEEL_DOWN", "IDS_MOUSE_BUTTONNUM", "IDS_DEVICE_JOYSTICK")

# The game's commands the mod asks about by number (whether the player holds a key for one): the name the header gives each, and the action's name in the game's command list, from which the checks below read the number.
GAME_COMMANDS = (("FORWARD", "Forward"), ("REVERSE", "Backward"), ("STRAFE_LEFT", "StrafeLeft"), ("STRAFE_RIGHT", "StrafeRight"), ("LOOK_DOWN", "LookDown"), ("LOOK_UP", "LookUp"), ("TURN_RIGHT", "TurnRight"), ("TURN_LEFT", "TurnLeft"), ("DUCK", "Duck"), ("JUMP", "Jump"), ("FIRE", "Fire"), ("MELEE", "Alt-Fire"))


def require(condition, message):
	if not condition:
		raise SystemExit(f"Check failed: {message}. This doesn't look like patch 1.08's GameClient.dll.")


def code_text(executable, rva, count):
	return "\n".join(pe.disassemble(executable, rva, count))


def command_rows(executable, rva, count):
	"""The rows InitCommands adds one after another before its loops: each a dict with the action's name, its command number, its type (the list it shows in) and its label's string id.

	Every row is built on the stack at esp + 0x14 (the string id at +4, the number at +8, the type at +0x4C; values are sometimes kept in a register), its action copied in with strncpy (the call through esi, with 63 as the length), and then handed to push_back. The compiler stores the fields between the pushes for that copy, so a field's offset from esp is 4 more for each push not yet cleared.
	"""
	rows = []
	registers = {}
	depth = 0
	row = {}
	pushes = []

	def text_at(address):
		start = executable.rva_to_offset(address - executable.image_base)
		return executable.data[start:executable.data.index(b"\x00", start)].decode("latin-1")

	for line in pe.disassemble(executable, rva, count):
		operation, _, operands = line.split("  ", 1)[1].strip().partition(" ")
		if operation == "ret":
			break
		if operation == "push":
			depth += 1
			pushes.append(operands)
			continue
		if operation == "call":
			if operands == "esi":
				if len(pushes) >= 3 and pushes[-3] == "0x3f" and re.fullmatch(r"0x[0-9a-f]+", pushes[-2]):
					row["action"] = text_at(int(pushes[-2], 16))
				depth -= 3
			elif operands == f"{executable.image_base + COMMAND_PUSH_BACK:#x}":
				depth -= 1
				rows.append(row)
				row = {}
			elif not rows:
				# The call that reserves the list's room, before the first row.
				depth = 0
			else:
				# Any other call: the straight rows are over.
				break
			pushes = []
			for register in ("eax", "ecx", "edx"):
				registers.pop(register, None)
			continue
		stored = re.fullmatch(r"dword ptr \[esp \+ (0x[0-9a-f]+)\], (\w+)", operands) if operation == "mov" else None
		if stored:
			field = int(stored.group(1), 16) - 4 * depth - 0x14
			source = stored.group(2)
			value = int(source, 0) if re.fullmatch(r"0x[0-9a-f]+|\d+", source) else registers.get(source)
			if field == 4 and value is not None:
				row["label"] = text_at(value)
			elif field == 8:
				row["number"] = value
			elif field == 0x4C:
				row["type"] = value
			continue
		loaded = re.fullmatch(r"(e[a-z]{2}), (0x[0-9a-f]+|\d+)", operands)
		copied = re.fullmatch(r"(e[a-z]{2}), (e[a-z]{2})", operands)
		if operation == "mov" and loaded:
			registers[loaded.group(1)] = int(loaded.group(2), 0)
		elif operation == "xor" and copied and copied.group(1) == copied.group(2):
			registers[copied.group(1)] = 0
		elif operation == "mov" and copied:
			registers[copied.group(1)] = registers.get(copied.group(2))
		elif operation == "inc" and registers.get(operands) is not None:
			registers[operands] += 1
		elif not operands.startswith("esp") and re.match(r"e[a-z]{2}\b", operands) and operation in ("lea", "add", "sub", "dec", "pop", "or", "and", "mov", "inc"):
			registers.pop(operands[:3], None)
	return rows


def strip_addresses(listing):
	"""A disassembly listing without each line's address, with a newline after every instruction, so a check can ask for instructions that follow one another."""
	return "".join(line.split("  ", 1)[1].rstrip() + "\n" for line in listing.split("\n") if "  " in line)


def main(arguments):
	if len(arguments) != 2:
		print("Usage: gen_build_header.py <GameClient.dll> <output header>")
		return 2
	executable = pe.PortableExecutable(arguments[0])
	require(executable.timestamp == EXPECTED_TIMESTAMP, f"timestamp {executable.timestamp}")
	classes = pe.find_rtti(executable)

	def primary_vtable(class_name):
		tables = [table for table in classes[class_name]["vtables"] if table["this_offset"] == 0]
		require(len(tables) == 1, f"{class_name} has {len(tables)} primary vtables")
		return tables[0]["rva"]

	# Every menu screen class: CBaseScreen and everything derived from it.
	screen_classes = sorted(name for name, info in classes.items() if name == "CBaseScreen" or "CBaseScreen" in info["bases"])
	require(len(screen_classes) > 30, f"only {len(screen_classes)} screen classes")

	# The slots must hold what the SDK says: OnFocus reads its bool argument, HandleKeyDown switches on keys from Enter (0x0D) to Down (0x28).
	base_table = pe.vtable_entries(executable, primary_vtable("CBaseScreen"))
	require("mov al, byte ptr [esp + 4]" in code_text(executable, base_table[SLOT_ON_FOCUS], 2), "OnFocus slot")
	key_code = code_text(executable, base_table[SLOT_HANDLE_KEY_DOWN], 8)
	require("lea eax, [edi - 0xd]" in key_code and "cmp eax, 0x1b" in key_code, "HandleKeyDown slot")

	# The text control's GetString (slot 62) is "this + 0x84, then wstring::c_str", which pins its string at 0x84.
	text_table = pe.vtable_entries(executable, primary_vtable("CLTGUITextCtrl"))
	require("add ecx, 0x84" in code_text(executable, text_table[62], 1), "CLTGUITextCtrl::GetString")

	# The cycle control's OnLeft reads its string list at 0xE4 and 0xE8 and its choice at 0x120.
	cycle_code = code_text(executable, pe.vtable_entries(executable, primary_vtable("CLTGUICycleCtrl"))[20], 12)
	require("[esi + 0xe4]" in cycle_code and "[esi + 0xe8]" in cycle_code and "[esi + 0x120]" in cycle_code, "CLTGUICycleCtrl layout")

	# The slider's OnLeft reads display-only at 0x170, the position at 0x180 and the minimum at 0x178.
	slider_code = code_text(executable, pe.vtable_entries(executable, primary_vtable("CLTGUISlider"))[20], 14)
	require("[edi + 0x170]" in slider_code and "[edi + 0x180]" in slider_code and "[edi + 0x178]" in slider_code, "CLTGUISlider layout")

	# The slider's OnRight reads the maximum at 0x17C, and its FlushTextureStrings calls the same CLTGUIString function on the label (0x54) and the display (0xE0).
	slider_table = pe.vtable_entries(executable, primary_vtable("CLTGUISlider"))
	require("[edi + 0x17c]" in code_text(executable, slider_table[21], 10), "CLTGUISlider maximum")
	flush_code = code_text(executable, slider_table[6], 6)
	require("lea ecx, [esi + 0x54]" in flush_code and "lea ecx, [esi + 0xe0]" in flush_code, "CLTGUISlider strings")
	string_flush_call = [line for line in flush_code.splitlines() if "call" in line][0].split()[-1]

	# CBaseScreen::Term runs that same CLTGUIString function on the screen's title at 0x18.
	term_code = code_text(executable, base_table[3], 6)
	require("lea ecx, [esi + 0x18]" in term_code and string_flush_call in term_code, "CBaseScreen title string")

	# The list's OnUp indexes its items (0x650, 0x654) with its current index (0x58).
	list_code = code_text(executable, pe.vtable_entries(executable, primary_vtable("CLTGUIListCtrl"))[22], 14)
	require("[esi + 0x650]" in list_code and "[esi + 0x654]" in list_code and "[esi + 0x58]" in list_code, "CLTGUIListCtrl layout")

	# The column control's OnLeft walks its columns at 0x80 and 0x84.
	column_code = code_text(executable, pe.vtable_entries(executable, primary_vtable("CLTGUIColumnCtrl"))[20], 10)
	require("[ecx + 0x80]" in column_code and "[ecx + 0x84]" in column_code, "CLTGUIColumnCtrl layout")

	# CBaseScreen::OnUp gets the selected control from the array at 0xD8 and 0xDC with the 16-bit selection at 0x124.
	screen_code = code_text(executable, base_table[27], 12)
	require("[esi + 0xd8]" in screen_code and "[esi + 0xdc]" in screen_code and "word ptr [esi + 0x124]" in screen_code, "CBaseScreen layout")

	# CBaseScreen::HandleKeyDown hands keys to the control that has captured them, kept at 0xE8; CScreenProfile::Escape clears it (SetCapture(NULL), inline) after hiding its profile list window.
	require("mov eax, dword ptr [ecx + 0xe8]" in code_text(executable, base_table[SLOT_HANDLE_KEY_DOWN], 30), "CBaseScreen capture")
	profile_escape = code_text(executable, pe.vtable_entries(executable, primary_vtable("CScreenProfile"))[SLOT_ESCAPE], 12)
	require("mov dword ptr [esi + 0xe8], 0" in profile_escape and "mov byte ptr [esi + 0xec], 0" in profile_escape, "CScreenProfile::Escape clears the capture")

	# CBaseScreen::Escape (slot 5) asks the screen manager (0xC) for the previous screen, or else has g_pInterfaceMgr change state. Render (slot 6) draws the background texture at 0x158; UpdateInterfaceSFX (slot 7) is CBaseScreen's plain "return true".
	interface_global = executable.image_base + INTERFACE_MANAGER_GLOBAL
	escape_code = code_text(executable, base_table[SLOT_ESCAPE], 24)
	require("mov ecx, dword ptr [esi + 0xc]" in escape_code and "call dword ptr [eax + 0x48]" in escape_code, "CBaseScreen::Escape slot")
	require(f"mov ecx, dword ptr [{interface_global:#x}]" in escape_code and f"mov ecx, dword ptr [{interface_global:#x}]" in profile_escape, "g_pInterfaceMgr read by both Escapes")
	require("mov eax, dword ptr [esi + 0x158]" in code_text(executable, base_table[6], 6), "CBaseScreen::Render slot")
	update_code = [line.strip() for line in code_text(executable, base_table[SLOT_UPDATE], 2).splitlines()]
	require(update_code[0].endswith("mov al, 1") and update_code[1].endswith("ret"), "CBaseScreen::UpdateInterfaceSFX slot")

	# The CInterfaceMgr constructor stores its vtable in the object, then the object's address in g_pInterfaceMgr ("mov dword ptr [global], esi"): exactly one such store exists.
	interface_vtable = executable.image_base + primary_vtable("CInterfaceMgr")
	text = executable.section(".text")
	text_bytes = executable.data[text["raw_pointer"]:text["raw_pointer"] + text["raw_size"]]
	global_store = b"\x89\x35" + interface_global.to_bytes(4, "little")
	require(text_bytes.count(global_store) == 1, "one store of the interface manager into g_pInterfaceMgr")
	store_at = text_bytes.find(global_store)
	require((b"\xc7\x06" + interface_vtable.to_bytes(4, "little")) in text_bytes[max(0, store_at - 0x400):store_at], "the CInterfaceMgr constructor sets g_pInterfaceMgr")

	# CInterfaceMgr::OnKeyDown (its slot 8) sends keys to the message box at 0x3194 while its visible flag (0x3194 + 0x578) is set, unless a level is loading (game state 3 at 0x8).
	interface_key_code = code_text(executable, pe.vtable_entries(executable, primary_vtable("CInterfaceMgr"))[8], 40)
	require("mov al, byte ptr [esi + 0x370c]" in interface_key_code and "cmp dword ptr [esi + 8], 3" in interface_key_code and "lea ecx, [esi + 0x3194]" in interface_key_code, "CInterfaceMgr::OnKeyDown and its message box")
	interface_key_lines = interface_key_code.splitlines()
	box_call = [line for index, line in enumerate(interface_key_lines) if index > 0 and "lea ecx, [esi + 0x3194]" in interface_key_lines[index - 1]][0]
	require(box_call.split()[1] == "call", "CMessageBox::HandleKeyDown call")

	# CMessageBox::HandleKeyDown: visible flag at 0x578, type at 0x574 (2 is the edit box), its window (CLTGUIWindow) at 0x2C with the selection at 0x2C + 0x54, and the edit control at 0x568.
	box_code = code_text(executable, int(box_call.split()[-1], 16) - executable.image_base, 24)
	require("mov al, byte ptr [esi + 0x578]" in box_code and "cmp dword ptr [esi + 0x574], 2" in box_code and "lea ebx, [esi + 0x2c]" in box_code and "mov eax, dword ptr [esi + 0x80]" in box_code and "[esi + 0x568]" in box_code, "CMessageBox layout")

	# CLTGUIWindow::OnUp (slot 22) passes the key to the selected control: its index at 0x54 into the control array at 0x64 and 0x68.
	window_code = code_text(executable, pe.vtable_entries(executable, primary_vtable("CLTGUIWindow"))[22], 12)
	require("mov edx, dword ptr [esi + 0x64]" in window_code and "mov ecx, dword ptr [esi + 0x54]" in window_code and "mov eax, dword ptr [esi + 0x68]" in window_code, "CLTGUIWindow layout")

	# Every control: Enable (slot 40) writes the enabled flag at 0x41, Show (slot 41) the visible flag at 0x42, SetColors (slot 45) the selected, normal and disabled colours at 0x44, 0x48 and 0x4C.
	require("mov byte ptr [ecx + 0x41], al" in code_text(executable, text_table[40], 4), "CLTGUICtrl enabled flag")
	require("mov byte ptr [ecx + 0x42], al" in code_text(executable, text_table[41], 3), "CLTGUICtrl visible flag")
	colours_code = code_text(executable, text_table[45], 6)
	require("mov dword ptr [ecx + 0x44], eax" in colours_code and "mov dword ptr [ecx + 0x48], edx" in colours_code and "mov dword ptr [ecx + 0x4c], eax" in colours_code, "CLTGUICtrl colours")

	# CLTGUIEditCtrl::GetText (slot 56) is "this + 0xB4, then wstring::c_str".
	require("add ecx, 0xb4" in code_text(executable, pe.vtable_entries(executable, primary_vtable("CLTGUIEditCtrl"))[56], 1), "CLTGUIEditCtrl text")

	# CScreenPostload::Build (slot 4) creates its five text controls in the order the header declares them: mission name, level name, briefing, help, continue prompt.
	postload_build = code_text(executable, pe.vtable_entries(executable, primary_vtable("CScreenPostload"))[4], 80).splitlines()
	postload_texts = [0x1C0, 0x2AC, 0x398, 0x484, 0x570]
	created = [line.split("+ ")[1].rstrip("]") for line in postload_build if "lea ecx, [esi + 0x" in line]
	require(created == [f"{offset:#x}" for offset in postload_texts], f"CScreenPostload text controls ({created})")

	# In play. Everything below is read once a frame from CHUDMgr::Update, or when a key arrives in CInterfaceMgr::OnKeyDown.
	def vt(class_name):
		return pe.vtable_entries(executable, primary_vtable(class_name))

	def call_target(line):
		return int(line.split()[-1], 16) - executable.image_base

	def global_read(address):
		return f"dword ptr [{executable.image_base + address:#x}]"

	# CInterfaceMgr::UpdatePlayingState (slot 15) updates the HUD manager at 0x4F90 through its vtable (slot 3), then g_pPaused, then Credits::Instance().Update(): a call to the instance function, then a jump to Credits::Update with what it returned.
	playing_lines = code_text(executable, vt("CInterfaceMgr")[15], 80).splitlines()
	hud_at = [index for index, line in enumerate(playing_lines) if "lea ecx, [esi + 0x4f90]" in line]
	require(len(hud_at) == 1 and "call dword ptr [eax + 0xc]" in playing_lines[hud_at[0] + 1], "the HUD manager at 0x4F90, updated through slot 3")
	credits_at = [index for index, line in enumerate(playing_lines[:-3]) if index > hud_at[0] and line.split()[1] == "call" and "mov ecx, eax" in playing_lines[index + 1] and playing_lines[index + 3].split()[1] == "jmp"]
	require(len(credits_at) == 1, "Credits::Instance().Update()")
	credits_instance_code = code_text(executable, call_target(playing_lines[credits_at[0]]), 14)
	require(f"mov eax, {executable.image_base + CREDITS_INSTANCE:#x}" in credits_instance_code and f"byte ptr [{executable.image_base + CREDITS_GUARD:#x}]" in credits_instance_code, "the Credits instance and its construction flag")
	credits_update_lines = code_text(executable, call_target(playing_lines[credits_at[0] + 3]), 40).splitlines()
	require(any("mov edi, dword ptr [esi + 4]" in line for line in credits_update_lines) and any("mov ecx, dword ptr [esi + 8]" in line for line in credits_update_lines), "Credits' active orders at 4 and 8")
	order_call = [line for line in credits_update_lines if line.split()[1] == "call"][0]
	require(any("mov al, byte ptr [ebx + 0x10]" in line for line in credits_update_lines), "CreditOrder's playing flag at 0x10")
	order_code = code_text(executable, call_target(order_call), 260)
	require("mov eax, dword ptr [esi + 0x24]" in order_code and "mov eax, dword ptr [esi + 0x18]" in order_code and "mov ecx, dword ptr [esi + 0x24]" in order_code, "CreditOrder's lines at 0x18 and their count at 0x24")

	# CHUDMgr::Update (slot 3) walks its items (0x47C to 0x480), updating each through slot 5.
	hud_update = code_text(executable, vt("CHUDMgr")[3], 90)
	require("mov esi, dword ptr [edi + 0x47c]" in hud_update and "cmp esi, dword ptr [edi + 0x480]" in hud_update and "call dword ptr [edx + 0x14]" in hud_update, "CHUDMgr's items")

	# CInterfaceMgr::OnKeyDown offers keys to the user menus (0x5A8: the game menu on Escape, the mission screen on M) and the system menus (0x2100), each through its vtable's HandleKeyDown (slot 3).
	interface_key_long = code_text(executable, vt("CInterfaceMgr")[8], 140)
	user_at = interface_key_long.find("lea ecx, [esi + 0x5a8]")
	system_at = interface_key_long.find("lea ecx, [esi + 0x2100]")
	require(0 < user_at < system_at, "CInterfaceMgr's user and system menu managers")
	require("call dword ptr [edx + 0xc]" in interface_key_long[user_at:system_at] and "call dword ptr [eax + 0xc]" in interface_key_long[system_at:system_at + 120], "the menu managers' HandleKeyDown calls")

	# CMenuMgr::Open (slot 15) positions the current menu (0x8) and sets the open flag (0x30).
	menu_open = code_text(executable, vt("CMenuMgr")[15], 30)
	require("mov ecx, dword ptr [edi + 8]" in menu_open and "mov byte ptr [edi + 0x30], 1" in menu_open, "CMenuMgr layout")

	# g_pPlayerMgr: CBaseScreen::Escape asks it whether the player is in the world, and CHUDMgr::UpdateRenderLevel (slot 15) shows only text while its story mode flag (0x678) is set.
	require(f"mov ecx, {global_read(PLAYER_MANAGER_GLOBAL)}" in escape_code, "g_pPlayerMgr read by CBaseScreen::Escape")
	render_level = code_text(executable, vt("CHUDMgr")[15], 110)
	require(f"mov eax, {global_read(PLAYER_MANAGER_GLOBAL)}" in render_level and "mov cl, byte ptr [eax + 0x678]" in render_level, "the story mode flag")

	# CPlayerMgr::InitTargetMgr (slot 14) makes the CTargetMgr (0xF8 bytes) and keeps it at 0x20. CTargetMgr's getters: the target's text (a wchar_t array at 0x14), its range (0xA4), whether it can be used (0xB0), its activation type (0xD0).
	target_init = code_text(executable, vt("CPlayerMgr")[14], 12)
	require("push 0xf8" in target_init and "mov dword ptr [esi + 0x20], eax" in target_init, "CPlayerMgr's target manager")
	target_table = vt("CTargetMgr")
	require("lea eax, [ecx + 0x14]" in code_text(executable, target_table[5], 1), "CTargetMgr::GetTargetString")
	require("fld dword ptr [ecx + 0xa4]" in code_text(executable, target_table[3], 1), "CTargetMgr::GetTargetRange")
	require("mov al, byte ptr [ecx + 0xb0]" in code_text(executable, target_table[9], 1), "CTargetMgr::CanActivateTarget")
	require("mov cl, byte ptr [ecx + 0xd0]" in code_text(executable, target_table[8], 1), "CTargetMgr::IsActivationType")

	# g_pPlayerStats: CHUDHealth::Update (slot 5) reads health (4) and maximum health (0xC), CHUDArmor::Update armour (8). CHUDHealth reports a raised maximum through g_pGameMsgs (its AddMessage, slot 35).
	health_code = code_text(executable, vt("CHUDHealth")[5], 30)
	require(f"mov eax, {global_read(PLAYER_STATS_GLOBAL)}" in health_code and "mov bl, byte ptr [eax + 4]" in health_code and "mov cl, byte ptr [eax + 0xc]" in health_code, "health in CPlayerStats")
	armour_code = code_text(executable, vt("CHUDArmor")[5], 6)
	require(f"mov eax, {global_read(PLAYER_STATS_GLOBAL)}" in armour_code and "mov bl, byte ptr [eax + 8]" in armour_code, "armour in CPlayerStats")
	require(f"mov ecx, {global_read(GAME_MESSAGES_GLOBAL)}" in health_code and "call dword ptr [edx + 0x8c]" in health_code, "g_pGameMsgs")

	# The game message queue's ClearHistory (slot 29) walks its history (0x1E8 to 0x1EC): one MsgCreate per message, its text a std::wstring at the start.
	history_code = code_text(executable, vt("CHUDGameMsgQueue")[29], 12)
	require("mov ebx, dword ptr [edi + 0x1e8]" in history_code and "mov eax, dword ptr [edi + 0x1ec]" in history_code, "the game message history")

	# HUD items keep their text in a CLTGUIString at 0x14 (CHUDAmmo::Update sets it there). The ammo and pickup prompt items say whether they're drawn at 0x1C0.
	ammo_code = code_text(executable, vt("CHUDAmmo")[5], 120)
	require("lea ecx, [esi + 0x14]" in ammo_code and "mov byte ptr [esi + 0x1c0], cl" in ammo_code, "CHUDAmmo's text and draw flag")
	swap_code = code_text(executable, vt("CHUDSwap")[5], 120)
	require("mov byte ptr [esi + 0x1c0], 0" in swap_code and "mov byte ptr [esi + 0x1c0], 1" in swap_code, "CHUDSwap's draw flag")

	# CLTGUITextureButton::FlushTextureStrings (slot 6) flushes its text at 0xC0 with the same CLTGUIString function the slider uses on its label.
	texture_flush = code_text(executable, vt("CLTGUITextureButton")[6], 2).splitlines()
	require("add ecx, 0xc0" in texture_flush[0] and texture_flush[1].split()[-1] == string_flush_call, "CLTGUITextureButton's text")

	# Opening an in-game menu switches the game to its menu state, where the HUD doesn't update, so the menus are read from their own Render (slot 4, as for every control), called once a frame while one is up. Each Render first checks the control's visible flag (0x42); CBaseMenu's ends by jumping to CLTGUIWindow's.
	menu_classes = sorted(name for name, info in classes.items() if name == "CBaseMenu" or "CBaseMenu" in info["bases"])
	require(len(menu_classes) >= 3, f"only {len(menu_classes)} menu classes")
	for class_name in menu_classes:
		require("byte ptr [" in code_text(executable, vt(class_name)[MENU_SLOT_RENDER], 4) and "+ 0x42]" in code_text(executable, vt(class_name)[MENU_SLOT_RENDER], 4), f"{class_name}::Render")
	window_render = executable.image_base + vt("CLTGUIWindow")[MENU_SLOT_RENDER]
	require(f"jmp {window_render:#x}" in code_text(executable, vt("CBaseMenu")[MENU_SLOT_RENDER], 40), "CBaseMenu::Render ends in CLTGUIWindow::Render")

	# Getting around. Every special effect (CSpecialFX) keeps the engine's ILTClient at 4 and its world object at 0x24: its CreateObject (slot 2) stores the client, then asks it for the object's position (GetObjectPos, ILTClient slot 8, at +0x20) into 0x28. Its Update (slot 5) makes the same call.
	special_create = code_text(executable, vt("CSpecialFX")[2], 16)
	require("mov dword ptr [eax + 4], ecx" in special_create and "mov edx, dword ptr [eax + 0x24]" in special_create and "add eax, 0x28" in special_create and "call dword ptr [esi + 0x20]" in special_create, "CSpecialFX::CreateObject and GetObjectPos")
	special_update = code_text(executable, vt("CSpecialFX")[5], 20)
	require("mov eax, dword ptr [esi + 0x24]" in special_update and "mov ecx, dword ptr [esi + 4]" in special_update and "call dword ptr [edx + 0x20]" in special_update, "CSpecialFX::Update and GetObjectPos")

	# g_pGameClientShell: its constructor stores the shell's vtable, then the shell in the global. Its special effects manager sits at 0x60E8 as one 16-byte list per effect type (the array, its ages, its size, its count): the character list (type 11) is 0x60E8 + 11 * 16. A loop over that list (the one aim assist uses) skips the local player (GetClientObject, the function at ILTClient + 0x84, against the effect's object) and dead characters, and picks enemies by stance (2 is hate), reading each effect's flags: player 0x4D, dead 0x4E, stance 0x84.
	shell_vtable = executable.image_base + primary_vtable("CGameClientShell")
	shell_store = b"\x89\x35" + (executable.image_base + CLIENT_SHELL_GLOBAL).to_bytes(4, "little")
	require(text_bytes.count(shell_store) == 1, "one store of the client shell into g_pGameClientShell")
	shell_store_at = text_bytes.find(shell_store)
	require((b"\xc7\x06" + shell_vtable.to_bytes(4, "little")) in text_bytes[max(0, shell_store_at - 0x800):shell_store_at], "the CGameClientShell constructor sets g_pGameClientShell")
	character_list = SFX_LISTS + SFX_CHARACTER * SFX_LIST_BYTES
	character_loop_pattern = b"\x8b\x0d" + (executable.image_base + CLIENT_SHELL_GLOBAL).to_bytes(4, "little") + b"\x8b\x81" + (character_list + 8).to_bytes(4, "little") + b"\x81\xc1" + character_list.to_bytes(4, "little")
	require(text_bytes.count(character_loop_pattern) >= 1, "a loop over the character list")
	character_loop_rva = text_bytes.find(character_loop_pattern) + text["rva"]
	character_loop = code_text(executable, character_loop_rva, 90)
	require("cmp edx, dword ptr [ecx + 8]" in character_loop and "mov esi, dword ptr [eax + edx*4]" in character_loop, "CSpecialFXList: the array at 0, its size at 8")
	require(f"mov eax, {global_read(LTCLIENT_GLOBAL)}" in character_loop and "call dword ptr [eax + 0x84]" in character_loop and "cmp eax, dword ptr [esi + 0x24]" in character_loop, "g_pLTClient and GetClientObject")
	require("mov al, byte ptr [esi + 0x4d]" in character_loop and "mov al, byte ptr [esi + 0x4e]" in character_loop and "cmp dword ptr [esi + 0x84], 2" in character_loop, "CCharacterFX's player, dead and stance fields")
	require("call dword ptr [edx + 0x20]" in character_loop, "GetObjectPos on each character")

	# CPlayerMgr's destructor deletes its helpers in the order PlayerMgr.cpp lists them and clears each pointer: ..., the weapon manager (0x1C), the camera (0x28), then the view attachments (0x24).
	player_destructor_at = text_bytes.find(b"\xc7\x06" + (executable.image_base + primary_vtable("CPlayerMgr")).to_bytes(4, "little"), text_bytes.find(b"\xc7\x06" + (executable.image_base + primary_vtable("CPlayerMgr")).to_bytes(4, "little")) + 1)
	require(player_destructor_at > 0, "CPlayerMgr's destructor")
	cleared = [line.split("[esi + ")[1].split("]")[0] for line in code_text(executable, player_destructor_at + text["rva"] - 2, 160).splitlines() if "mov dword ptr [esi + 0x" in line and line.endswith("], edi")]
	require(cleared[:7] == ["0xc", "0x10", "0x14", "0x18", "0x1c", "0x28", "0x24"], f"CPlayerMgr's helper pointers ({cleared[:7]})")

	# Center View (in CPlayerMgr::OnCommandOn, slot 10) reads the camera's rotation and writes it back levelled. The getter multiplies the camera's world rotation (0xB8) by its local rotation (0x1C); the setter writes the local rotation's four floats (0x1C to 0x28). Writing it turns the player, as Center View does.
	command_lines = code_text(executable, vt("CPlayerMgr")[10], 3000).splitlines()
	camera_calls = []
	for index, line in enumerate(command_lines):
		if "mov ecx, dword ptr [esi + 0x28]" not in line:
			continue
		following = [later for later in range(index + 1, min(index + 5, len(command_lines))) if command_lines[later].split()[1] == "call"]
		if following:
			camera_calls.append((index, call_target(command_lines[following[0]])))
	getter_found = False
	for index, target in camera_calls:
		getter_code = code_text(executable, target, 8)
		if "lea eax, [ecx + 0x1c]" not in getter_code or "add ecx, 0xb8" not in getter_code:
			continue
		for later_index, later_target in camera_calls:
			if not index < later_index < index + 40:
				continue
			setter_code = code_text(executable, later_target, 40)
			if all(f"mov dword ptr [esi + {offset}]" in setter_code for offset in ("0x1c", "0x20", "0x24", "0x28")) and "fld dword ptr [esi + 0xb8]" in setter_code:
				getter_found = True
		if getter_found:
			break
	require(getter_found, "Center View: CPlayerCamera::GetCameraRotation, then SetCameraRotation")

	# The crosshair's ray (CTargetMgr::CheckForIntersect, called from CTargetMgr::Update) shows IntersectSegment (ILTClient slot 53, at +0xD4) and both structures: the query (0x30 bytes, here at esp + 0x38) holds from at 0, to at 0xC, flags at 0x18 (0xF), the hit filter at 0x20 and its data at 0x2C; the result (here at esp + 0x68) gives the object hit at 0x1C. The query is pushed last, after the result.
	update_lines = code_text(executable, target_table[1], 900).splitlines()
	ray_function = None
	for line in update_lines:
		if line.split()[1] == "call" and line.split()[-1].startswith("0x10"):
			candidate = code_text(executable, call_target(line), 220)
			if "call dword ptr [eax + 0xd4]" in candidate and f"mov ecx, {global_read(LTCLIENT_GLOBAL)}" in candidate:
				ray_function = candidate
				break
	require(ray_function is not None, "CTargetMgr::CheckForIntersect")
	for expected in ("mov dword ptr [esp + 0x38], ecx", "fstp dword ptr [esp + 0x44]", "mov dword ptr [esp + 0x50], 0xf", "mov dword ptr [esp + 0x58], 0x", "mov dword ptr [esp + 0x64], edx", "lea edx, [esp + 0x68]", "lea edx, [esp + 0x3c]", "call dword ptr [eax + 0xd4]", "mov edx, dword ptr [esp + 0x84]"):
		require(expected in ray_function, f"the crosshair's ray: {expected}")
	# The ray starts at the camera's eye: CTargetMgr reads g_pPlayerMgr's camera (0x28), multiplies its world (0xB8) and local (0x1C) rotations, and copies the position at 0x10, 0x14 and 0x18 as the ray's start.
	for expected in ("mov edi, dword ptr [eax + 0x28]", "lea ecx, [edi + 0x1c]", "lea ecx, [edi + 0xb8]", "mov eax, dword ptr [edi + 0x10]", "mov ecx, dword ptr [edi + 0x14]", "mov edx, dword ptr [edi + 0x18]"):
		require(expected in ray_function, f"the crosshair's ray starts at the camera's eye: {expected}")
	ray_lines = ray_function.splitlines()
	call_index = [index for index, line in enumerate(ray_lines) if "call dword ptr [eax + 0xd4]" in line][0]
	require("test al, al" in ray_lines[call_index + 1], "IntersectSegment returns a bool")

	# Pausing, as the game does for its own popups: CGameClientShell::PauseGame (virtual, slot 31) keeps the paused flag at 0x5F8C, shows the HUD's "paused", tells the server (message 0xA0 to pause, 0xA1 to carry on), pauses or resumes the game's sounds and switches the game's key bindings off or on. CMessageBox::Close (called from its HandleKeyDown with a 0 for Escape) unpauses through that slot with two zeros, unless the game was paused before it (the box's flag at 0x579).
	pause_code = code_text(executable, vt("CGameClientShell")[31], 70)
	require("mov byte ptr [esi + 0x5f8c], bl" in pause_code and "add eax, 0xa1" in pause_code, "CGameClientShell::PauseGame")

	# Inside PauseGame: IsMultiplayerGameClient (a plain function, no arguments) decides whether the server hears of the pause; in multiplayer it doesn't, so the help stays shut there. It asks the engine (g_pLTClient, slot 120) and says no if there's no engine yet.
	pause_lines = pause_code.splitlines()
	multiplayer_calls = [line for index, line in enumerate(pause_lines[:-2]) if line.split()[1] == "call" and line.split()[-1].startswith("0x10") and "test al, al" in pause_lines[index + 1]]
	require(len(multiplayer_calls) >= 1, "PauseGame asks IsMultiplayerGameClient")
	multiplayer_function = call_target(multiplayer_calls[0])
	require(multiplayer_function == MULTIPLAYER_CHECK, f"IsMultiplayerGameClient at {multiplayer_function:#x}")
	# Whether the game carries the player along (a "player lure": the car that drives the player into the first level's alley, where the walking keys do nothing although story mode is over and the player's input is on). The player manager's move manager (0x14) has a vehicle manager (0x3D8), and its physics model (0x18) is 1 (PPM_LURE in the SDK's SharedMovement.h) for a ride and 0 (PPM_NORMAL) on foot. CTargetMgr's update shows the way there from g_pPlayerMgr (it asks the vehicle manager whether a crosshair may show). CMoveMgr's update compares the model with 1 and then forgets the last height on the ground (-10000000.0), so that the end of a ride isn't a fall, and right after it asks the vehicle manager's own IsVehiclePhysics, which is "the model less one is nothing".
	vehicle_at = [index for index, line in enumerate(update_lines[:-2]) if f"mov eax, dword ptr [eax + {PLAYER_MOVE_MANAGER:#x}]" in line and f"mov ecx, dword ptr [eax + {MOVE_VEHICLE_MANAGER:#x}]" in update_lines[index + 1] and update_lines[index + 2].split()[1] == "call"]
	require(len(vehicle_at) == 1 and any(f"mov eax, {global_read(PLAYER_MANAGER_GLOBAL)}" in line for line in update_lines[max(0, vehicle_at[0] - 3):vehicle_at[0]]), "CTargetMgr's update reaches the vehicle manager through the player manager's move manager")
	lure_compare = b"\x8b\x96" + struct.pack("<I", MOVE_VEHICLE_MANAGER) + b"\x83\x7a" + bytes([VEHICLE_PHYSICS_MODEL, PHYSICS_MODEL_LURE]) + b"\x75\x07\xc7\x46\x74" + struct.pack("<f", -10000000.0)
	require(text_bytes.count(lure_compare) == 1, "CMoveMgr's update compares the vehicle manager's physics model with PPM_LURE")
	after_lure = code_text(executable, text["rva"] + text_bytes.find(lure_compare), 8).splitlines()
	vehicle_calls = [index for index, line in enumerate(after_lure[:-1]) if f"mov ecx, dword ptr [esi + {MOVE_VEHICLE_MANAGER:#x}]" in line and after_lure[index + 1].split()[1] == "call"]
	require(len(vehicle_calls) >= 1, "CMoveMgr's update asks the vehicle manager whether the player rides")
	is_vehicle = code_text(executable, call_target(after_lure[vehicle_calls[0] + 1]), 3)
	require(f"mov eax, dword ptr [ecx + {VEHICLE_PHYSICS_MODEL:#x}]" in is_vehicle and "dec eax" in is_vehicle, "CVehicleMgr::IsVehiclePhysics")

	# Whether the level is playing an animation on the player's own body (its ANIMATE message to the player: "getout" as the car stops in the first level, "FastRope_Sit" in the helicopter). The body moves as the animation says and the walking keys do nothing, though no other sign says so. CPlayerBodyMgr keeps that as m_bPlayingSpecial (0x59C); the manager is a function-local static, so it has a construction flag, like Credits. One place asks for it in a row with the ladder manager's ladder and the special move manager's move (CMoveMgr.cpp: "!CPlayerBodyMgr::Instance().IsPlayingSpecial() && !LadderMgr::Instance().IsClimbing() && !SpecialMoveMgr::Instance().IsActive()"): three calls of instance functions, the first followed by a byte compared at the flag, the other two by a pointer compared at 0.
	special_compare = b"\x38\x98" + struct.pack("<I", BODY_PLAYING_SPECIAL) + b"\x75"
	special_sites = []
	at = text_bytes.find(special_compare)
	while at >= 0:
		rows = code_text(executable, text["rva"] + at - 5, 8).splitlines()
		operations = [row.split()[1] for row in rows]
		if operations[:8] == ["call", "cmp", "jne", "call", "cmp", "jne", "call", "cmp"] and "cmp dword ptr [eax], ebx" in rows[4] and "cmp dword ptr [eax], ebx" in rows[7]:
			special_sites.append(rows)
		at = text_bytes.find(special_compare, at + 1)
	require(len(special_sites) == 1, "the one place that asks the body manager, the ladder manager and the special move manager in a row")
	body_instance_code = code_text(executable, call_target(special_sites[0][0]), 14)
	require(f"mov eax, {executable.image_base + BODY_MANAGER_INSTANCE:#x}" in body_instance_code and f"byte ptr [{executable.image_base + BODY_MANAGER_GUARD:#x}]" in body_instance_code, "the player body manager's instance and its construction flag")

	multiplayer_code = code_text(executable, multiplayer_function, 8)
	require(f"mov ecx, {global_read(LTCLIENT_GLOBAL)}" in multiplayer_code and "xor al, al" in multiplayer_code and "jmp dword ptr [eax + 0x1e0]" in multiplayer_code, "IsMultiplayerGameClient")

	# Also inside PauseGame: the game's input goes back on only if the player manager says the player may move (IsPlayerMovementAllowed, inlined: m_bAllowPlayerMovement at 0x88 in the player manager the shell's slot 33 returns). A cinematic camera, the server or a stun clears that flag to take the controls away; the mod says when that starts and ends (scenes.c).
	movement = [index for index, line in enumerate(pause_lines[:-2]) if "call dword ptr [eax + 0x84]" in line and f"mov cl, byte ptr [eax + {PLAYER_MAY_MOVE:#x}]" in pause_lines[index + 1] and "test cl, cl" in pause_lines[index + 2]]
	require(len(movement) == 1, "PauseGame asks whether the player may move")

	# Also inside PauseGame: SetInputState, inlined, writes the bind manager's m_bInputEnabled (0x4C) in the instance CBindMgr::GetSingleton returns, a function-local static whose constructor sets that flag and m_bCallbacksEnabled beside it to 1. The help keeps it off while it has the game paused, in case the game's own player update switches it back on before the server's pause arrives.
	store = [index for index, line in enumerate(pause_lines) if "mov byte ptr [eax + 0x4c], cl" in line]
	require(len(store) == 1, "PauseGame switches the key bindings")
	singleton_calls = [line for line in pause_lines[:store[0]] if line.split()[1] == "call" and line.split()[-1].startswith("0x10")]
	singleton_code = code_text(executable, call_target(singleton_calls[-1]), 40)
	instance = executable.image_base + BIND_MANAGER_INSTANCE
	require(f"mov eax, {instance:#x}" in singleton_code and f"mov byte ptr [{instance + BIND_INPUT_ENABLED:#x}], cl" in singleton_code and f"mov byte ptr [{instance + BIND_INPUT_ENABLED + 1:#x}], cl" in singleton_code, "CBindMgr::GetSingleton and m_bInputEnabled")
	close_targets = []
	box_lines = box_code.splitlines()
	full_box = code_text(executable, int(box_call.split()[-1], 16) - executable.image_base, 140).splitlines()
	for index, line in enumerate(full_box[:-2]):
		if line.split()[1:] == ["push", "0"] and "mov ecx, esi" in full_box[index + 1] and full_box[index + 2].split()[1] == "call":
			close_targets.append(call_target(full_box[index + 2]))
	require(len(close_targets) >= 1, "CMessageBox::Close")
	close_code = code_text(executable, close_targets[0], 40)
	require("mov byte ptr [esi + 0x578], 0" in close_code and "mov al, byte ptr [esi + 0x579]" in close_code and f"mov ecx, {global_read(CLIENT_SHELL_GLOBAL)}" in close_code and "call dword ptr [edx + 0x7c]" in close_code, "CMessageBox::Close unpauses through PauseGame")

	# CGameClientShell::OnKeyUp (slot 12, one argument): F5's quick save and F9's quick load act on the key's release here, before the interface manager hears of it. It returns at once for F8, checks F9 against the interface manager's game state (playing, screen, menu) and its popup at 0x3194, then F5. The help hooks it so those keys can't act under it.
	key_up_code = code_text(executable, vt("CGameClientShell")[12], 300)
	require("cmp edi, 0x77" in key_up_code and "cmp edi, 0x78" in key_up_code and "cmp edi, 0x74" in key_up_code and f"mov eax, {global_read(INTERFACE_MANAGER_GLOBAL)}" in key_up_code and "lea ecx, [eax + 0x3194]" in key_up_code and "ret 4" in key_up_code, "CGameClientShell::OnKeyUp")

	# What the game counts as usable: CTargetMgr's update asks g_pCommonLT (slot 3, GetObjectFlags, thiscall: object, OFT_User 2, a uint32 out) for the target's user flags and tests USRFLG_CAN_ACTIVATE (0x100, as test ah, 1); without it the target is dropped unless its activation type (0xD0) is a surface sound. Then, for a target in reach, CActivateObjectHandler::FindActivateObject (a plain function, the object as its argument) finds the object's handler, and the target's can-activate (0xB0) is the handler's disabled flag (handler + 5) inverted. Locked doors and switches are disabled (ActiveWorldModel::SetLocked).
	flags_index = [index for index, line in enumerate(update_lines[:-8]) if f"mov ecx, {global_read(COMMON_LT_GLOBAL)}" in line and any(candidate.split()[1:] == ["push", "2"] for candidate in update_lines[index:index + 5])]
	require(len(flags_index) >= 1, "CTargetMgr's update reads the target's user flags through g_pCommonLT")
	flags_windows = ["\n".join(update_lines[index:index + 16]) for index in flags_index]
	require(any("call dword ptr [eax + 0xc]" in window and "test ah, 1" in window and "cmp byte ptr [esi + 0xd0], bl" in window for window in flags_windows), "GetObjectFlags (slot 3) and USRFLG_CAN_ACTIVATE")
	disabled_index = [index for index, line in enumerate(update_lines) if "mov byte ptr [esi + 0xb0], al" in line and index >= 4 and "sete al" in update_lines[index - 1] and "mov al, byte ptr [edi + 5]" in update_lines[index - 3]]
	require(len(disabled_index) == 1, "CTargetMgr: can activate is the handler's disabled flag (+5), inverted")
	find_call = [line for line in update_lines[disabled_index[0] - 10:disabled_index[0] - 3] if line.split()[1] == "call"]
	require(len(find_call) == 1, "CActivateObjectHandler::FindActivateObject")

	# The handler inside each CActivateObjectFX: Init (slot 4) checks the server object (0x24), initialises the handler at 0x44 with it, then reads the type id from the effect's message into 0x48 (handler + 4), with the disabled flag after it (0x49, handler + 5, as above).
	activate_init = code_text(executable, vt("CActivateObjectFX")[4], 40)
	require("mov eax, dword ptr [edi + 0x24]" in activate_init and "lea ecx, [edi + 0x44]" in activate_init and "mov byte ptr [edi + 0x48], al" in activate_init, "CActivateObjectFX::Init and its handler at 0x44")

	# The current level: CGameClientShell::HandleMsgSwitchingWorldState prints g_pMissionMgr->GetCurrentWorldName(), m_sCurrentWorldName at 0xC (a std::string from msvcp71: allocator, then a 16-byte buffer or pointer at +4, length at +0x14, capacity at +0x18). Found from the "StartList %s" format it prints with.
	start_list = executable.data.find(b"StartList %s\x00")
	require(start_list > 0, "the StartList format string")
	start_list_push = executable.data.find(b"\x68" + struct.pack("<I", executable.image_base + start_list))
	require(start_list_push > 0, "the code that prints StartList")
	start_list_code = code_text(executable, start_list_push - 0x2C, 14)
	require(f"mov ecx, {global_read(MISSION_MANAGER_GLOBAL)}" in start_list_code and "add ecx, 0xc" in start_list_code, "g_pMissionMgr and its current world name at 0xC")

	# A pickup's name as the game shows it: CHUDSwap's update finds the pickup effect (FindSpecialFX with type 10) and asks CPickupItemFX::GetName (thiscall: a wchar_t buffer and its length, 0x40 there) for the name the pickup prompt shows. GetName reads the record at 0x50 and the type at 0x4C (1 a weapon, its short name; 4 gear, its name; anything else gives no name) and takes two arguments.
	swap_lines = code_text(executable, vt("CHUDSwap")[5], 60).splitlines()
	find_index = [index for index, line in enumerate(swap_lines) if line.split()[1:] == ["push", "0xa"]]
	require(len(find_index) >= 1, "CHUDSwap's update finds the pickup effect")
	name_calls = [index for index in range(find_index[0], min(find_index[0] + 30, len(swap_lines) - 3)) if swap_lines[index].split()[1:] == ["push", "0x40"] and "mov ecx, edi" in swap_lines[index + 3] and swap_lines[index + 4].split()[1] == "call"]
	require(len(name_calls) == 1, "CHUDSwap asks the pickup for its name")
	require(call_target(swap_lines[name_calls[0] + 4]) == PICKUP_GET_NAME, "CPickupItemFX::GetName")
	name_code = code_text(executable, PICKUP_GET_NAME, 40)
	require("mov eax, dword ptr [ecx + 0x50]" in name_code and "mov ecx, dword ptr [ecx + 0x4c]" in name_code and "cmp ecx, 1" in name_code and "cmp ecx, 4" in name_code and "ret 8" in name_code, "CPickupItemFX::GetName's record and type")

	# The target manager's GetTargetObject (slot 2) returns its target's object at 0x10.
	require("mov eax, dword ptr [ecx + 0x10]" in code_text(executable, target_table[2], 1), "CTargetMgr::GetTargetObject")

	# The game's own sound calls, which every mod cue goes through. CClientSoundMgr::PlaySound (slot 2) asks g_pLTClient for the engine's sound manager (ILTClient slot 18, +0x48) and calls its PlaySound (slot 1, +4) with the PlaySoundInfo and a handle out. Before that it skips a 3D sound (flag 2) that isn't looping (flag 4) and lies beyond its outer radius (0x118) from the listener (the sound's position at 0x128); after it, it returns the handle the engine wrote at 0x110.
	sound_play = code_text(executable, vt("CClientSoundMgr")[2], 120)
	for expected in ("test al, 2", "test al, 4", "fld dword ptr [esi + 0x128]", "fcomp dword ptr [esi + 0x118]", f"mov ecx, {global_read(LTCLIENT_GLOBAL)}", "call dword ptr [edx + 0x48]", "call dword ptr [edx + 4]", "mov eax, dword ptr [esi + 0x110]"):
		require(expected in sound_play, f"CClientSoundMgr::PlaySound: {expected}")

	# The rest of PlaySoundInfo, as CGameSoundMgr::PlaySoundFromPos fills one on its stack (the info at esp + 0x10; the function is found from the warning it prints for a bad file name): priority 0x114, outer and inner radius 0x118 and 0x11C, volume 0x120 (with CTRL_VOL, 0x40, added below 100), pitch 0x124, position 0x128, volume class 0x138, mix channel 0x13A (16 bits), doppler 0x148, and the 3D and reverb flags (0x102). It plays it through its own PlaySound (slot 2, +8).
	warning = executable.data.find(b"CGameSoundMgr::PlaySoundFromPos() - invalid filename '%s'\x00")
	require(warning > 0, "PlaySoundFromPos's warning")
	warning_push = executable.data.find(b"\x68" + struct.pack("<I", executable.image_base + warning))
	require(warning_push > 0, "the code that prints PlaySoundFromPos's warning")
	from_position = code_text(executable, warning_push, 90)
	for expected in ("mov byte ptr [esp + 0x124]", "mov dword ptr [esp + 0x128]", "mov dword ptr [esp + 0x12c]", "mov byte ptr [esp + 0x130]", "cmp cl, 0x64", "or eax, 0x40", "mov dword ptr [esp + 0x134]", "mov dword ptr [esp + 0x138]", "mov dword ptr [esp + 0x13c]", "mov dword ptr [esp + 0x140]", "mov byte ptr [esp + 0x148]", "mov word ptr [esp + 0x14a]", "mov dword ptr [esp + 0x158]", "or eax, 0x102", "call dword ptr [edx + 8]"):
		require(expected in from_position, f"CGameSoundMgr::PlaySoundFromPos fills PlaySoundInfo: {expected}")

	# KillSound (slot 4, +0x10: the handle) and SetSoundVolume (slot 6, +0x18: the handle, a volume from 0 to 100 and a fade time), as the game calls them straight after fetching the sound manager from g_pLTClient. A constant volume of 0 in the middle shows it's the setter, not GetSoundVolume beside it, whose middle argument is a reference.
	def sound_manager_calls(slot_offset):
		found = []
		load = b"\x8b\x0d" + (executable.image_base + LTCLIENT_GLOBAL).to_bytes(4, "little")
		at = text_bytes.find(load)
		while at >= 0:
			window = pe.disassemble(executable, text["rva"] + at, 14)
			calls = [index for index, line in enumerate(window) if line.split()[1] == "call"]
			if len(calls) >= 2 and window[calls[0]].endswith("+ 0x48]") and window[calls[1]].endswith(f"+ {slot_offset}]" if slot_offset < 10 else f"+ {slot_offset:#x}]"):
				found.append([line.split(None, 1)[1] for line in window[calls[0] + 1:calls[1]] if line.split()[1] == "push"])
			at = text_bytes.find(load, at + 1)
		return found
	kills = sound_manager_calls(0x10)
	require(len([pushes for pushes in kills if len(pushes) == 1]) >= 10, f"KillSound calls ({len(kills)})")
	volumes = sound_manager_calls(0x18)
	require(len([pushes for pushes in volumes if len(pushes) == 3 and pushes[1] == "push 0"]) >= 3, f"SetSoundVolume calls ({volumes})")

	# GetMainWorldModel (ILTClient slot 5, +0x14: no arguments, the level's own geometry as an object), which a ray's hit object is compared with to tell a wall from a door or a board. iltcsbase.h declares it fifth after the destructor, and the game calls it straight after loading g_pLTClient, keeping the handle it returns.
	main_world_call = b"\x8b\x0d" + (executable.image_base + LTCLIENT_GLOBAL).to_bytes(4, "little") + b"\x8b\x11\xff\x52\x14\x89\x84\x24"
	require(text_bytes.find(main_world_call) >= 0, "a call of GetMainWorldModel that keeps its result")

	# The game's console variables, as its own VarTrack::Init makes one (here the player manager's CamRecoilKick, default -1): GetConsoleVariable (ILTClient slot 67, +0x10C: the name), and if there's none yet, SetConsoleVariableFloat (slot 70, +0x118: the name and a float). GetConsoleVariableFloat (slot 69, +0x114: the variable) is how CPlayerMgr::StartWeaponRecoil reads them on every shot; that function is found from the name of the effect it starts, "WeaponRecoil", and it adds each kick to the running recoil value at CPlayerMgr + 0x84 (an fadd and an fstp on the same member). recoil.c makes the view's kick small through CamRecoilScale and CamRecoilFactor.
	def string_address(name):
		at = executable.data.find(b"\x00" + name.encode("latin-1") + b"\x00")
		require(at > 0, f"the string {name}")
		return (executable.image_base + at + 1).to_bytes(4, "little")
	kick_name = string_address("CamRecoilKick")
	require(text_bytes.count(b"\x68" + kick_name + b"\x8b\xf1\xff\x90\x0c\x01\x00\x00") == 1, "VarTrack::Init asks for CamRecoilKick through GetConsoleVariable")
	require(text_bytes.count(b"\x68\x00\x00\x80\xbf\x68" + kick_name + b"\x8b\xce\xff\x92\x18\x01\x00\x00") == 1, "VarTrack::Init sets CamRecoilKick to -1 through SetConsoleVariableFloat")
	for name in ("CamRecoilScale", "CamRecoilFactor"):
		require(text_bytes.count(b"\x68" + string_address(name)) >= 3, f"VarTrack::Init makes {name}")
	recoil_effect = text_bytes.find(b"\x68" + string_address("WeaponRecoil"))
	require(recoil_effect > 0x260, "the code that starts the WeaponRecoil effect")
	recoil_code = text_bytes[recoil_effect - 0x260:recoil_effect]
	require(recoil_code.count(b"\xd8\x85\x84\x00\x00\x00\xd9\x9d\x84\x00\x00\x00") == 1, "StartWeaponRecoil adds the kick to the recoil value at CPlayerMgr + 0x84")
	require(recoil_code.count(b"\xff\x90\x14\x01\x00\x00") + recoil_code.count(b"\xff\x92\x14\x01\x00\x00") >= 3, "StartWeaponRecoil reads its console variables through GetConsoleVariableFloat")

	# GetSoundDuration (slot 2, +8: the handle and a float written back, which the game first sets to -1). The mod asks it once at the first menu, to prove the engine really loaded one of the mod's files.
	durations = sound_manager_calls(0x8)
	require(len([pushes for pushes in durations if len(pushes) == 2]) >= 1, f"GetSoundDuration calls ({durations})")

	# SetSoundPosition (slot 28, +0x70: the handle, the new position and a teleport flag), as CProjectileFX::Update (slot 5) moves its flying sound (its handle at 0x48) with false.
	projectile = code_text(executable, vt("CProjectileFX")[5], 160)
	require("call dword ptr [edx + 0x48]" in projectile and "push 0" in projectile and "mov ecx, dword ptr [esi + 0x48]" in projectile and "call dword ptr [edx + 0x70]" in projectile, "SetSoundPosition in CProjectileFX::Update")

	# The Accessibility page in the game's Options (docs/options.md). The screen manager's Init (slot 1) reserves its screen list (at 0x64: first 0x68, last 0x6C, end 0x70) for all 39 screen ids and adds ids 1 to 38; GetScreenFromID (slot 27) walks that list comparing each screen's id (0x10). Its Term deletes every screen in the list and keeps the shared Back button at 0x74.
	manager_table = vt("CScreenMgr")
	manager_init = code_text(executable, manager_table[1], 30)
	require("push 0x27" in manager_init and "lea ecx, [esi + 0x64]" in manager_init and "cmp edi, 0x27" in manager_init, "CScreenMgr::Init reserves room for 39 screens")
	get_screen = code_text(executable, manager_table[MANAGER_SLOT_GET_SCREEN], 16)
	require("mov edx, dword ptr [ecx + 0x68]" in get_screen and "mov ecx, dword ptr [ecx + 0x6c]" in get_screen and "cmp dword ptr [edi + 0x10], esi" in get_screen, "CScreenMgr::GetScreenFromID")
	require("lea ecx, [esi + 0x74]" in code_text(executable, manager_table[2], 40), "CScreenMgr's Back button at 0x74")
	require(executable.c_string_at_rva(0x1A0DF0 + ACCESSIBILITY_SCREEN * 32) == "GenericScreen", "screen id 39 is the generic one")

	# The screen manager makes CScreenOptions with the game's operator new (0x1C0 bytes: CBaseScreen's size, since Options adds no members of its own), whose constructor runs CBaseScreen's, which stores CBaseScreen's vtable and sets the selection (0x124) and next position (0x114).
	require("push 0x1c0" in code_text(executable, 0xDE350, 2) and f"call {executable.image_base + GAME_OPERATOR_NEW:#x}" in code_text(executable, 0xDE350, 6), "CScreenOptions made with operator new(0x1C0)")
	require(f"call {executable.image_base + SCREEN_CONSTRUCTOR:#x}" in code_text(executable, 0xE1080, 3), "CScreenOptions' constructor calls CBaseScreen's")
	screen_constructor = code_text(executable, SCREEN_CONSTRUCTOR, 70)
	require(f"mov dword ptr [esi], {executable.image_base + primary_vtable('CBaseScreen'):#x}" in screen_constructor and "mov word ptr [esi + 0x124], ax" in screen_constructor and "mov dword ptr [esi + 0x114], ebx" in screen_constructor, "CBaseScreen's constructor")

	# CBaseScreen's Init (slot 2) keeps the id at 0x10 and the screen manager (g_pInterfaceMgr + 0x5418) at 0xC; Build (slot 4) sets the built flag (+5); UpdateData (slot 26) runs each control's UpdateData (slot 42). Its OnCommand sends CMD_CONTINUE to SetCurrentScreen (manager slot 17) with the continue screen at 0x14.
	screen_init = code_text(executable, base_table[SCREEN_SLOT_INIT], 80)
	require("mov dword ptr [ebp + 0x10], esi" in screen_init and "add eax, 0x5418" in screen_init and "mov dword ptr [ebp + 0xc], eax" in screen_init, "CBaseScreen::Init")
	require("mov byte ptr [esi + 5], 1" in code_text(executable, base_table[SCREEN_SLOT_BUILD], 10), "CBaseScreen::Build")
	require("call dword ptr [edx + 0xa8]" in code_text(executable, base_table[SCREEN_SLOT_UPDATE_DATA], 40), "CBaseScreen::UpdateData")
	base_command = code_text(executable, base_table[1], 20)
	require("mov eax, dword ptr [esi + 0x14]" in base_command and "call dword ptr [edx + 0x44]" in base_command, "CMD_CONTINUE opens the continue screen")
	base_command_lines = [line.split(None, 1)[1] for line in base_command.splitlines()]
	continue_at = base_command_lines.index("mov eax, dword ptr [esi + 0x14]")
	require(base_command_lines[continue_at - 4:continue_at] == ["dec eax", base_command_lines[continue_at - 3], "dec eax", base_command_lines[continue_at - 1]] and base_command_lines[continue_at - 1].startswith("jne"), "CMD_CONTINUE is command 2 (the second dec)")

	# CScreenOptions::Build makes its six items with CreateTextItem (by string id, 0x7B40, which looks the string up and calls the wide one) and AddControl, then CBaseScreen::Build and UseBack(1, 1, 0); its OnCommand hands anything it doesn't know to CBaseScreen's.
	options_table = vt("CScreenOptions")
	options_build = code_text(executable, options_table[4], 240)
	require(options_build.count("call 0x10007b40") == 6 and options_build.count(f"call {executable.image_base + SCREEN_ADD_CONTROL:#x}") == 6 and f"call {executable.image_base + base_table[SCREEN_SLOT_BUILD]:#x}" in options_build, "CScreenOptions::Build")
	options_lines = options_build.splitlines()
	use_back_calls = [index for index, line in enumerate(options_lines) if line.endswith(f"call {executable.image_base + SCREEN_USE_BACK:#x}")]
	require(len(use_back_calls) == 1 and [line.split(None, 1)[1] for line in options_lines[use_back_calls[0] - 4:use_back_calls[0] - 1]] == ["push ebp", "push 1", "push 1"], "CScreenOptions::Build ends with UseBack(1, 1, 0)")
	require("call 0x10006b90" in code_text(executable, 0x7B40, 40), "CreateTextItem by id calls the wide one")
	require("jmp 0x100069b0" in code_text(executable, options_table[1], 60), "CScreenOptions::OnCommand falls back to CBaseScreen's")

	# The Create calls (wide strings): each makes its control with the game's operator new and cleans its own arguments off the stack, which pins each create struct's size: the text, the create struct, bFixed, a font and a height (4 + struct + 12 bytes). CreateTitle (wide) takes one argument.
	for function, size, struct_bytes, name in ((SCREEN_CREATE_TEXT, 0xEC, 0x34, "CreateTextItem"), (SCREEN_CREATE_CYCLE, 0x13C, 0x3C, "CreateCycle"), (SCREEN_CREATE_SLIDER, 0x368, 0x64, "CreateSlider")):
		create = code_text(executable, function, 160)
		require(f"push {size:#x}" in create and f"call {executable.image_base + GAME_OPERATOR_NEW:#x}" in create and f"ret {4 + struct_bytes + 12:#x}" in create, f"{name}: new({size:#x}), a {struct_bytes:#x}-byte create struct")
	require("ret 4" in code_text(executable, SCREEN_CREATE_TITLE, 200) and f"call {executable.image_base + SCREEN_CREATE_TITLE:#x}" in code_text(executable, 0x6500, 30), "CreateTitle (wide), one argument")

	# The create structs' fields the page fills, as the controls' own Create functions read them: a cycle's label width (0x34) and value (0x38, a byte); a slider's bar offset (0x3C), minimum (0x44), maximum (0x48), step (0x4C) and value (0x50, an int).
	cycle_create = code_text(executable, 0x163710, 70)
	require("mov edx, dword ptr [ebp + 0x34]" in cycle_create and "mov dword ptr [ebx + 0x11c], edx" in cycle_create and "mov eax, dword ptr [ebp + 0x38]" in cycle_create and "mov dword ptr [ebx + 0x124], eax" in cycle_create and "add ebp, 0x14" in cycle_create, "CLTGUICycleCtrl::Create's struct")
	slider_create = code_text(executable, 0x1650F0, 120)
	for field, member in (("0x50", "0x174"), ("0x44", "0x178"), ("0x48", "0x17c"), ("0x4c", "0x184")):
		require(f"dword ptr [ebp + {field}]" in slider_create and f"[ebx + {member}]" in slider_create, f"CLTGUISlider::Create: create +{field} into the slider at +{member}")
	require("dword ptr [ebp + 0x3c]" in slider_create and "dword ptr [ebx + 0x318], edx" in slider_create, "CLTGUISlider::Create: the bar offset")
	require("call 0x101650f0" in code_text(executable, 0x75D0, 200), "CreateSlider runs CLTGUISlider::Create")

	# AddControl (0xA2D0) appends to the control list (0xD4) and moves the next position (0x114, 0x118) to the control's place (slot 15) plus its height (slot 12) and the item spacing (0xE4). A control's place and size: slot 15 reads its left and top (0x18, 0x1C), slots 11 and 12 its width (0x20 - 0x18) and height (0x24 - 0x1C). RemoveControl (0x8760) takes two arguments; UseBack (0xA380) adds the manager's Back button (0x74).
	add_control = code_text(executable, SCREEN_ADD_CONTROL, 60)
	require("lea edi, [esi + 0xd4]" in add_control and "call dword ptr [edx + 0x3c]" in add_control and "mov dword ptr [esi + 0x114], ecx" in add_control and "call dword ptr [eax + 0x30]" in add_control and "mov edx, dword ptr [esi + 0xe4]" in add_control and "ret 4" in add_control, "CBaseScreen::AddControl")
	text_control_table = vt("CLTGUITextCtrl")
	require("mov edx, dword ptr [ecx + 0x18]" in code_text(executable, text_control_table[15], 4) and "mov ecx, dword ptr [ecx + 0x1c]" in code_text(executable, text_control_table[15], 4), "a control's place at 0x18 and 0x1C")
	require("mov eax, dword ptr [ecx + 0x20]" in code_text(executable, text_control_table[11], 2) and "sub eax, dword ptr [ecx + 0x18]" in code_text(executable, text_control_table[11], 2), "a control's width")
	require("mov eax, dword ptr [ecx + 0x24]" in code_text(executable, text_control_table[12], 2) and "sub eax, dword ptr [ecx + 0x1c]" in code_text(executable, text_control_table[12], 2), "a control's height")
	require("ret 8" in code_text(executable, SCREEN_REMOVE_CONTROL, 60), "CBaseScreen::RemoveControl, two arguments")
	require("lea ebp, [eax + 0x74]" in code_text(executable, SCREEN_USE_BACK, 30), "UseBack adds the manager's Back button")

	# CLTGUICycleCtrl::AddString is its slot 55 (+0xDC): the Game page adds each difficulty's name to its cycle (kept at 0x1DC) through it, straight after looking the name up.
	difficulty = executable.data.find(b"IDS_NEW_EASY\x00")
	require(difficulty > 0, "the IDS_NEW_EASY string")
	difficulty_push = executable.data.find(b"\x68" + struct.pack("<I", executable.image_base + difficulty))
	require(difficulty_push > 0 and "mov ecx, dword ptr [ebp + 0x1dc]" in code_text(executable, difficulty_push, 12) and f"call dword ptr [edx + {CYCLE_SLOT_ADD_STRING * 4:#x}]" in code_text(executable, difficulty_push, 12), "CLTGUICycleCtrl::AddString")

	# The command list (docs/controls.md): InitCommands reserves 50 rows on g_CommandArray and push_backs every row through one function; its only caller is the call at 0xCB8EB in CProfileMgr::Init (E8 A0 C7 FF FF), which runs before the profile loads (CUserProfile::Init, 0xCB260). push_back keeps first at +4, last at +8 and end at +0xC with 0x54-byte rows; a row's copy writes CommandData's vtable (RTTI) at 0, the string id at 4, the id at 8, the 64-byte action at 0xC, the type at 0x4C and the axis flag at 0x50.
	init_commands = code_text(executable, INIT_COMMANDS, 8)
	require("push 0x32" in init_commands and f"mov ecx, {executable.image_base + COMMAND_ARRAY:#x}" in init_commands, "InitCommands reserves g_CommandArray")
	init_call = executable.data[executable.rva_to_offset(INIT_COMMANDS_CALL):executable.rva_to_offset(INIT_COMMANDS_CALL) + 5]
	require(init_call == bytes([0xE8, 0xA0, 0xC7, 0xFF, 0xFF]), "the call to InitCommands at 0xCB8EB (the plugin checks these five bytes before it changes them)")
	require(INIT_COMMANDS_CALL + 5 + int.from_bytes(init_call[1:], "little", signed=True) == INIT_COMMANDS, "the call at 0xCB8EB goes to InitCommands")
	callers = [text["rva"] + index for index in range(len(text_bytes) - 5) if text_bytes[index] == 0xE8 and text["rva"] + index + 5 + int.from_bytes(text_bytes[index + 1:index + 5], "little", signed=True) == INIT_COMMANDS]
	require(callers == [INIT_COMMANDS_CALL], f"InitCommands has one caller ({[hex(caller) for caller in callers]})")
	profile_init = code_text(executable, 0xCB870, 100)
	require(f"mov dword ptr [{executable.image_base + CURRENT_PROFILE_GLOBAL:#x}], ebx" in profile_init and f"call {executable.image_base + INIT_COMMANDS:#x}" in profile_init and "call 0x100cb260" in profile_init, "CProfileMgr::Init: the profile global, InitCommands, then the profile loads")
	push_back = code_text(executable, COMMAND_PUSH_BACK, 40)
	require("mov edi, dword ptr [esi + 4]" in push_back and "mov ecx, dword ptr [esi + 8]" in push_back and "mov edx, dword ptr [esi + 0xc]" in push_back and "add edi, 0x54" in push_back and "mov dword ptr [esi + 8], edi" in push_back, "g_CommandArray's push_back")
	require(f"call {executable.image_base + COMMAND_PUSH_BACK:#x}" in code_text(executable, INIT_COMMANDS, 60), "InitCommands uses that push_back")
	command_copy = code_text(executable, 0xC4010, 20)
	require(f"mov dword ptr [eax], {executable.image_base + COMMAND_DATA_VTABLE:#x}" in command_copy and "mov dword ptr [eax + 4], ecx" in command_copy and "mov dword ptr [eax + 8], ecx" in command_copy and "mov ecx, 0x10" in command_copy and "mov dword ptr [eax + 0x4c], ecx" in command_copy and "mov byte ptr [eax + 0x50], dl" in command_copy, "CommandData's copy")
	require(any(table["rva"] == COMMAND_DATA_VTABLE for table in classes["CommandData"]["vtables"]), "CommandData's vtable")

	# Names: LoadString asks g_pLTIStringEdit's GetString (slot 7, +0x1C) with g_pLTDBStringEdit, as the Controls screen does inline for each row.
	load_string = code_text(executable, LOAD_STRING, 22)
	require("call dword ptr [esi + 0x1c]" in load_string and f"dword ptr [{executable.image_base + STRING_EDIT_GLOBAL:#x}]" in code_text(executable, LOAD_STRING, 2), "LoadString through g_pLTIStringEdit's slot 7")

	# LoadString is a plain C function of one argument, the id as narrow text, giving back wide text (the caller clears the stack: its code ends in bare returns). With no string manager, no database or no id it answers with a text of its own instead of calling anything, so the mod may call it at any time.
	require(load_string.count("je ") >= 4 and "mov eax, dword ptr [esp + 4]" in load_string and "ret 4" not in load_string and "cmp byte ptr [eax], 0" in load_string, "LoadString: one argument, checked before use, the caller clears the stack")

	# The game's own rows, read out of InitCommands: the numbers the mod asks the bind manager about, and the names the mod's texts use for the game's actions (keytext.c's list of usual keys, which tools/test_logic.c holds every spoken text to). The game looks an action up whatever its case, and so does the mod. The weapon and grenade slots are made in loops from "WEAPON_%d" and "GRENADE_%d", counted from 0, and the rows after the first loop are found by their names alone.
	rows = command_rows(executable, INIT_COMMANDS, 1400)
	row_numbers = {row["action"].lower(): row.get("number") for row in rows if "action" in row}
	require(len(rows) >= 36 and all("action" in row and row.get("number") is not None and row.get("type") in (0, 1, 3, 4) for row in rows), f"InitCommands' straight rows read whole ({len(rows)} of them)")
	command_numbers = {}
	for name, action in GAME_COMMANDS:
		require(row_numbers.get(action.lower()) is not None, f"the game's command list has the action {action}")
		command_numbers[name] = row_numbers[action.lower()]
	require(len(set(command_numbers.values())) == len(GAME_COMMANDS), "the commands the mod asks about have numbers of their own")
	keytext_source = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "plugin", "keytext.c"), encoding="utf-8").read()
	usual_keys = re.search(r"default_keys\[\] = \{(.*?)\n\};", keytext_source, re.S)
	require(usual_keys is not None, "keytext.c's list of the game's usual keys")
	named_actions = re.findall(r'\{ L"([^"]+)", L"[^"]*" \}', usual_keys.group(1))
	require(len(named_actions) >= 30, f"keytext.c names the game's actions ({len(named_actions)} found)")
	lower_data = executable.data.lower()
	for action in named_actions:
		slot = re.fullmatch(r"(Weapon|Grenade)_[0-2]", action)
		known = action.lower() in row_numbers or (slot is not None and b"\x00" + (slot.group(1) + "_%d").lower().encode("latin-1") + b"\x00" in lower_data) or (slot is None and b"\x00" + action.lower().encode("latin-1") + b"\x00" in lower_data)
		require(known, f"the action {action}, which keytext.c names, is in the game's command list")

	# The bind manager (its instance at BIND_MANAGER_INSTANCE): bindings first at +4 and last at +8, 0x2C bytes each; SetBinding (two arguments), GetDeviceBinding (four), GetBindingValue (two, the second skipping the input check when false).
	require("add esi, 0x2c" in code_text(executable, 0xB930, 60), "the bind manager's bindings are 0x2C bytes")
	require("ret 8" in code_text(executable, BIND_SET_BINDING, 50) and "mov eax, dword ptr [edi + 8]" in code_text(executable, BIND_SET_BINDING, 50), "CBindMgr::SetBinding")
	require("ret 0x10" in code_text(executable, BIND_GET_DEVICE_BINDING, 40), "CBindMgr::GetDeviceBinding")
	binding_value = code_text(executable, BIND_GET_VALUE, 9)
	require("mov al, byte ptr [ecx + 0x4c]" in binding_value and "mov al, byte ptr [esp + 8]" in binding_value and "fld dword ptr [eax + 0xc]" in binding_value and "ret 8" in binding_value, "CBindMgr::GetBindingValue reads the device when its second argument is false")

	# GetBindingValue's two questions to the engine's input, which it reaches through its own pointer (BIND_INPUT_GLOBAL): is the binding's device ready (IsDeviceReady, slot 6, +0x18: device, then where the one-byte answer goes), and what is the control's value (GetDeviceObjectValue, slot 11, +0x2C: device, control, then where the float goes). Each answers 0 when it worked. A hidden test run answers both itself, from the keys the test holds (src/plugin/hidden.c).
	binding_value_whole = strip_addresses(code_text(executable, BIND_GET_VALUE, 44))
	require(binding_value_whole.count(f"mov ecx, dword ptr [{executable.image_base + BIND_INPUT_GLOBAL:#x}]\nmov edx, dword ptr [ecx]\n") == 2, "GetBindingValue reaches the engine's input twice through its own pointer")
	require(f"lea eax, [esp + 0xc]\npush eax\nmov eax, dword ptr [esi]\npush eax\ncall dword ptr [edx + {INPUT_SLOT_DEVICE_READY * 4:#x}]\ntest eax, eax\nje " in binding_value_whole and "mov al, byte ptr [esp + 0xc]\ntest al, al\nje " in binding_value_whole, "GetBindingValue asks IsDeviceReady through slot 6 with the binding's device, and reads a one-byte answer")
	require(f"lea eax, [esp + 8]\npush eax\nmov eax, dword ptr [esi + 4]\npush eax\nmov eax, dword ptr [esi]\npush eax\ncall dword ptr [edx + {INPUT_SLOT_OBJECT_VALUE * 4:#x}]\ntest eax, eax\njne " in binding_value_whole and "fld dword ptr [esp + 8]\nfmul dword ptr [esi + 0x14]\nfadd dword ptr [esi + 0x10]\n" in binding_value_whole, "GetBindingValue asks GetDeviceObjectValue through slot 11 with the binding's device and control, and reads a float")

	# The Controls screen, taking a new key, asks for that one control's value through GetDeviceValues (slot 12, +0x30: device, first control, how many, where the floats go), through the same pointer GetControlName names keys with.
	device_values = strip_addresses(code_text(executable, DEVICE_VALUES_CALL, 9))
	require(device_values.startswith(f"mov ecx, dword ptr [{executable.image_base + SCREEN_CONFIGURE_INPUT_GLOBAL:#x}]\nmov eax, dword ptr [ecx]\nlea edx, [esp + 0x14]\npush edx\npush 1\npush ebx\npush ebp\ncall dword ptr [eax + {INPUT_SLOT_DEVICE_VALUES * 4:#x}]\ntest eax, eax\n"), "the Controls screen asks GetDeviceValues through slot 12 for one control's value")
	require(f"dword ptr [{executable.image_base + SCREEN_CONFIGURE_INPUT_GLOBAL:#x}]" in code_text(executable, CONTROL_NAME, 290), "GetControlName and that question use the same pointer to the engine's input")
	command_bindings = code_text(executable, 0xB930, 30)
	require("mov esi, dword ptr [edi + 4]" in command_bindings and "cmp esi, dword ptr [edi + 8]" in command_bindings, "GetCommandBindings walks the bindings from +4 to +8")
	require("mov dword ptr [eax + 0x14], 0x3f800000" in command_bindings and "mov dword ptr [eax + 0x24], 0x3dcccccd" in command_bindings, "SBinding: scale at 0x14, the on range from 0x24")

	# The Controls screen's OnFocus (slot 8): on the way in the profile (the global at 0x1ACFD0) applies its bindings; on the way out it copies the bind manager's back (SetBindings) and saves.
	configure_focus = code_text(executable, vt("CScreenConfigure")[8], 20)
	require(f"mov eax, dword ptr [{executable.image_base + CURRENT_PROFILE_GLOBAL:#x}]" in configure_focus and f"call {executable.image_base + PROFILE_APPLY_BINDINGS:#x}" in configure_focus and f"call {executable.image_base + PROFILE_SET_BINDINGS:#x}" in configure_focus and f"call {executable.image_base + PROFILE_SAVE:#x}" in configure_focus, "the Controls screen applies, copies and saves the profile's bindings")

	# ApplyBindings turns each saved key's names into indexes through g_pLTInput: FindDeviceByName (slot 4, +0x10), then FindDeviceObjectByName (slot 9, +0x24). SetBindings names them back through GetDeviceObjectDesc (slot 7, +0x1C).
	apply = code_text(executable, PROFILE_APPLY_BINDINGS, 90)
	require(f"dword ptr [{executable.image_base + INPUT_GLOBAL:#x}]" in apply and "call dword ptr [ebp + 0x10]" in apply and "call dword ptr [ebp + 0x24]" in apply, "ApplyBindings: FindDeviceByName and FindDeviceObjectByName")
	require("+ 0x1c]" in code_text(executable, PROFILE_SET_BINDINGS, 120), "SetBindings: GetDeviceObjectDesc")

	# Naming a key (CScreenConfigure::GetControlName, which takes one binding). It asks the engine's input for the device's description (GetDeviceDesc, slot 3, +0xC: device, buffer) and the control's (GetDeviceObjectDesc, slot 7, +0x1C: device, control, buffer), each answering 0 when it worked. Both descriptions start with two names of 261 wide characters, the internal one and the one to show, and then a category: the device's is 0 for a keyboard, 1 for a mouse, 2 for a gamepad; the control's is 0 for an axis, 1 for a button, 2 for a POV hat. A keyboard key is shown by its display name alone. A mouse control is the game's word for the mouse, a space, and then "wheel down" when the binding switches on below zero (its command minimum, +0x24), "wheel up" otherwise, or the button's number read out of its internal name with "Button %d" and put into the game's own text for a numbered button.
	control_name = code_text(executable, CONTROL_NAME, 290)
	device_buffer = 0x454
	object_buffer = 0x30
	require("sub esp, 0x86c" in control_name and "mov esi, dword ptr [esp + 0x874]" in control_name and "ret 4" in control_name, "GetControlName: one argument, the binding")
	require(f"lea edx, [esp + {device_buffer:#x}]\npush edx\nmov edx, dword ptr [esi]\npush edx\ncall dword ptr [eax + {INPUT_SLOT_DEVICE_DESCRIPTION * 4:#x}]\ntest eax, eax\njne " in strip_addresses(control_name), "GetControlName asks for the device's description through slot 3 with the binding's device")
	require(f"lea edx, [esp + {object_buffer:#x}]\npush edx\nmov edx, dword ptr [esi + 4]\npush edx\nmov edx, dword ptr [esi]\npush edx\ncall dword ptr [eax + {INPUT_SLOT_OBJECT_DESCRIPTION * 4:#x}]\ntest eax, eax\nje " in strip_addresses(control_name), "GetControlName asks for the control's description through slot 7 with the binding's device and control")
	require(f"mov eax, dword ptr [esp + {device_buffer + DESCRIPTION_CATEGORY:#x}]\npush ebx\nxor ebx, ebx\ncmp eax, 2\n" in strip_addresses(control_name), "the device's category sits 1044 bytes into its description (2 is a gamepad)")

	# From the push of ebx on, the control's description is 4 further from the stack pointer.
	object_buffer += 4
	mouse_at = executable.data.find(b"IDS_DEVICE_MOUSE\x00")
	require(mouse_at > 0, "the IDS_DEVICE_MOUSE string")
	mouse_push = executable.data.find(b"\x68" + struct.pack("<I", executable.image_base + mouse_at))
	require(CONTROL_NAME < mouse_push < CONTROL_NAME + 0x3C0, "GetControlName names the mouse")
	mouse_code = strip_addresses(code_text(executable, mouse_push - 9, 26))
	require(mouse_code.startswith("cmp eax, 1\n") and f"call {executable.image_base + LOAD_STRING:#x}\nadd esp, 4\npush eax\n" in mouse_code, "the mouse (device category 1) gets its word from LoadString, which leaves its one argument for the caller to clear")
	wheel_down = executable.data.find(b"IDS_WHEEL_DOWN\x00")
	wheel_up = executable.data.find(b"IDS_WHEEL_UP\x00")
	require(wheel_down > 0 and wheel_up > 0, "the wheel's strings")
	require(f"mov eax, dword ptr [esp + {object_buffer + DESCRIPTION_CATEGORY:#x}]\ncmp eax, ebx\n" in mouse_code and "fld dword ptr [esi + 0x24]\n" in mouse_code and f"test ah, 5\nmov eax, {executable.image_base + wheel_down:#x}\njnp " in mouse_code and f"mov eax, {executable.image_base + wheel_up:#x}\npush eax\ncall {executable.image_base + LOAD_STRING:#x}" in mouse_code, "a mouse axis (control category 0) is the wheel: down when the binding's minimum is below zero, up otherwise")
	button_scan = executable.data.find("Button %d\x00".encode("utf-16-le"))
	button_text = executable.data.find(b"IDS_MOUSE_BUTTONNUM\x00")
	require(button_scan > 0 and button_text > 0, "the mouse button's strings")
	button_push = executable.data.find(b"\x68" + struct.pack("<I", executable.image_base + button_text))
	require(CONTROL_NAME < button_push < CONTROL_NAME + 0x3C0, "GetControlName names a mouse button")
	button_code = strip_addresses(code_text(executable, button_push - 0x30, 16))
	require("cmp eax, 1\n" in button_code and f"lea ecx, [esp + {object_buffer + 4:#x}]\npush {executable.image_base + button_scan:#x}\npush ecx\n" in button_code and "push 0x105\n" in button_code, "a mouse button (control category 1) reads its number out of the internal name, the description's first field, 261 characters long")
	ending = strip_addresses(code_text(executable, CONTROL_NAME + 0x398, 10))
	require(f"lea edx, [esp + {object_buffer + DESCRIPTION_DISPLAY_NAME:#x}]\npush edx\n" in ending and "ret 4" in ending, "the name shown is the control's display name, 522 bytes into its description")
	require(f"cmp dword ptr [esp + {object_buffer + DESCRIPTION_CATEGORY:#x}], 2\n" in strip_addresses(control_name), "the control's category sits 1044 bytes into its description (2 is a POV hat)")
	for word_id in KEY_WORD_IDS:
		require(executable.data.find(word_id.encode("latin-1") + b"\x00") > 0, f"the game's string id {word_id}")

	# CGameClientShell::OnExitWorld (slot 16) stops every sound as a level goes, through the manager's StopAllSounds (slot 32, +0x80) with true. The mod drops its own sounds there, before that.
	exit_world = code_text(executable, vt("CGameClientShell")[16], 16)
	require(f"mov ecx, {global_read(LTCLIENT_GLOBAL)}" in exit_world and "call dword ptr [eax + 0x48]" in exit_world and "push 1" in exit_world and "call dword ptr [edx + 0x80]" in exit_world, "CGameClientShell::OnExitWorld stops all sounds")

	lines = []
	lines.append("// build_108.h is generated by tools/gen_build_header.py from patch 1.08's GameClient.dll. Don't edit it by hand; rerun the tool.")
	lines.append("// It says where the menu code and data live in that one build. The tool checks every offset below against the code that uses it before writing this file.")
	lines.append("")
	lines.append("#pragma once")
	lines.append("")
	lines.append(f"#define GAMECLIENT_108_TIMESTAMP {EXPECTED_TIMESTAMP}u")
	lines.append("")
	lines.append("// Virtual function slots of CBaseScreen.")
	lines.append(f"#define SCREEN_SLOT_ESCAPE {SLOT_ESCAPE}")
	lines.append(f"#define SCREEN_SLOT_UPDATE {SLOT_UPDATE}")
	lines.append(f"#define SCREEN_SLOT_ON_FOCUS {SLOT_ON_FOCUS}")
	lines.append(f"#define SCREEN_SLOT_HANDLE_KEY_DOWN {SLOT_HANDLE_KEY_DOWN}")
	lines.append("")
	lines.append("// g_pInterfaceMgr (a pointer to the one CInterfaceMgr) and CInterfaceMgr's vtable, as offsets from GameClient.dll's base.")
	lines.append(f"#define INTERFACE_MANAGER_GLOBAL 0x{INTERFACE_MANAGER_GLOBAL:X}")
	lines.append(f"#define INTERFACE_MANAGER_VTABLE 0x{primary_vtable('CInterfaceMgr'):X}")
	lines.append("")
	lines.append("// Where things sit inside the objects, in bytes from the start of the object.")
	lines.append("#define SCREEN_TITLE_STRING 0x18")
	lines.append("#define SCREEN_CONTROLS_FIRST 0xD8")
	lines.append("#define SCREEN_CONTROLS_LAST 0xDC")
	lines.append("#define SCREEN_CAPTURE 0xE8")
	lines.append("#define SCREEN_SELECTION 0x124")
	lines.append("#define CONTROL_ENABLED 0x41")
	lines.append("#define CONTROL_VISIBLE 0x42")
	lines.append("#define CONTROL_COLOR_SELECTED 0x44")
	lines.append("#define CONTROL_COLOR_NORMAL 0x48")
	lines.append("#define CONTROL_COLOR_DISABLED 0x4C")
	lines.append("#define WINDOW_CURRENT_INDEX 0x54")
	lines.append("#define WINDOW_CONTROLS_FIRST 0x64")
	lines.append("#define WINDOW_CONTROLS_LAST 0x68")
	lines.append("#define EDIT_TEXT 0xB4")
	lines.append("#define INTERFACE_MESSAGE_BOX 0x3194")
	lines.append("#define MESSAGE_BOX_WINDOW 0x2C")
	lines.append("#define MESSAGE_BOX_VISIBLE 0x578")
	for name, offset in zip(["MISSION", "LEVEL", "BRIEFING", "HELP", "CONTINUE"], postload_texts):
		lines.append(f"#define POSTLOAD_{name}_TEXT 0x{offset:X}")
	lines.append("")
	lines.append("// In play: globals (offsets from GameClient.dll's base), the HUD manager's update slot and its items' vtables.")
	lines.append(f"#define PLAYER_MANAGER_GLOBAL 0x{PLAYER_MANAGER_GLOBAL:X}")
	lines.append(f"#define PLAYER_STATS_GLOBAL 0x{PLAYER_STATS_GLOBAL:X}")
	lines.append(f"#define GAME_MESSAGES_GLOBAL 0x{GAME_MESSAGES_GLOBAL:X}")
	lines.append(f"#define CREDITS_INSTANCE 0x{CREDITS_INSTANCE:X}")
	lines.append(f"#define CREDITS_GUARD 0x{CREDITS_GUARD:X}")
	lines.append(f"#define HUD_MANAGER_VTABLE 0x{primary_vtable('CHUDMgr'):X}")
	lines.append("#define HUD_SLOT_UPDATE 3")
	lines.append("#define INTERFACE_SLOT_KEY_DOWN 8")
	lines.append(f"#define HUD_AMMO_VTABLE 0x{primary_vtable('CHUDAmmo'):X}")
	lines.append(f"#define HUD_SWAP_VTABLE 0x{primary_vtable('CHUDSwap'):X}")
	lines.append(f"#define MENU_SLOT_RENDER {MENU_SLOT_RENDER}")
	lines.append("")
	lines.append("// Getting around: globals (offsets from GameClient.dll's base), the engine calls and where things sit.")
	lines.append(f"#define CLIENT_SHELL_GLOBAL 0x{CLIENT_SHELL_GLOBAL:X}")
	lines.append(f"#define LTCLIENT_GLOBAL 0x{LTCLIENT_GLOBAL:X}")
	lines.append("#define LTCLIENT_SLOT_GET_OBJECT_POS 8")
	lines.append("#define LTCLIENT_SLOT_MAIN_WORLD_MODEL 5")
	lines.append("#define LTCLIENT_SLOT_GET_CONSOLE_VARIABLE 67")
	lines.append("#define LTCLIENT_SLOT_GET_CONSOLE_FLOAT 69")
	lines.append("#define LTCLIENT_SLOT_SET_CONSOLE_FLOAT 70")
	lines.append("#define PLAYER_CURRENT_RECOIL 0x84")
	lines.append("#define LTCLIENT_GET_CLIENT_OBJECT 0x84")
	lines.append(f"#define SHELL_SFX_LISTS 0x{SFX_LISTS:X}")
	lines.append(f"#define SFX_LIST_BYTES {SFX_LIST_BYTES}")
	lines.append("#define SFX_LIST_ARRAY 0x0")
	lines.append("#define SFX_LIST_SIZE 0x8")
	lines.append("#define SFX_CLIENT 0x4")
	lines.append("#define SFX_SERVER_OBJECT 0x24")
	lines.append("#define SFX_LAST_SERVER_POSITION 0x28")
	lines.append("#define CHARACTER_IS_PLAYER 0x4D")
	lines.append("#define CHARACTER_IS_DEAD 0x4E")
	lines.append("#define CHARACTER_STANCE 0x84")
	lines.append("#define PLAYER_CAMERA 0x28")
	lines.append("#define CAMERA_LOCAL_ROTATION 0x1C")
	lines.append("#define CAMERA_POSITION 0x10")
	lines.append("#define CAMERA_WORLD_ROTATION 0xB8")
	lines.append("#define TARGET_OBJECT 0x10")
	lines.append("#define SHELL_SLOT_PAUSE_GAME 31")
	lines.append("#define SHELL_SLOT_KEY_UP 12")
	lines.append(f"#define MULTIPLAYER_CHECK 0x{MULTIPLAYER_CHECK:X}")
	lines.append(f"#define COMMON_LT_GLOBAL 0x{COMMON_LT_GLOBAL:X}")
	lines.append("#define COMMON_SLOT_GET_OBJECT_FLAGS 3")
	lines.append("#define OBJECT_FLAGS_USER 2")
	lines.append("#define USER_FLAG_CAN_ACTIVATE 0x100")
	lines.append("#define ACTIVATE_FX_DISABLED 0x49")
	lines.append(f"#define PICKUP_GET_NAME 0x{PICKUP_GET_NAME:X}")
	lines.append("#define PICKUP_TYPE 0x4C")
	lines.append(f"#define MISSION_MANAGER_GLOBAL 0x{MISSION_MANAGER_GLOBAL:X}")
	lines.append("#define MISSION_WORLD_NAME 0xC")
	lines.append(f"#define BIND_MANAGER_INSTANCE 0x{BIND_MANAGER_INSTANCE:X}")
	lines.append(f"#define BIND_INPUT_ENABLED 0x{BIND_INPUT_ENABLED:X}")
	lines.append("#define SHELL_GAME_PAUSED 0x5F8C")
	lines.append(f"#define CLIENT_SHELL_VTABLE 0x{primary_vtable('CGameClientShell'):X}")
	lines.append("#define LTCLIENT_SLOT_INTERSECT_SEGMENT 53")
	lines.append("#define INTERSECT_QUERY_BYTES 0x30")
	lines.append("#define QUERY_FROM 0x0")
	lines.append("#define QUERY_TO 0xC")
	lines.append("#define QUERY_FLAGS 0x18")
	lines.append("#define QUERY_HIT_FILTER 0x20")
	lines.append("#define QUERY_HIT_FILTER_DATA 0x2C")
	lines.append("// The result is 0x2C bytes; the buffer is larger so a bigger engine-side struct can't overrun it.")
	lines.append("#define INTERSECT_INFO_BYTES 0x40")
	lines.append("#define INFO_POINT 0x0")
	lines.append("#define INFO_OBJECT 0x1C")
	lines.append("")
	lines.append("// The game's sound engine: g_pLTClient's SoundMgr() slot, the manager's slots, PlaySoundInfo's layout, and the client shell's OnExitWorld, where the game stops every sound.")
	lines.append("#define LTCLIENT_SLOT_SOUND_MANAGER 18")
	lines.append("#define SOUND_SLOT_PLAY 1")
	lines.append("#define SOUND_SLOT_DURATION 2")
	lines.append("#define SOUND_SLOT_KILL 4")
	lines.append("#define SOUND_SLOT_SET_VOLUME 6")
	lines.append("#define SOUND_SLOT_SET_POSITION 28")
	lines.append("#define SHELL_SLOT_EXIT_WORLD 16")
	lines.append("#define SOUND_INFO_BYTES 0x258")
	lines.append("#define SOUND_INFO_FLAGS 0x0")
	lines.append("#define SOUND_INFO_NAME 0x4")
	lines.append("#define SOUND_INFO_NAME_CAPACITY 261")
	lines.append("#define SOUND_INFO_HANDLE 0x110")
	lines.append("#define SOUND_INFO_PRIORITY 0x114")
	lines.append("#define SOUND_INFO_OUTER_RADIUS 0x118")
	lines.append("#define SOUND_INFO_INNER_RADIUS 0x11C")
	lines.append("#define SOUND_INFO_VOLUME 0x120")
	lines.append("#define SOUND_INFO_PITCH 0x124")
	lines.append("#define SOUND_INFO_POSITION 0x128")
	lines.append("#define SOUND_INFO_VOLUME_CLASS 0x138")
	lines.append("#define SOUND_INFO_MIX_CHANNEL 0x13A")
	lines.append("#define SOUND_INFO_DOPPLER 0x148")
	lines.append("")
	lines.append("// The Accessibility page in the game's Options: functions as offsets from GameClient.dll's base, slots, and where things sit in screens, the screen manager and controls.")
	lines.append(f"#define GAME_OPERATOR_NEW 0x{GAME_OPERATOR_NEW:X}")
	lines.append(f"#define SCREEN_CONSTRUCTOR 0x{SCREEN_CONSTRUCTOR:X}")
	lines.append(f"#define BASE_SCREEN_VTABLE 0x{primary_vtable('CBaseScreen'):X}")
	lines.append("#define SCREEN_BYTES 0x1C0")
	lines.append(f"#define SCREEN_CREATE_TITLE 0x{SCREEN_CREATE_TITLE:X}")
	lines.append(f"#define SCREEN_CREATE_TEXT 0x{SCREEN_CREATE_TEXT:X}")
	lines.append(f"#define SCREEN_CREATE_CYCLE 0x{SCREEN_CREATE_CYCLE:X}")
	lines.append(f"#define SCREEN_CREATE_SLIDER 0x{SCREEN_CREATE_SLIDER:X}")
	lines.append(f"#define SCREEN_ADD_CONTROL 0x{SCREEN_ADD_CONTROL:X}")
	lines.append(f"#define SCREEN_REMOVE_CONTROL 0x{SCREEN_REMOVE_CONTROL:X}")
	lines.append(f"#define SCREEN_USE_BACK 0x{SCREEN_USE_BACK:X}")
	lines.append(f"#define SCREEN_SLOT_INIT {SCREEN_SLOT_INIT}")
	lines.append(f"#define SCREEN_SLOT_BUILD {SCREEN_SLOT_BUILD}")
	lines.append(f"#define SCREEN_SLOT_UPDATE_DATA {SCREEN_SLOT_UPDATE_DATA}")
	lines.append(f"#define MANAGER_SLOT_GET_SCREEN {MANAGER_SLOT_GET_SCREEN}")
	lines.append(f"#define CYCLE_SLOT_ADD_STRING {CYCLE_SLOT_ADD_STRING}")
	lines.append("#define SCREEN_MANAGER 0xC")
	lines.append("#define SCREEN_CONTINUE 0x14")
	lines.append("#define SCREEN_ITEM_SPACING 0xE4")
	lines.append("#define SCREEN_DEFAULT_POSITION 0x114")
	lines.append("#define MANAGER_SCREENS_LAST 0x6C")
	lines.append("#define MANAGER_SCREENS_END 0x70")
	lines.append("#define MANAGER_BACK_CONTROL 0x74")
	lines.append("#define CONTROL_BASE_LEFT 0x18")
	lines.append("#define CONTROL_BASE_TOP 0x1C")
	lines.append("#define CONTROL_BASE_RIGHT 0x20")
	lines.append("#define CONTROL_BASE_BOTTOM 0x24")
	lines.append("")
	lines.append("// The mod's actions in the game's Controls list: the command list, its builder and the call to it, the bind manager's functions and bindings, the engine's input, the current profile.")
	lines.append(f"#define INIT_COMMANDS 0x{INIT_COMMANDS:X}")
	lines.append(f"#define INIT_COMMANDS_CALL 0x{INIT_COMMANDS_CALL:X}")
	lines.append(f"#define COMMAND_ARRAY 0x{COMMAND_ARRAY:X}")
	lines.append(f"#define COMMAND_PUSH_BACK 0x{COMMAND_PUSH_BACK:X}")
	lines.append(f"#define COMMAND_DATA_VTABLE 0x{COMMAND_DATA_VTABLE:X}")
	lines.append("#define COMMAND_DATA_BYTES 0x54")
	lines.append("#define COMMAND_DATA_VTABLE_FIELD 0x0")
	lines.append("#define COMMAND_DATA_STRING_ID 0x4")
	lines.append("#define COMMAND_DATA_ID 0x8")
	lines.append("#define COMMAND_DATA_ACTION 0xC")
	lines.append("#define COMMAND_DATA_ACTION_CAPACITY 64")
	lines.append("#define COMMAND_DATA_TYPE 0x4C")
	lines.append("#define COMMAND_DATA_AXIS 0x50")
	lines.append(f"#define STRING_EDIT_GLOBAL 0x{STRING_EDIT_GLOBAL:X}")
	lines.append("#define STRING_MANAGER_SLOTS 25")
	lines.append("#define STRING_SLOT_GET 7")
	lines.append(f"#define BIND_GET_VALUE 0x{BIND_GET_VALUE:X}")
	lines.append(f"#define BIND_SET_BINDING 0x{BIND_SET_BINDING:X}")
	lines.append(f"#define BIND_GET_DEVICE_BINDING 0x{BIND_GET_DEVICE_BINDING:X}")
	lines.append("#define BIND_BINDINGS_FIRST 0x4")
	lines.append("#define BIND_BINDINGS_LAST 0x8")
	lines.append("#define BINDING_BYTES 0x2C")
	lines.append("#define BINDING_DEVICE 0x0")
	lines.append("#define BINDING_OBJECT 0x4")
	lines.append("#define BINDING_COMMAND 0x8")
	lines.append("#define BINDING_DEFAULT 0xC")
	lines.append("#define BINDING_OFFSET 0x10")
	lines.append("#define BINDING_SCALE 0x14")
	lines.append("#define BINDING_DEAD_ZONE_MIN 0x18")
	lines.append("#define BINDING_DEAD_ZONE_MAX 0x1C")
	lines.append("#define BINDING_DEAD_ZONE_VALUE 0x20")
	lines.append("#define BINDING_COMMAND_MIN 0x24")
	lines.append("#define BINDING_COMMAND_MAX 0x28")
	lines.append(f"#define INPUT_GLOBAL 0x{INPUT_GLOBAL:X}")
	lines.append(f"#define INPUT_SLOT_DEVICE_DESCRIPTION {INPUT_SLOT_DEVICE_DESCRIPTION}")
	lines.append("#define INPUT_SLOT_FIND_DEVICE 4")
	lines.append(f"#define INPUT_SLOT_OBJECT_DESCRIPTION {INPUT_SLOT_OBJECT_DESCRIPTION}")
	lines.append("#define INPUT_SLOT_FIND_OBJECT 9")
	lines.append("// What a hidden test run answers itself (hidden.c): IsDeviceReady, GetDeviceObjectValue and GetDeviceValues, and the bind manager's own pointer to the engine's input.")
	lines.append(f"#define INPUT_SLOT_DEVICE_READY {INPUT_SLOT_DEVICE_READY}")
	lines.append(f"#define INPUT_SLOT_OBJECT_VALUE {INPUT_SLOT_OBJECT_VALUE}")
	lines.append(f"#define INPUT_SLOT_DEVICE_VALUES {INPUT_SLOT_DEVICE_VALUES}")
	lines.append(f"#define BIND_INPUT_GLOBAL 0x{BIND_INPUT_GLOBAL:X}")
	lines.append("// ILTInput::SDeviceDesc and SDeviceObjectDesc both start with two 261-character wide names, the internal one and the one shown, and then a category (a device's: 0 keyboard, 1 mouse, 2 gamepad; a control's: 0 axis, 1 button, 2 POV hat). A control's goes on with a flag, a resolution and the control code. The buffers are larger than the structs (1052 and 1060 bytes).")
	lines.append("#define ENGINE_DEVICE_DESCRIPTION_BYTES 2048")
	lines.append("#define ENGINE_OBJECT_DESCRIPTION_BYTES 2048")
	lines.append(f"#define ENGINE_DESCRIPTION_NAME_CHARACTERS {DESCRIPTION_NAME_CHARACTERS}")
	lines.append(f"#define ENGINE_DESCRIPTION_DISPLAY_NAME {DESCRIPTION_DISPLAY_NAME}")
	lines.append(f"#define ENGINE_DESCRIPTION_CATEGORY {DESCRIPTION_CATEGORY}")
	lines.append("#define ENGINE_OBJECT_CONTROL_CODE 1056")
	lines.append("// The game's own commands the mod asks the bind manager about (whether the player holds a key for one), by the numbers InitCommands gives them.")
	for name, _ in GAME_COMMANDS:
		lines.append(f"#define GAME_COMMAND_{name} {command_numbers[name]}")
	lines.append("// The game's LoadString: a C function, the string's id as narrow text in, the game's wide text out (the caller clears the stack).")
	lines.append(f"#define LOAD_STRING 0x{LOAD_STRING:X}")
	lines.append(f"#define CURRENT_PROFILE_GLOBAL 0x{CURRENT_PROFILE_GLOBAL:X}")
	lines.append(f"#define PROFILE_SET_BINDINGS 0x{PROFILE_SET_BINDINGS:X}")
	lines.append(f"#define PROFILE_SAVE 0x{PROFILE_SAVE:X}")
	lines.append("")
	lines.append("// In play: where things sit inside the objects.")
	lines.append("#define INTERFACE_GAME_STATE 0x8")
	lines.append("#define INTERFACE_USER_MENUS 0x5A8")
	lines.append("#define INTERFACE_SYSTEM_MENUS 0x2100")
	lines.append("#define INTERFACE_HUD 0x4F90")
	lines.append("#define MENU_MANAGER_CURRENT 0x8")
	lines.append("#define MENU_MANAGER_OPEN 0x30")
	lines.append("#define HUD_ITEMS_FIRST 0x47C")
	lines.append("#define HUD_ITEMS_LAST 0x480")
	lines.append("#define HUD_ITEM_TEXT 0x14")
	lines.append("#define HUD_ITEM_DRAW 0x1C0")
	lines.append("#define PLAYER_TARGET_MANAGER 0x20")
	lines.append("#define PLAYER_STORY_MODE 0x678")
	lines.append(f"#define PLAYER_MAY_MOVE 0x{PLAYER_MAY_MOVE:X}")
	lines.append(f"#define PLAYER_MOVE_MANAGER 0x{PLAYER_MOVE_MANAGER:X}")
	lines.append(f"#define MOVE_VEHICLE_MANAGER 0x{MOVE_VEHICLE_MANAGER:X}")
	lines.append(f"#define VEHICLE_PHYSICS_MODEL 0x{VEHICLE_PHYSICS_MODEL:X}")
	lines.append(f"#define PHYSICS_MODEL_LURE {PHYSICS_MODEL_LURE}")
	lines.append(f"#define BODY_MANAGER_INSTANCE 0x{BODY_MANAGER_INSTANCE:X}")
	lines.append(f"#define BODY_MANAGER_GUARD 0x{BODY_MANAGER_GUARD:X}")
	lines.append(f"#define BODY_PLAYING_SPECIAL 0x{BODY_PLAYING_SPECIAL:X}")
	lines.append("#define TARGET_TEXT 0x14")
	lines.append("#define TARGET_TEXT_LENGTH 64")
	lines.append("#define TARGET_RANGE 0xA4")
	lines.append("#define TARGET_CAN_ACTIVATE 0xB0")
	lines.append("#define TARGET_ACTIVATION_TYPE 0xD0")
	lines.append("#define STATS_HEALTH 0x4")
	lines.append("#define STATS_ARMOR 0x8")
	lines.append("#define STATS_MAX_HEALTH 0xC")
	lines.append("#define MESSAGES_HISTORY_FIRST 0x1E8")
	lines.append("#define MESSAGES_HISTORY_LAST 0x1EC")
	lines.append("#define CREDITS_ACTIVE_FIRST 0x4")
	lines.append("#define CREDITS_ACTIVE_LAST 0x8")
	lines.append("#define CREDIT_ORDER_PLAYING 0x10")
	lines.append("#define CREDIT_ORDER_LINES_FIRST 0x18")
	lines.append("#define CREDIT_ORDER_LINE_COUNT 0x24")
	lines.append("#define TEXTURE_BUTTON_TEXT 0xC0")
	lines.append("#define GUISTRING_TEXT 0x30")
	lines.append("#define TEXTCTRL_STRING 0x54")
	lines.append("#define CYCLE_HEADER_STRING 0x54")
	lines.append("#define CYCLE_STRINGS_FIRST 0xE4")
	lines.append("#define CYCLE_STRINGS_LAST 0xE8")
	lines.append("#define CYCLE_SELECTED_INDEX 0x120")
	lines.append("#define SLIDER_LABEL_STRING 0x54")
	lines.append("#define SLIDER_DISPLAY_STRING 0xE0")
	lines.append("#define SLIDER_MINIMUM 0x178")
	lines.append("#define SLIDER_MAXIMUM 0x17C")
	lines.append("#define SLIDER_POSITION 0x180")
	lines.append("#define COLUMNS_FIRST 0x80")
	lines.append("#define COLUMNS_LAST 0x84")
	lines.append("#define LIST_ITEMS_FIRST 0x650")
	lines.append("#define LIST_ITEMS_LAST 0x654")
	lines.append("#define LIST_CURRENT_INDEX 0x58")
	lines.append("")
	lines.append("// Every menu screen class and the offset of its vtable from GameClient.dll's base.")
	lines.append("typedef struct ScreenVtable {")
	lines.append("\tconst char* class_name;")
	lines.append("\tunsigned int vtable_offset;")
	lines.append("} ScreenVtable;")
	lines.append("")
	lines.append("static const ScreenVtable screen_vtables_108[] = {")
	for class_name in screen_classes:
		lines.append(f"\t{{ \"{class_name}\", 0x{primary_vtable(class_name):X} }},")
	lines.append("};")
	lines.append("")
	lines.append("// Every in-game menu class (Escape's game menu, the mission screen) and the offset of its vtable from GameClient.dll's base.")
	lines.append("static const ScreenVtable menu_vtables_108[] = {")
	for class_name in menu_classes:
		lines.append(f"	{{ \"{class_name}\", 0x{primary_vtable(class_name):X} }},")
	lines.append("};")
	lines.append("")
	with open(arguments[1], "w") as output_file:
		output_file.write("\n".join(lines))
	print(f"Wrote {arguments[1]} with {len(screen_classes)} screen classes.")
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
