# walk_wizard.py goes through the setup wizard of F.E.A.R. Access page by page through UI Automation, the interface screen readers use, and writes down what a screen reader is given on each page: the window's title, every visible text, edit and button. It chooses the buttons the way a screen reader's user would (by invoking them, never with the mouse), so it also proves every step can be done from the keyboard side.
#
# It needs a test setup (tools/make_installer.py --test), a stand-in game folder and the made-up setup that stands in for GOG's (tools/test_installer.py leaves both in its work folder: <work>\fresh\pristine and <work>\standin). GOG's own setup is never run.
#
# The runs:
#   A. the mod into a stand-in game, then the mod's uninstaller
#   B. no folder given: the folder the wizard finds by itself (the real game's, if there is one), read and then Cancel; it never goes past that page
#   C. a folder with no game, "the game is already installed" chosen: the refusal
#   D. no game: the offer page, the game from the stand-in with the progress page read as it goes, then the mod
#   E. the same, stopped half way with the Stop button
#   F. the stand-in puts a question on the screen: the wizard must say so
#   G. Stop chosen while the stand-in is at its last steps: refused, and the install finishes
#   H. stopped while GOG's files are still being checked: nothing is run and nothing is made
#   I. a newer build is on "GitHub" (a server on this computer, tools/newest.py): the wizard fetches it, the newer setup takes over, installs, and has the first one start the game
#   J. the fetching stopped with its Stop button: the wizard goes on with the build it carries and says so
#   K. the fetching breaks off half way: the same
#   L. the build on "GitHub" is this one: the welcome page says so
# The last four need the folder tools/test_installer.py made for its own update tests (<work>\update), and are left out if it isn't given.
# In D and H the test setup's /TESTPACE slows the checking of the stand-in's small files, so that it can be watched.
#
# What it can't show: where the focus is and what a screen reader says by itself as things change. It must run where nobody is disturbed by its windows: on a desktop of its own that nobody sees, and such a desktop has no focus to ask for. A person with a screen reader has to hear that part.
#
# Usage, from a prompt with an administrator's rights (the setup asks for them), with a Python that has comtypes (pip install comtypes), through a tool that runs a program on an invisible desktop:
#   python walk_wizard.py <report file> <test setup exe> <stand-in game folder> <folder of the stand-in for GOG's setup> <work folder> [folder of the update tests]

import ctypes
import os
import shutil
import subprocess
import sys
import time
import traceback

import winreg
from ctypes import wintypes

import comtypes
import comtypes.client

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import newest  # noqa: E402

comtypes.CoInitialize()
UIA = comtypes.client.GetModule("UIAutomationCore.dll")
uia = comtypes.client.CreateObject(UIA.CUIAutomation, interface=UIA.IUIAutomation)
TYPES = {getattr(UIA, name): name[len("UIA_"):-len("ControlTypeId")] for name in dir(UIA) if name.startswith("UIA_") and name.endswith("ControlTypeId")}
walker = uia.ControlViewWalker

STAND_IN_NAME = "setup_f.e.a.r._platinum_collection_standin"
# The test setup's entry in Windows' list of apps, as installer/fear_access.iss has it.
TEST_ENTRY = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{7C0E9242-5A30-4DEF-BDAD-8F9E4430C97F}_is1"
HELPER = "fear_access_wizard_helper.exe"
MARK = "fear_access_game_install_unfinished.txt"
SILENT = ["/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART"]
NEXT = ["Next", "Next >", "&Next >"]
INSTALL = ["Install", "&Install"]
FINISH = ["Finish", "&Finish"]
YES = ["Yes", "&Yes"]

report = None
started = []
problems = []


def note(text=""):
	report.write(text + "\n")
	report.flush()


def expect(passed, what):
	if not passed:
		problems.append(what)
		note(f"NOT AS EXPECTED: {what}")
	return passed


def flat(text):
	return (text or "").replace("\r\n", " / ").replace("\r", " / ").replace("\n", " / ")


def plain(name):
	# A control's name without the mark of its access key, should UI Automation leave it in.
	return (name or "").replace("&", "")


WINDOW_CLASSES = ("TWizardForm", "#32770", "TUninstallProgressForm", "TSetupForm")
user32 = ctypes.WinDLL("user32", use_last_error=True)
ENUM_PROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
user32.EnumWindows.argtypes = [ENUM_PROC, wintypes.LPARAM]
user32.IsWindowVisible.argtypes = [wintypes.HWND]
user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]


