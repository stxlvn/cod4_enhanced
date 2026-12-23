"""Build cod4coop/ui_raw from IW3SP-MOD's menu sources: the main menu with the co-op buttons, plus the include files our menus use.

    python -I tools/menus/gen_main_text.py

Run from the mod folder (local/cod4/mod). CoopMenus.cpp loads cod4coop/ui_raw/ui/coop_menus.txt at run time with the game's text
menu parser; a menu of ours that has the name of a loaded one replaces it. coop_main_text.menu is IW3SP-MOD's main_text menuDef
(iw3sp_mod_ff_src/raw/ui/main.menu, with its header of defines) with MW2 Enhanced's two co-op buttons as a group of their own
after the campaign group (MW2 has them on its Campaign page under Mission Select): "Two-player online" (the host's popup),
"Join a game" (its text shows the search; the list popup opens after it) and "Split screen" (the same popup, then its lobby).
IW3SP-MOD's first button, "Check for updates", is left out: it updates IW3SP-MOD itself, and the mod has its own check on its
About page. So IW3SP-MOD's buttons 2 to 5 are items 1 to 4, ours are items 5 to 7, the buttons after them move down two places,
a third separator closes our group, and the list starts higher (CHOICE_Y_START) so that its last row ends above the
background's bright strip.
The #define lines that main.menu has between its menus (LOCAL_ARCADE_RESET) are carried over with the menu: without it the name
stayed in every script as an unknown command, which also swallowed the command after it, so the open script's first
"savegameshow resume" never ran and a profile without a last save had Resume drawn over New game.
coop_main_lockout.menu is IW3SP-MOD's main_lockout menuDef (the "Press START" screen the game opens first) with ENHANCED under
its logo, as in the main menu, and with its one button redone for the keyboard:
- the text names the device: "Press ENTER" for the keyboard, the game's "Press START" while a gamepad is in use, both while a
  gamepad is plugged in and the keyboard or the mouse was used last;
- the keys are the menu's own. IW3SP-MOD has them on the button, and an item's keys work only while the item has the focus:
  the open script gives it, the first mouse move off the text takes it away (Menu_HandleMouseMove), and Enter did nothing
  after that. A gamepad's START and A reach menus as Enter (Gamepad.cpp, controllerMenuKeyMappings);
- the open script no longer calls IW3SP-MOD's update check, which this mod does not have (an "unknown UI script" line in
  the console log at every start), and does not ask for the focus.
Re-run after an IW3SP-MOD update of main.menu.
"""
import os
import re
import shutil

