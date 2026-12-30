# The mod's settings in the game's Options

Goal (native first, CLAUDE.md): the mod's settings live in the game's own Options, built from the game's own controls, so they look, sound and move like the game's. This is the research that src/plugin/options.c was built from (November 2026), and it was checked in patch 1.08's GameClient.dll unless listed as SDK only at the end. Addresses are RVAs; tools/gen_build_header.py checks the ones the plugin uses. The page has worked in the game since December 2026: it opens from Options, its rows read, and its settings are kept.

## How it is done: an Accessibility page opened from the Options screen

Adding rows to an existing page doesn't fit: the Game options page is full (the next row would start at 386, past its frame) and the Sound page has about three free rows, over the EAX logo. The Options screen has room for a seventh item (y 342 to 364, from the English layout database in FEARL_8, 640 by 480 units, no scrolling). A new page on the base layout holds 7 rows (9 or 11 if it's initialised with screen 16's or 17's layout and its id then set to 39).

The recipe, all inside the existing OnFocus hook (slot 8), the first time Options gains focus, before the game's own OnFocus (game thread, screen manager ready, selection still 0xFFFF):

1. The page: the screen manager is at Options + 0xC. Allocate 0x1C0 bytes with the game's operator new (0x16BE1A, cdecl), run CBaseScreen's constructor (0x9930) and Init (0x7E60) with id 39, then CreateTitle with a wide string (0x6430).
2. Its settings: for each, CreateToggle (0x7C20), CreateSlider (0x7CA0) or CreateCycle (0x7BB0), then AddControl (0xA2D0), bound to the plugin's own variables. Then CBaseScreen::Build (0xA400) and UseBack(1, 1, 0) (0xA380) so the shared button reads OK, as on the other Options pages.
3. Register it: check GetScreenFromID(39) is NULL and the list's last ([manager + 0x6C]) is below its end ([manager + 0x70]), write the page at last and add 4. (If the list were full, hook slot 27 instead.)
4. The Options item: check the last control is the shared Back button (manager + 0x74) and take it off with RemoveControl(back, 0) (0x8760); set the next-item position (+0x114, +0x118) from the Weapons item's rectangle (x at +0x18, y from its bottom at +0x24 plus the item spacing at +0xE4); CreateTextItem with a wide string (0x6B90) and command 2 (CMD_CONTINUE), AddControl, UseBack(1, 1, 0). Write 39 into Options + 0x14 (the continue screen): Enter then opens the page with no command hook.
5. Loading and saving: in the page's slot 8 hook, on gaining focus call UpdateData(0) (0x8590) before the game's OnFocus; on losing it, UpdateData(1), write the mod's settings file, then the game's OnFocus. That's where the game saves its own profile.
6. Each setting's help line: patch slot 25 (GetHelpString) of CBaseScreen's vtable (0x170B24) and fill the buffer for the mod's help ids. Nothing else uses that vtable (written only at 0x993F, the constructor, and 0xA07E, the destructor). For a live preview while a value changes, patch slots 29 and 30 as the Sound page does.

The page keeps CBaseScreen's vtable, so the menu reader's hooks already read it, and its title is its name.

## Screens

- The screen manager is at g_pInterfaceMgr + 0x5418 (0x7F20). Its Init (0xDF8D0) reserves exactly 39 entries (push 0x27 into the list at +0x64, reserve at 0xDF300) and creates ids 1 to 38 (0xDF6D0); its jump table skips 10, 33 and 36, so 35 screens exist and 4 slots are free.
- Screens are built the first time they're shown: SwitchToScreen (0xDE830) checks the built flag (+5), calls Build (slot 4, +0x10), then OnFocus(true). SetCurrentScreen (0xDE120) and PreviousScreen (0xDE0F0) find screens through the virtual GetScreenFromID (+0x6C), which matches the id at +0x10.
- CMD_CONTINUE: CBaseScreen::OnCommand (0x69D9) reads the continue screen at +0x14 and switches to it (+0x44). Options' own commands 28 and 33 to 37 open screens 22, 15, 16, 21, 17 and 18 (0xE1128).
- Id 39 is "GenericScreen" in the name table (0x1A0DF0) and has no layout record, so it falls back to BaseScreen (0x88DE2). Ids 10, 33 and 36 are used by game code; ids from 40 read past the name table.

## Controls

- The Create helpers are thiscall and clean their own stack (ret 0x44, 0x50, 0x74, 0x4C): a wide string, the create struct by value, an int bFixed, a font (NULL) and a height (0). The Add* helpers are inlined into each screen.
- Create structs: the base (0x34 bytes) has the command id at 0, the help id at 4, the rectangle at 0x14, glow fields at 0x24. A cycle adds its header width (0x34) and a uint8 value pointer (0x38); a toggle a bool value pointer (0x3C). A slider (0x64 bytes): two texture handles at 0x34 and 0x38 that must be zero (the callee releases them), bar offset 0x3C, min 0x44, max 0x48, step 0x4C, int value pointer 0x50, display width 0x54, numeric display 0x58, text callback 0x5C. A rectangle at (0, 0) is placed at the next-item position, its maximum taken as the size.
- UpdateData (0x8590) calls each control's slot 42 (+0xA8): a toggle writes its state (+0x13C) through its pointer (+0x140), a slider its position (+0x180) through +0x174, a cycle its index (+0x120) through +0x124. CBaseScreen's own OnFocus never calls UpdateData. The Game page's OnFocus (0xD8350) does UpdateData(1), saves the profile (0xC6E60), then calls the base OnFocus; the Sound page also saves on every Left, Right, Enter or click.
- Help line: a control keeps its help id by pointer (control + 8, so it must stay static); GetHelpString (slot 25, 256 wide characters) writes the text into a shared string at manager + 0x160. The menu reader doesn't speak it yet.
- Text: wide strings are copied into the control; the char* versions only add LoadString (0x1B04A0, 0x1B04A4, slot 7). An unknown id returns L"[ERROR: Invalid String ID]" (StringEditRuntime 1.08.282, 0x197E); never pass made-up ids to the char* versions.

## Risks

- Term empties each page with RemoveAll(1) (0x91C0), deleting every control, and the screen manager's Term deletes every screen in its list with the game's free (0x16BE9C): make controls only through the game's Create calls and the page only with its operator new (0x16BE1A).
- The Back button is one control every page shares and relabels (OK or Back); that's the game's own behaviour.
- Zig's clang has to pass these by-value structs to thiscall functions as MSVC does. It does for the page as it is built: every row is made and works in the game.

## SDK only, not proven in the DLL

Nothing else writes the continue screen; screens are built once; the screen manager's Init and Term run once; leaving the menus sends OnFocus(false); the Game and Sound Builds reset the next-item position after their frames; the layout numbers are data from the English database; whether gui.c reads CLTGUIToggle controls.