def top_windows():
	# The windows of a setup that are on the screen, front to back. Only those: a setup that runs unseen (the stand-in) still has windows, hidden ones, and asking anything of them waits for as long as that setup is busy, which once made this walk too slow to see the progress page change.
	handles = []

	def visit(handle, _parameter):
		name = ctypes.create_unicode_buffer(80)
		if user32.IsWindowVisible(handle) and user32.GetClassNameW(handle, name, 80) and name.value in WINDOW_CLASSES:
			handles.append(handle)
		return True
	user32.EnumWindows(ENUM_PROC(visit), 0)
	windows = []
	for handle in handles:
		try:
			windows.append(uia.ElementFromHandle(handle))
		except comtypes.COMError:
			pass
	return windows


def descendants(element, depth=0):
	child = walker.GetFirstChildElement(element)
	while child:
		yield depth, child
		yield from descendants(child, depth + 1)
		child = walker.GetNextSiblingElement(child)


def value_of(element):
	for pattern_id, interface, read in (
		(UIA.UIA_ValuePatternId, UIA.IUIAutomationValuePattern, lambda pattern: pattern.CurrentValue or ""),
		(UIA.UIA_RangeValuePatternId, UIA.IUIAutomationRangeValuePattern, lambda pattern: f"{pattern.CurrentValue:.0f} of {pattern.CurrentMaximum:.0f}"),
		(UIA.UIA_TextPatternId, UIA.IUIAutomationTextPattern, lambda pattern: pattern.DocumentRange.GetText(-1) or ""),
	):
		try:
			pattern = element.GetCurrentPattern(pattern_id)
			if pattern:
				return read(pattern.QueryInterface(interface))
		except (comtypes.COMError, AttributeError):
			pass
	return ""


def describe(element):
	kind = TYPES.get(element.CurrentControlType, "?")
	name = flat(element.CurrentName)
	value = flat(value_of(element))
	extra = ""
	if kind in ("CheckBox", "RadioButton"):
		try:
			chosen = element.GetCurrentPattern(UIA.UIA_SelectionItemPatternId)
			if chosen and chosen.QueryInterface(UIA.IUIAutomationSelectionItemPattern).CurrentIsSelected:
				extra = " checked"
			else:
				toggle = element.GetCurrentPattern(UIA.UIA_TogglePatternId)
				extra = " checked" if toggle and toggle.QueryInterface(UIA.IUIAutomationTogglePattern).CurrentToggleState == 1 else " not checked"
		except (comtypes.COMError, AttributeError):
			pass
	text = f"{kind} '{name}'"
	if value and value != name:
		text += f" value '{value[:900]}'" + (" ..." if len(value) > 900 else "")
	if not element.CurrentIsEnabled:
		text += " (unavailable)"
	return text + extra


SKIPPED_KINDS = ("Pane", "TitleBar", "MenuBar", "MenuItem", "ScrollBar", "Thumb", "Image")
SKIPPED_BUTTONS = ("Minimize", "Maximize", "Close", "Line up", "Line down", "Page up", "Page down", "Column left", "Column right", "Page left", "Page right")


def snapshot(label):
	note(f"--- {label}")
	for window in top_windows():
		note(f"window '{flat(window.CurrentName)}' ({window.CurrentClassName})")
		for _depth, element in descendants(window):
			try:
				if element.CurrentIsOffscreen:
					continue
				kind = TYPES.get(element.CurrentControlType, "?")
				if kind in SKIPPED_KINDS or (kind == "Button" and element.CurrentName in SKIPPED_BUTTONS):
					continue
				note("  " + describe(element))
			except comtypes.COMError:
				pass


def all_text():
	# Everything the wizard and any message box show right now, as one string, for looking words up in.
	pieces = []
	for window in top_windows():
		pieces.append(flat(window.CurrentName))
		for _depth, element in descendants(window):
			try:
				if not element.CurrentIsOffscreen:
					pieces.append(flat(element.CurrentName))
					pieces.append(flat(value_of(element)))
			except comtypes.COMError:
				pass
	return " | ".join(piece for piece in pieces if piece)


def find(kind, test):
	for window in top_windows():
		for _depth, element in descendants(window):
			try:
				if TYPES.get(element.CurrentControlType) == kind and not element.CurrentIsOffscreen and element.CurrentIsEnabled and test(plain(element.CurrentName)):
					return element
			except comtypes.COMError:
				pass
	return None


def find_button(names):
	return find("Button", lambda name: name in [plain(wanted) for wanted in names])