SRC = "iw3sp_mod_ff_src/raw"
OUT = "cod4coop/ui_raw"
INCLUDES = [
    "ui/menudef.h", "ui/menudefinition.h", "ui_mp/common_macro.inc", "ui_mp/menustyle.inc", "ui/choices_setup_common.menu",
    "ui/blurredbg.inc", "ui/bg.inc", "ui_mp/info_box.inc", "ui/safearea.menu", "ui_mp/popupstyle.inc",
    "ui/choices_setup_popmenu.menu", "ui_mp/navcontrols.inc",
]
DROP = "@IW3SP_MOD_LOC_MENU_CHECK_FOR_UPDATE"  # IW3SP-MOD's button 1, left out; the buttons after it move up one place
FIRST = 6  # IW3SP-MOD's buttons from this one on (Stats, Controls, Options, ...) move down by our three buttons as well
SHIFT = 3
COOP_BUTTONS = [
    '\t\t// co-op (cod4coop, tools/menus/gen_main_text.py): MW2 Enhanced\'s "Two-player online" and "Join a game"\r\n',
    '\t\tCHOICE_BUTTON_VIS( 5, "@COOP_MENU_ONLINE", uiScript coop_lobby_hostmenu; LOCAL_ARCADE_RESET, '
    'when( !localvarBool( ui_hideBack ) ); )\r\n',
    '\t\tCHOICE_BUTTON_VIS( 6, dvarString( ui_coop_join_line ), uiScript coop_lobby_find; LOCAL_ARCADE_RESET, '
    'when( !localvarBool( ui_hideBack ) ); )\r\n',
    '\t\tCHOICE_BUTTON_VIS( 7, "@COOP_MENU_SPLIT", uiScript coop_lobby_splitmenu; LOCAL_ARCADE_RESET, '
    'when( !localvarBool( ui_hideBack ) ); )\r\n',
    '\t\tCHOICE_SEPARATOR_VIS( CHOICE_SEP_2, when( !localvarBool( ui_hideBack ) ); )\r\n',
]
# MW2 Enhanced's "About the mod" (its page: ui/coop_about.menu), a button of the same look left of IW3SP-MOD's Changelog at the
# bottom right (the list on the left is full: one more row would cross the background's bright strip)
ABOUT_BUTTON = [
    '\t\t// About the mod (cod4coop, tools/menus/gen_main_text.py): MW2 Enhanced\'s page, left of Changelog\r\n',
    '\t\titemDef\r\n', '\t\t{\r\n',
    '\t\t\tname \t\t\tcoopAboutButton\r\n',
    '\t\t\ttext \t\t\t"@COOP_MENU_ABOUT"\r\n',
    '\t\t\ttype \t\t\tITEM_TYPE_BUTTON\r\n',
    '\t\t\ttextfont \t\tUI_FONT_NORMAL\r\n',
    '\t\t\tstyle \t\t\tWINDOW_STYLE_FILLED\r\n',
    '\t\t\ttextstyle \t\tITEM_TEXTSTYLE_SHADOWED\r\n',
    '\t\t\trect \t\t\t-250 -40 110 20 HORIZONTAL_ALIGN_RIGHT VERTICAL_ALIGN_BOTTOM\r\n',
    '\t\t\ttextalign \t\tITEM_ALIGN_CENTER\r\n',
    '\t\t\ttextscale \t\t0.33\r\n',
    '\t\t\ttextaligny \t\t15\r\n',
    '\t\t\tforecolor\t\tCHOICE_TEXTCOLOR\r\n',
    '\t\t\tvisible \t\twhen( !localvarBool( ui_hideBack ) )\r\n',
    '\t\t\tmouseEnter \t\t{ play "mouse_over"; }\r\n',
    '\t\t\taction \t\t\t{ play "mouse_click"; open coop_about; }\r\n',
    '\t\t}\r\n', '\r\n',
]
# ENHANCED as the logo's third line (MW2 Enhanced's main menu has it): an item of the logo's width under the logo. The picture is
# cod4coop/logo-enhanced.tga (tools/logo/make_logo_word.py), 512 x 64 on the logo's rows 108..171; the logo's 128 rows are 64
# units tall here, so the item starts 54 units under the logo's top and is 32 tall. CoopLogo.cpp gives the item its picture and
# sets ui_coop_logo while the picture is there; until then the item is not drawn.
LOGO_RECT = "328 54 256 64"
LOGO_WORD = [
    '\t\t// ENHANCED under the logo (cod4coop, tools/menus/gen_main_text.py): the picture comes from CoopLogo.cpp\r\n',
    '\t\titemDef\r\n', '\t\t{\r\n',
    '\t\t\tname\t\t\tcoop_logo_enhanced\r\n',
    '\t\t\trect\t\t\t328 108 256 32\r\n',
    '\t\t\torigin\t\t\t0 0\r\n',
    '\t\t\tstyle\t\t\tWINDOW_STYLE_SHADER\r\n',
    '\t\t\tbackground\t\t"white"\r\n',
    '\t\t\tdecoration\r\n',
    '\t\t\tvisible\t\t\twhen( !localVarBool( ui_hideBack ) && dvarBool( ui_coop_logo ) );\r\n',
    '\t\t}\r\n', '\r\n',
]
# the same line under the "Press START" screen's logo, which is drawn at twice the size (512 x 128 units from -310 -120)
LOCK_LOGO_RECT = "-310 -120 512 128 HORIZONTAL_ALIGN_CENTER VERTICAL_ALIGN_CENTER"
LOCK_WORD = [
    '\t\t// ENHANCED under the logo (cod4coop, tools/menus/gen_main_text.py): the picture comes from CoopLogo.cpp\r\n',
    '\t\titemDef\r\n', '\t\t{\r\n',
    '\t\t\tname\t\t\tcoop_logo_enhanced\r\n',
    '\t\t\trect\t\t\t-310 -12 512 64 HORIZONTAL_ALIGN_CENTER VERTICAL_ALIGN_CENTER\r\n',
    '\t\t\torigin\t\t\t0 0\r\n',
    '\t\t\tstyle\t\t\tWINDOW_STYLE_SHADER\r\n',
    '\t\t\tbackground\t\t"white"\r\n',
    '\t\t\tdecoration\r\n',
    '\t\t\tvisible\t\t\twhen( dvarBool( ui_coop_logo ) );\r\n',
    '\t\t}\r\n', '\r\n',
]
# the "Press START" screen's button, one per device (name, text, the rect's x and width, when it is shown).
# No "!( a && b )" here: the game's expression parser drops the "(" that follows a "!", so only a is negated
# (tools/qa/check_menus.py reports it).
LOCK_BUTTONS = [
    ("sp", "@MENU_PRESS_START", -100, 200, "dvarBool( gpad_in_use )"),
    ("sp_both", "@COOP_PRESS_ENTER_OR_START", -160, 320,
     "dvarBool( gpad_in_use ) == 0 && dvarBool( gpad_enabled ) && dvarBool( gpad_present )"),
    ("sp_enter", "@COOP_PRESS_ENTER", -100, 200,
     "dvarBool( gpad_in_use ) == 0 && ( dvarBool( gpad_enabled ) == 0 || dvarBool( gpad_present ) == 0 )"),
]
# the keys that pass the screen: BUTTON_START and Enter as in IW3SP-MOD, the numeric pad's Enter and Space
LOCK_KEYS = [("BUTTON_START", ""), ("13", "K_ENTER; a gamepad's START and A come as this"), ("191", "K_KP_ENTER"), ("32", "K_SPACE")]
LOCK_DROP = ["setfocus sp;", "uiScript check_avaliable_updates;"]
Y_START = 90  # IW3SP-MOD's PC value; our list has two rows and one separator more (2 * 24 + 10), so it starts that much higher
Y_START_NEW = 22  # (the last row, Quit, is at 22 + 14 * 24 + 3 * 10 = 388: ten above IW3SP-MOD's own 90 + 12 * 24 + 2 * 10, where
                  # the Russian text's lower edge touched the background's bright strip)