def wait_for(what, test, seconds=40):
	deadline = time.time() + seconds
	while time.time() < deadline:
		found = test()
		if found:
			return found
		time.sleep(0.25)
	raise RuntimeError(f"timed out waiting for {what}")


def invoke(element):
	name = element.CurrentName
	element.GetCurrentPattern(UIA.UIA_InvokePatternId).QueryInterface(UIA.IUIAutomationInvokePattern).Invoke()
	note(f"chose: {name}")
	time.sleep(0.8)


def choose(names):
	invoke(wait_for(f"the button {names[0]}", lambda: find_button(names)))


def choose_radio(start_of_name):
	radio = wait_for(f"the choice {start_of_name}", lambda: find("RadioButton", lambda name: name.startswith(start_of_name)))

	# Whichever way the control offers: selecting it, or its default action (what Space does on it).
	for pattern_id, interface, act in (
		(UIA.UIA_SelectionItemPatternId, UIA.IUIAutomationSelectionItemPattern, lambda pattern: pattern.Select()),
		(UIA.UIA_InvokePatternId, UIA.IUIAutomationInvokePattern, lambda pattern: pattern.Invoke()),
		(UIA.UIA_LegacyIAccessiblePatternId, UIA.IUIAutomationLegacyIAccessiblePattern, lambda pattern: pattern.DoDefaultAction()),
	):
		try:
			pattern = radio.GetCurrentPattern(pattern_id)
			if pattern:
				act(pattern.QueryInterface(interface))
				break
		except (comtypes.COMError, AttributeError):
			pass
	else:
		raise RuntimeError(f"the choice {start_of_name} can't be chosen through UI Automation")
	note(f"chose: {radio.CurrentName}")
	time.sleep(0.5)


def tick(start_of_name):
	# Ticks a box in the list on the wizard's last page. That list answers nothing but keys and the mouse (it has no default action to call), so its window gets Space going down and up, as a keyboard gives them, with the box picked first as the arrow keys would.
	box = wait_for(f"the box {start_of_name}", lambda: find("CheckBox", lambda name: name.startswith(start_of_name)))
	index, before = 0, walker.GetPreviousSiblingElement(box)
	while before:
		index, before = index + 1, walker.GetPreviousSiblingElement(before)
	handle = walker.GetParentElement(box).CurrentNativeWindowHandle
	pick, key_down, key_up, space, scan = 0x0186, 0x0100, 0x0101, 0x20, 0x39 << 16
	user32.SendMessageW(handle, pick, index, 0)
	user32.PostMessageW(handle, key_down, space, scan | 1)
	user32.PostMessageW(handle, key_up, space, scan | 0xC0000001)
	time.sleep(0.5)
	box = wait_for(f"the box {start_of_name}", lambda: find("CheckBox", lambda name: name.startswith(start_of_name)))
	note(f"pressed Space on: {describe(box)}")
	return " not checked" not in describe(box)


def start(command):
	process = subprocess.Popen(command)
	started.append(process)
	wait_for("the wizard", lambda: [window for window in top_windows() if window.CurrentClassName == "TWizardForm"], 60)
	time.sleep(1.0)
	return process


def leave(process):
	# Out through Cancel, and through its question where the wizard asks one, as a person would go. (On the page that says Setup can't go on, Cancel leaves at once.)
	choose(["Cancel"])
	deadline = time.time() + 40
	while time.time() < deadline and process.poll() is None:
		button = find_button(YES)
		if button:
			invoke(button)
			break
		time.sleep(0.25)
	else:
		note("no question was asked")
	note(f"setup ended with {process.wait(timeout=60)}")


def progress_line():
	# What the progress page says at this moment, on one line: the title, the texts, the bar, the Stop button.
	for window in top_windows():
		if window.CurrentClassName != "TWizardForm":
			continue
		pieces = []
		for _depth, element in descendants(window):
			try:
				if element.CurrentIsOffscreen:
					continue
				kind = TYPES.get(element.CurrentControlType, "?")
				if kind == "Text" and element.CurrentName:
					pieces.append(flat(element.CurrentName))
				elif kind == "ProgressBar":
					pieces.append(f"[bar {value_of(element)}]")
				elif kind == "Button" and element.CurrentName not in SKIPPED_BUTTONS and element.CurrentName not in ("Cancel",):
					pieces.append(f"[button '{plain(element.CurrentName)}'" + ("" if element.CurrentIsEnabled else ", unavailable") + "]")
			except comtypes.COMError:
				pass
		return f"title '{flat(window.CurrentName)}' :: " + " | ".join(pieces)
	return ""


def watch_progress(until, seconds=180, act=None):
	# Writes down each new thing the progress page says until the test is true. act, if given, is called with each new line and may do something once (it returns True when it has).
	seen = []
	acted = False
	deadline = time.time() + seconds
	while time.time() < deadline:
		found = until()
		if found:
			return seen, found
		line = progress_line()
		if line and (not seen or seen[-1] != line):
			seen.append(line)
			note("  " + line)
			if act and not acted:
				acted = bool(act(line))
		time.sleep(0.3)
	raise RuntimeError("timed out watching the progress page")


def stand_in_copy(master, work, name, settings):
	folder = os.path.join(work, name, "gog")
	shutil.copytree(master, folder)
	with open(os.path.join(folder, "standin.ini"), "w", encoding="ascii", newline="\r\n") as target:
		target.write("[standin]\n" + settings)
	return os.path.join(folder, STAND_IN_NAME + ".exe")


def registered():
	# The folder a test setup's install is registered in, or None.
	for view in (winreg.KEY_WOW64_32KEY, winreg.KEY_WOW64_64KEY):
		try:
			with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, TEST_ENTRY, 0, winreg.KEY_READ | view) as key:
				return winreg.QueryValueEx(key, "InstallLocation")[0].rstrip("\\")
		except OSError:
			pass
	return None


def remove_mod(game):
	uninstaller = os.path.join(game, "scripts", "fear_access_uninstall", "unins000.exe")
	if os.path.isfile(uninstaller):
		code = subprocess.run([uninstaller] + SILENT, timeout=120).returncode
		deadline = time.time() + 15
		while os.path.exists(uninstaller) and time.time() < deadline:
			time.sleep(0.25)
		note(f"the mod's uninstaller, run without questions, ended with {code}")


def run_install(setup, pristine, work):
	note("=== A. The mod into a stand-in game folder, then the uninstaller")
	game = os.path.join(work, "wizard_game")
	shutil.copytree(pristine, game)
	process = start([setup, f"/DIR={game}", f"/LOG={os.path.join(work, 'wizard_install.log')}"])
	snapshot("welcome page")
	expect("will be installed" in all_text(), "the welcome page doesn't say what will happen to the mod")
	choose(NEXT)
	snapshot("information page")
	choose(NEXT)
	snapshot("folder page")
	expect("was not found" not in all_text(), "the page that offers to install the game was shown although the folder has the game")
	choose(NEXT)
	snapshot("ready page")
	choose(INSTALL)
	wait_for("the last page", lambda: find_button(FINISH), 90)
	time.sleep(0.5)
	snapshot("last page")
	choose(FINISH)
	note(f"setup ended with {process.wait(timeout=60)}")
	present = [name for name in ("fear_access.asi", "fear_access_speech.exe", "prism.dll", "fear_access_readme.txt") if os.path.isfile(os.path.join(game, "scripts", name))]
	note(f"in the stand-in's scripts folder afterwards: {', '.join(present)}")
	expect(len(present) == 4, "the mod's files aren't all in the stand-in game")

	# A second start on the same folder: the welcome page must say the same build is there.
	process = start([setup, f"/DIR={game}", f"/LOG={os.path.join(work, 'wizard_again.log')}"])
	snapshot("welcome page, the mod already there")
	expect("This same build" in all_text(), "the welcome page doesn't say this same build is already there")
	leave(process)

	uninstaller = os.path.join(game, "scripts", "fear_access_uninstall", "unins000.exe")
	process = subprocess.Popen([uninstaller])
	started.append(process)
	wait_for("the uninstaller's question", lambda: find_button(YES))
	snapshot("uninstaller, question")
	choose(YES)
	wait_for("the uninstaller's last message", lambda: find_button(["OK"]), 90)
	snapshot("uninstaller, done")
	choose(["OK"])
	try:
		note(f"uninstaller ended with {process.wait(timeout=60)}")
	except subprocess.TimeoutExpired:
		note("the uninstaller's first process was still there after a minute")
	time.sleep(3.0)
	note(f"in the stand-in game folder after the uninstall: {', '.join(sorted(os.listdir(game)))}")
	with open(os.path.join(game, "Default.archcfg"), "rb") as now, open(os.path.join(pristine, "Default.archcfg"), "rb") as before:
		expect(now.read() == before.read(), "Default.archcfg isn't the pristine one again after the uninstall")


def run_found_folder(setup, work):
	note()
	note("=== B. No folder given: which folder the wizard shows by itself. Then Cancel.")
	process = start([setup, f"/LOG={os.path.join(work, 'wizard_found.log')}"])
	snapshot("welcome page")
	choose(NEXT)
	choose(NEXT)
	snapshot("the page after the information page")

	# From here only Cancel: if the game is installed, this page holds the real game's folder.
	leave(process)