def menu_block(lines, name):
    """The lines of the menuDef of that name: from its "menuDef" line to the "}" that closes it (brace depth back to 0)."""
    name_line = next(i for i, l in enumerate(lines) if re.match(r"\s*name\s+%s\s*$" % name, l))
    start = max(i for i in range(name_line) if lines[i].strip() == "menuDef")
    depth = 0
    for i in range(start, len(lines)):
        code = lines[i].split("//")[0]
        depth += code.count("{") - code.count("}")
        if i > start and depth == 0 and "}" in code:
            return start, i
    raise AssertionError("menuDef %s is not closed" % name)


def add_word(block, rect, word):
    """The ENHANCED item after the logo's itemDef (the one with the logo_cod2 background at that rect)."""
    lg = next(i for i, l in enumerate(block) if re.match(r'\s*background\s+"logo_cod2"\s*$', l))
    first = max(i for i in range(lg) if block[i].strip() in ("itemDef", "itemDef\t{", "itemDef {"))
    assert any(re.match(r"\s*rect\s+%s\s*$" % re.escape(rect), l) for l in block[first:lg]), "the logo is not at " + rect
    close = next(i for i in range(lg, len(block)) if block[i].strip() == "}")
    block[close + 1:close + 1] = ["\r\n"] + word[:-1]