def run_refusal(setup, work):
	note()
	note("=== C. A folder with no game in it, and \"the game is already installed\" chosen")
	empty = os.path.join(work, "wizard_no_game")
	os.makedirs(empty)
	nothing_near = os.path.join(work, "wizard_no_game_setup")
	os.makedirs(nothing_near)

	# Started from a folder with no setup of GOG's near it. Downloads is still looked at, so the page may name a file found there.
	alone = os.path.join(nothing_near, os.path.basename(setup))
	shutil.copyfile(setup, alone)
	process = start([alone, f"/DIR={empty}", f"/LOG={os.path.join(work, 'wizard_refusal.log')}"])
	snapshot("welcome page")
	expect("did not find the game" in all_text(), "the welcome page doesn't say the game wasn't found")
	choose(NEXT)
	choose(NEXT)
	snapshot("the offer page")
	expect("F.E.A.R. was not found" in all_text(), "the page that offers to install the game wasn't shown")
	choose_radio("The game is already installed")
	choose(NEXT)
	snapshot("folder page")
	choose(NEXT)
	wait_for("the refusal", lambda: find_button(["OK"]))
	snapshot("refusal")
	expect("There is no FEAR.exe" in all_text(), "the refusal doesn't say there is no FEAR.exe")
	choose(["OK"])
	leave(process)
	expect(os.listdir(empty) == [], "the folder with no game isn't empty any more")


def run_game_install(setup, master, work):
	note()
	note("=== D. No game on the \"computer\": the game from the stand-in for GOG's setup, then the mod")
	stand_in = stand_in_copy(master, work, "wizard_game_install", "delay=2500\nlinger=4000\n")
	game = os.path.join(work, "wizard_game_install", "new game")

	# Started from beside the stand-in, so the wizard has to find it by itself.
	beside = os.path.join(os.path.dirname(stand_in), os.path.basename(setup))
	shutil.copyfile(setup, beside)
	process = start([beside, f"/DIR={game}", "/TESTPACE=150", f"/LOG={os.path.join(work, 'wizard_game_install.log')}"])
	snapshot("welcome page")
	choose(NEXT)
	choose(NEXT)
	snapshot("the offer page")
	expect(os.path.basename(stand_in) in all_text(), "the offer page doesn't name the setup it found beside itself")
	expect(find("Edit", lambda name: name.startswith("GOG's setup file")) is not None, "the box for GOG's setup file has no name of its own, so a screen reader would only say \"edit\"")
	expect(find("RadioButton", lambda name: name.startswith("Install F.E.A.R. from GOG")) is not None, "the offer page has no choice to install the game")
	choose(NEXT)
	snapshot("folder page, for the game's new folder")
	expect("Where should F.E.A.R. be installed" in all_text(), "the folder page doesn't ask where the game should go")
	choose(NEXT)
	snapshot("ready page")
	expect("First, the game" in all_text() and "Then the mod" in all_text(), "the ready page doesn't list the game and then the mod")
	expect("Setup is ready to install F.E.A.R., and then put" in all_text() and "into your copy of F.E.A.R." not in all_text(), "the ready page speaks of a copy of F.E.A.R. that isn't there yet")
	choose(INSTALL)
	note("--- the progress page, each new thing it says:")
	seen, _found = watch_progress(lambda: find_button(FINISH), 240)
	joined = "\n".join(seen)
	expect("Checking GOG's setup files:" in joined and "percent, checking GOG's setup files" in joined, "the progress page never said it was checking GOG's files, in its text and in the window's title")
	expect("percent checked)" in joined, "the Stop button's name never carried how much was checked")
	expect("Installing F.E.A.R.:" in joined and "percent, installing F.E.A.R." in joined, "the progress page never said how far the install was, in its text and in the window's title")
	expect("button 'Stop (" in joined and "percent installed)" in joined, "the Stop button's name never carried the percent")
	expect("finishing" in joined, "the progress page never said GOG's setup was at its last steps")
	time.sleep(0.5)
	snapshot("last page")
	expect("F.E.A.R. is installed in" in all_text(), "the last page doesn't say the game was installed")
	expect("Start the game with FEAR.exe in that folder." in all_text(), "the last page speaks of shortcuts, and the stand-in makes none")
	choose(FINISH)
	note(f"setup ended with {process.wait(timeout=60)}")
	expect(os.path.isfile(os.path.join(game, "FEAR.exe")) and os.path.isfile(os.path.join(game, "scripts", "fear_access.asi")) and not os.path.exists(os.path.join(game, MARK)), "the game and the mod aren't both in the new folder, or the folder is still marked unfinished")
	remove_mod(game)


def run_stop(setup, master, work):
	note()
	note("=== E. The same, stopped half way with the Stop button")
	stand_in = stand_in_copy(master, work, "wizard_stop", "delay=9000\n")
	game = os.path.join(work, "wizard_stop", "new game")
	process = start([setup, f"/DIR={game}", f"/GOGSETUP={stand_in}", f"/LOG={os.path.join(work, 'wizard_stop.log')}"])
	choose(NEXT)
	choose(NEXT)
	choose(NEXT)
	choose(NEXT)
	choose(INSTALL)
	note("--- the progress page, each new thing it says:")

	def press_stop(line):
		if "Installing F.E.A.R.:" not in line or not os.path.isfile(os.path.join(game, "filler1.bin")):
			return False
		invoke(wait_for("the Stop button", lambda: find("Button", lambda name: name.startswith("Stop"))))
		return True
	watch_progress(lambda: find_button(YES), 120, press_stop)
	snapshot("the question after Stop")
	expect("Stop installing the game?" in all_text(), "choosing Stop didn't ask whether to stop")
	choose(YES)
	wait_for("the page that says it was stopped", lambda: "was stopped" in all_text(), 90)
	time.sleep(0.5)
	snapshot("after the stop")
	expect("What it had copied was removed" in all_text(), "the page after the stop doesn't say the copied files were removed")
	expect(not os.path.exists(game), "the game's folder is still there after the stop")
	listed = subprocess.run(["tasklist", "/FO", "CSV", "/NH"], capture_output=True).stdout.decode("mbcs", "replace").lower()
	expect(STAND_IN_NAME not in listed, "the stand-in is still running after the stop")
	leave(process)


def run_question(setup, master, work):
	note()
	note("=== F. The stand-in puts a question on the screen")
	stand_in = stand_in_copy(master, work, "wizard_question", "window=1\ndelay=500\n")
	game = os.path.join(work, "wizard_question", "new game")
	process = start([setup, f"/DIR={game}", f"/GOGSETUP={stand_in}", f"/LOG={os.path.join(work, 'wizard_question.log')}"])
	choose(NEXT)
	choose(NEXT)
	choose(NEXT)
	choose(NEXT)
	choose(INSTALL)
	note("--- the progress page, each new thing it says:")
	seen, _found = watch_progress(lambda: "has put a window on the screen" in progress_line(), 120)
	snapshot("the wizard while the stand-in's question is open")
	expect("A question from the stand-in" in progress_line() and "asking something" in progress_line(), "the wizard doesn't say what the question is, or the Stop button's name doesn't say something is being asked")

	# Answer the stand-in's own box, as a person would after Alt+Tab.
	choose(YES)
	watch_progress(lambda: find_button(FINISH), 240)
	choose(FINISH)
	note(f"setup ended with {process.wait(timeout=60)}")
	expect(os.path.isfile(os.path.join(game, "FEAR.exe")), "the game wasn't installed after the question was answered")
	remove_mod(game)


def run_late_stop(setup, master, work):
	note()
	note("=== G. Stop chosen while the stand-in is at its last steps")
	stand_in = stand_in_copy(master, work, "wizard_late_stop", "delay=300\nlinger=15000\n")
	game = os.path.join(work, "wizard_late_stop", "new game")
	process = start([setup, f"/DIR={game}", f"/GOGSETUP={stand_in}", f"/LOG={os.path.join(work, 'wizard_late_stop.log')}"])
	choose(NEXT)
	choose(NEXT)
	choose(NEXT)
	choose(NEXT)
	choose(INSTALL)
	note("--- the progress page, each new thing it says:")

	def press_stop(line):
		if "finishing" not in line:
			return False
		invoke(wait_for("the Stop button", lambda: find("Button", lambda name: name.startswith("Stop"))))
		return True
	watch_progress(lambda: find_button(["OK"]), 120, press_stop)
	snapshot("the answer to Stop at the last steps")
	expect("can't be stopped half way" in all_text(), "Stop at the last steps wasn't refused with a reason")
	choose(["OK"])
	watch_progress(lambda: find_button(FINISH), 240)
	choose(FINISH)
	note(f"setup ended with {process.wait(timeout=60)}")
	expect(os.path.isfile(os.path.join(game, "FEAR.exe")) and not os.path.exists(os.path.join(game, MARK)), "the game isn't whole after a Stop that was refused")
	remove_mod(game)