def redo_lockout(lock):
    """The "Press START" screen for the keyboard: see the head of this file."""
    # the button: from its "itemDef" line to the "}" that closes it
    name_line = next(i for i, l in enumerate(lock) if re.match(r"\s*name\s+sp\s*$", l))
    first = max(i for i in range(name_line) if lock[i].strip() == "itemDef")
    depth, last = 0, None
    for i in range(first, len(lock)):
        code = lock[i].split("//")[0]
        depth += code.count("{") - code.count("}")
        if i > first and depth == 0 and "}" in code:
            last = i
            break
    item = lock[first:last + 1]
    assert sum(1 for l in item if l.strip().startswith("execkeyint")) == 2, "the button's keys are not the two known ones"
    assert any(re.match(r'\s*text\s+"@MENU_PRESS_START"\s*$', l) for l in item), "the button's text is not MENU_PRESS_START"
    # what the button does: the lines between "action" "{" and its "}", without comment lines
    a = next(i for i, l in enumerate(item) if l.strip() == "action")
    assert item[a + 1].strip() == "{"
    b = next(i for i in range(a + 2, len(item)) if item[i].strip() == "}")
    go = [l.strip() for l in item[a + 2:b] if l.strip() and not l.strip().startswith("//")]
    assert any("open main_text" in l for l in go) and any("close main_lockout" in l for l in go), go
    rect = next(l for l in item if re.match(r"\s*rect\s", l))
    m = re.match(r"\s*rect\s+(-?\d+)\s+(-?\d+)\s+(\d+)\s+(\d+)\s+(HORIZONTAL_ALIGN_CENTER VERTICAL_ALIGN_CENTER)\s*$", rect)
    assert m, rect
    y, h, align = m.group(2), m.group(4), m.group(5)
    keep = [l for l in item if re.match(r"\s*(type|forecolor|textalign)\s", l)]
    assert len(keep) == 3, keep

    buttons = ["\t\t// (cod4coop, tools/menus/gen_main_text.py) the button, one per device; the keys are the menu's (above)\r\n"]
    for name, text, x, w, when in LOCK_BUTTONS:
        buttons += ["\t\titemDef\r\n", "\t\t{\r\n",
                    "\t\t\tname\t\t\t%s\r\n" % name,
                    '\t\t\ttext\t\t\t"%s"\r\n' % text,
                    "\t\t\trect\t\t\t%d %s %d %s %s\r\n" % (x, y, w, h, align)] + keep + [
                    "\t\t\tvisible\t\t\twhen( %s );\r\n" % when,
                    "\t\t\tonFocus\r\n", "\t\t\t{\r\n", '\t\t\t\tplay "mouse_over";\r\n', "\t\t\t}\r\n",
                    "\t\t\taction\r\n", "\t\t\t{\r\n"] + ["\t\t\t\t%s\r\n" % l for l in go] + ["\t\t\t}\r\n",
                    "\t\t}\r\n"]
    lock[first:last + 1] = buttons

    # the menu's own keys, before its first item (the #include of the background)
    keys = ["\t\t// (cod4coop, tools/menus/gen_main_text.py) the keys that pass the screen, whatever has the focus\r\n"]
    for key, note in LOCK_KEYS:
        keys += ["\t\texecKeyInt %s%s\r\n" % (key, " // " + note if note else ""), "\t\t{\r\n"] + [
                 "\t\t\t%s\r\n" % l for l in go] + ["\t\t}\r\n"]
    inc = next(i for i, l in enumerate(lock) if l.strip().startswith("#include") or l.strip().startswith("itemDef"))
    lock[inc:inc] = keys

    # the open script without the focus and without the update check
    for drop in LOCK_DROP:
        hit = [i for i, l in enumerate(lock[:inc]) if l.strip() == drop]
        assert len(hit) == 1, "the open script has no line " + drop
        del lock[hit[0]]
        inc -= 1