def run_stop_while_checking(setup, master, work):
	note()
	note("=== H. Stopped while GOG's files are still being checked")
	stand_in = stand_in_copy(master, work, "wizard_stop_checking", "delay=300\n")
	game = os.path.join(work, "wizard_stop_checking", "new game")
	process = start([setup, f"/DIR={game}", f"/GOGSETUP={stand_in}", "/TESTPACE=500", f"/LOG={os.path.join(work, 'wizard_stop_checking.log')}"])
	choose(NEXT)
	choose(NEXT)
	choose(NEXT)
	choose(NEXT)
	choose(INSTALL)
	note("--- the progress page, each new thing it says:")

	def press_stop(line):
		if "Checking GOG's setup files:" not in line:
			return False
		invoke(wait_for("the Stop button", lambda: find("Button", lambda name: name.startswith("Stop"))))
		return True
	watch_progress(lambda: find_button(YES), 120, press_stop)
	snapshot("the question after Stop")
	expect("Stop checking GOG's setup files?" in all_text(), "choosing Stop while the files were checked didn't ask whether to stop")
	choose(YES)
	wait_for("the page that says it was stopped", lambda: "You stopped Setup while it was checking" in all_text(), 90)
	time.sleep(0.5)
	snapshot("after the stop")
	expect("Nothing was installed" in all_text(), "the page after the stop doesn't say nothing was installed")
	expect(not os.path.exists(game), "a folder for the game was made although the stop came before anything was run")
	expect(not os.path.exists(os.path.join(os.path.dirname(stand_in), "standin_ran.txt")), "the stand-in was run although the stop came while its files were checked")
	leave(process)


def wizards():
	return [window for window in top_windows() if window.CurrentClassName == "TWizardForm"]


def run_fetch(setup, pristine, updates, server, work):
	note()
	note("=== I. A newer build is on \"GitHub\": the wizard fetches it, and the newer setup takes over")
	game = os.path.join(work, "wizard_fetch")
	shutil.copytree(pristine, game)

	# In place of the game, a program that writes down that it was started (tools/test_installer.py made it).
	shutil.copyfile(os.path.join(updates, "a game in a folder with spaces", "FEAR.exe"), os.path.join(game, "FEAR.exe"))
	process = start([setup, f"/DIR={game}", "/TESTURL=" + server.address("slow-400/newer/"), f"/LOG={os.path.join(work, 'wizard_fetch.log')}"])
	snapshot("the page while the newer setup is fetched")
	text = all_text()
	expect("A newer build" in text and "Setup is fetching it" in text, "the page that fetches the newer setup doesn't say what it is doing")
	expect(find("Button", lambda name: name.startswith("Stop")) is not None, "the page that fetches the newer setup has no Stop button")
	expect(any(TYPES.get(element.CurrentControlType) == "ProgressBar" for window in wizards() for _depth, element in descendants(window)), "the page that fetches the newer setup has no progress bar")
	wait_for("the newer setup's welcome page", lambda: "Setup fetched it from GitHub just now" in all_text(), 60)
	try:
		wait_for("the first setup's window to go", lambda: len(wizards()) == 1, 10)
	except RuntimeError:
		expect(False, "the first setup's window is still there beside the newer one's")
	snapshot("the newer setup's welcome page")
	expect("will be installed" in all_text(), "the newer setup's welcome page doesn't say what will happen to the mod")
	choose(NEXT)
	choose(NEXT)
	expect(game.lower() in all_text().lower(), "the newer setup doesn't show the folder the first one was given")
	choose(NEXT)
	choose(INSTALL)
	wait_for("the last page", lambda: find_button(FINISH), 90)
	time.sleep(0.5)
	expect(tick("Start F.E.A.R."), "the box that starts the game can't be ticked on the newer setup's last page")
	snapshot("the newer setup's last page, the box that starts the game ticked")
	choose(FINISH)
	code = process.wait(timeout=60)
	note(f"the first setup ended with {code}")
	expect(code == 0, "the first setup didn't end with the newer one's exit code")
	said = os.path.join(game, "started.txt")
	try:
		wait_for("the game to be started", lambda: os.path.isfile(said), 15)
		note("the game was started")
	except RuntimeError:
		expect(False, "the game wasn't started although its box was ticked on the newer setup's last page")
	expect(os.path.isfile(os.path.join(game, "scripts", "fear_access.asi")), "the newer setup didn't install the mod")
	remove_mod(game)


def run_fetch_not_done(setup, pristine, server, work):
	game = os.path.join(work, "wizard_fetch_not_done")
	shutil.copytree(pristine, game)
	note()
	note("=== J. The fetching stopped with its Stop button")
	process = start([setup, f"/DIR={game}", "/TESTURL=" + server.address("slow-100/newer/"), f"/LOG={os.path.join(work, 'wizard_fetch_stopped.log')}"])
	invoke(wait_for("the Stop button", lambda: find("Button", lambda name: name.startswith("Stop"))))
	wait_for("the question after Stop", lambda: find_button(YES))
	snapshot("the question after Stop")
	choose(YES)
	wait_for("the welcome page", lambda: "but Setup couldn't fetch it" in all_text(), 30)
	snapshot("the welcome page after the stop")
	expect("(it was stopped), so it goes on with the one it carries" in all_text(), "the welcome page doesn't say that the fetching was stopped")
	leave(process)

	note()
	note("=== K. The fetching breaks off half way")
	process = start([setup, f"/DIR={game}", "/TESTURL=" + server.address("cut/newer/"), f"/LOG={os.path.join(work, 'wizard_fetch_cut.log')}"])
	wait_for("the welcome page", lambda: "but Setup couldn't fetch it" in all_text(), 60)
	snapshot("the welcome page after the fetching broke off")
	expect(find_button(NEXT) is not None, "the wizard can't go on after the fetching broke off")
	leave(process)

	note()
	note("=== L. The build on \"GitHub\" is this one")
	process = start([setup, f"/DIR={game}", "/TESTURL=" + server.address("same/"), f"/LOG={os.path.join(work, 'wizard_same.log')}"])
	snapshot("welcome page")
	expect("This is the newest build. Setup asked GitHub just now." in all_text(), "the welcome page doesn't say that this is the newest build")
	leave(process)


def main(arguments):
	global report
	if len(arguments) not in (5, 6):
		print("Usage: walk_wizard.py <report file> <test setup exe> <stand-in game folder> <folder of the stand-in for GOG's setup> <work folder> [folder of the update tests]")
		return 2
	report = open(arguments[0], "w", encoding="utf-8")
	setup, pristine, master, work = (os.path.abspath(argument) for argument in arguments[1:5])
	updates = os.path.abspath(arguments[5]) if len(arguments) == 6 else None
	if not os.path.basename(setup).lower().endswith("_test.exe"):
		note("STOPPED: this walk installs and uninstalls, so it only takes a test setup (make_installer.py --test).")
		return 2
	os.makedirs(work, exist_ok=True)
	try:
		run_install(setup, pristine, work)
		run_found_folder(setup, work)
		run_refusal(setup, work)
		run_game_install(setup, master, work)
		run_stop(setup, master, work)
		run_question(setup, master, work)
		run_late_stop(setup, master, work)
		run_stop_while_checking(setup, master, work)
		if updates:
			server = newest.StandInServer(os.path.join(updates, "served"))
			run_fetch(setup, pristine, updates, server, work)
			run_fetch_not_done(setup, pristine, server, work)
			server.close()
		else:
			note()
			note("Runs I to L are left out: the folder of the update tests wasn't given.")
		note()
		note(f"DONE. {len(problems)} things were not as expected.")
		for problem in problems:
			note(f"NOT AS EXPECTED: {problem}")
	except Exception:  # noqa: BLE001
		problems.append("the walk stopped before its end")
		note("STOPPED: " + traceback.format_exc())
		try:
			snapshot("where it stopped")
		except Exception:  # noqa: BLE001
			pass
	finally:
		for process in started:
			if process.poll() is None:
				subprocess.run(["taskkill", "/F", "/T", "/PID", str(process.pid)], capture_output=True)
		for image in (os.path.basename(setup).replace(".exe", ".tmp"), STAND_IN_NAME + ".tmp", STAND_IN_NAME + ".exe", HELPER):
			subprocess.run(["taskkill", "/F", "/IM", image], capture_output=True)

		# A walk that stopped half way mustn't leave its install in Windows' list of apps.
		left = registered()
		if left and os.path.abspath(left).lower().startswith(work.lower()):
			time.sleep(1.0)
			remove_mod(left)
			note(f"An install in {left} was still registered when the walk ended; it was uninstalled, and Windows' list now has: {registered()}")
		elif left:
			note(f"NOT AS EXPECTED: a test setup's install is registered in {left}, which isn't this walk's folder; it was left alone.")
	return 1 if problems else 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