def main():
    for rel in INCLUDES:
        dst = os.path.join(OUT, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(os.path.join(SRC, rel), dst)

    lines = open(os.path.join(SRC, "ui/main.menu"), "rb").read().decode("latin-1").splitlines(keepends=True)
    # header: everything before the file's first "{" line
    first_brace = next(i for i, l in enumerate(lines) if l.strip() == "{")
    header = lines[:first_brace]
    start, end = menu_block(lines, "main_text")
    block = lines[start:end + 1]
    # the #define lines that sit between the file's menus before main_text (brace depth 1), each with its continuation lines:
    # the menu's scripts use them
    between = []
    depth = 0
    i = first_brace
    while i < start:
        code = lines[i].split("//")[0]
        if depth == 1 and re.match(r"\s*#\s*(define|undef)\b", code):
            while True:
                between.append(lines[i])
                if not lines[i].rstrip().endswith("\\"):
                    break
                i += 1
            i += 1
            continue
        depth += code.count("{") - code.count("}")
        i += 1
    assert any("LOCAL_ARCADE_RESET" in l for l in between), "main.menu no longer defines LOCAL_ARCADE_RESET between its menus"

    out_header = []
    pc_sep = False
    y_done = False
    arcade_done = False
    for l in header:
        if not y_done and re.match(r"#define\s+CHOICE_Y_START\s+%d\s*$" % Y_START, l.strip()):
            l = l.replace(str(Y_START), str(Y_START_NEW))
            y_done = True
        if re.match(r"\s*#ifdef\s+PC\s*$", l):
            pc_sep = True
        elif re.match(r"\s*#endif", l):
            pc_sep = False
        m = re.match(r"(\s*#define\s+CHOICE_SEP_)([12])(\s+)(\d+)(.*)", l, re.S)
        if m and pc_sep and m.group(2) == "1":
            # PC: the first separator one place higher (the button left out)
            l = m.group(1) + "1" + m.group(3) + str(int(m.group(4)) - 1) + m.group(5)
        elif m and pc_sep:
            # PC: the old second separator is now the third, two places lower; ours is the second, after item 7
            out_header.append(m.group(1) + "2" + m.group(3) + str(FIRST + SHIFT - 2) + m.group(5))
            l = m.group(1) + "3" + m.group(3) + str(int(m.group(4)) + SHIFT - 1) + m.group(5)
        m = re.match(r"(\s*#define\s+ARCADE_DESC_ORIGIN\s+CHOICE_SIZE_X\s+CHOICE_Y\(\s*)(\d+)(\s*\).*)", l, re.S)
        if m:
            # the hint beside the locked Arcade button follows its row
            l = m.group(1) + str(int(m.group(2)) - 1) + m.group(3)
            arcade_done = True
        out_header.append(l)
    assert y_done, "CHOICE_Y_START %d not found" % Y_START
    assert arcade_done, "ARCADE_DESC_ORIGIN not found"

    out_block = []
    inserted = False
    dropped = False
    for l in block:
        m = re.match(r"(\s*(?://\s*)?CHOICE_[A-Z_]+\(\s*)(\d+)(.*)", l, re.S)
        if m and DROP in l and not l.lstrip().startswith("//"):
            assert int(m.group(2)) == 1, "the update button is not button 1"
            dropped = True
            continue
        if m and int(m.group(2)) >= FIRST:
            if not inserted and not l.lstrip().startswith("//"):
                out_block.extend(COOP_BUTTONS)
                inserted = True
            l = m.group(1) + str(int(m.group(2)) + SHIFT - 1) + m.group(3)
        elif m:
            assert int(m.group(2)) >= 2, "a second button 1: " + l.strip()
            l = m.group(1) + str(int(m.group(2)) - 1) + m.group(3)
        l = l.replace("CHOICE_SEPARATOR_VIS( CHOICE_SEP_2,", "CHOICE_SEPARATOR_VIS( CHOICE_SEP_3,")
        out_block.append(l)
    assert inserted, "no button %d found in main_text" % FIRST
    assert dropped, "IW3SP-MOD's update button not found"
    # the About button, before the Changelog button's itemDef
    cl = next(i for i, l in enumerate(out_block) if re.match(r"\s*name\s+changelogButton\s*$", l))
    item = max(i for i in range(cl) if out_block[i].strip() == "itemDef")
    out_block[item:item] = ABOUT_BUTTON
    add_word(out_block, LOGO_RECT, LOGO_WORD)

    text = "".join(["// Generated by tools/menus/gen_main_text.py from IW3SP-MOD's ui/main.menu: main_text with the co-op buttons.\r\n"]
                   + out_header + ["{\r\n"] + between + ["\r\n"] + out_block + ["}\r\n"])
    os.makedirs(os.path.join(OUT, "ui"), exist_ok=True)
    open(os.path.join(OUT, "ui/coop_main_text.menu"), "wb").write(text.encode("latin-1"))
    print("main_text lines %d-%d, %d include files copied" % (start + 1, end + 1, len(INCLUDES)))

    # the "Press START" screen: the menuDef as it is (with the file's own header), plus the ENHANCED item
    lstart, lend = menu_block(lines, "main_lockout")
    assert lend < start, "main_lockout is expected before main_text (the #define lines between the menus are not carried here)"
    lock = lines[lstart:lend + 1]
    add_word(lock, LOCK_LOGO_RECT, LOCK_WORD)
    redo_lockout(lock)
    text = "".join(["// Generated by tools/menus/gen_main_text.py from IW3SP-MOD's ui/main.menu: main_lockout with ENHANCED under the "
                    "logo and its button redone for the keyboard.\r\n"] + header + ["{\r\n"] + lock + ["}\r\n"])
    open(os.path.join(OUT, "ui/coop_main_lockout.menu"), "wb").write(text.encode("latin-1"))
    print("main_lockout lines %d-%d" % (lstart + 1, lend + 1))


if __name__ == "__main__":
    main()
