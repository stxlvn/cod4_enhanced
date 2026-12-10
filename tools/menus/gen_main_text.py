"""Build cod4coop/ui_raw from IW3SP-MOD's menu sources: the main menu with the co-op buttons, plus the include files our menus use.

    python -I tools/menus/gen_main_text.py

Run from the mod folder (local/cod4/mod). CoopMenus.cpp loads cod4coop/ui_raw/ui/coop_menus.txt at run time with the game's text
menu parser; a menu of ours that has the name of a loaded one replaces it. coop_main_text.menu is IW3SP-MOD's main_text menuDef
(iw3sp_mod_ff_src/raw/ui/main.menu, with its header of defines) with MW2 Enhanced's two co-op buttons as a group of their own
after the campaign group (MW2 has them on its Campaign page under Mission Select): "Two-player online" (the host's popup),
"Join a game" (its text shows the search; the list popup opens after it) and "Split screen" (the same popup, then its lobby).
They are items 6 to 8: the buttons after them move down three places, a third separator closes their group, and the list
starts higher (CHOICE_Y_START) by the height they add.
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
FIRST = 6  # IW3SP-MOD's buttons from this one on (Stats, Controls, Options, ...) move down three places
SHIFT = 3
COOP_BUTTONS = [
    '\t\t// co-op (cod4coop, tools/menus/gen_main_text.py): MW2 Enhanced\'s "Two-player online" and "Join a game"\r\n',
    '\t\tCHOICE_BUTTON_VIS( 6, "@COOP_MENU_ONLINE", uiScript coop_lobby_hostmenu; LOCAL_ARCADE_RESET, '
    'when( !localvarBool( ui_hideBack ) ); )\r\n',
    '\t\tCHOICE_BUTTON_VIS( 7, dvarString( ui_coop_join_line ), uiScript coop_lobby_find; LOCAL_ARCADE_RESET, '
    'when( !localvarBool( ui_hideBack ) ); )\r\n',
    '\t\tCHOICE_BUTTON_VIS( 8, "@COOP_MENU_SPLIT", uiScript coop_lobby_splitmenu; LOCAL_ARCADE_RESET, '
    'when( !localvarBool( ui_hideBack ) ); )\r\n',
    '\t\tCHOICE_SEPARATOR_VIS( CHOICE_SEP_2, when( !localvarBool( ui_hideBack ) ); )\r\n',
]
# MW2 Enhanced's "About the mod" (its page: ui/coop_about.menu), a button of the same look left of IW3SP-MOD's Changelog at the
# bottom right (the list on the left has no room for a 16th row)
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
Y_START = 90  # IW3SP-MOD's PC value; the three buttons and their separator add 3 * 24 + 10, so the list starts that much higher
Y_START_NEW = 32


def main():
    for rel in INCLUDES:
        dst = os.path.join(OUT, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(os.path.join(SRC, rel), dst)

    lines = open(os.path.join(SRC, "ui/main.menu"), "rb").read().decode("latin-1").splitlines(keepends=True)
    # header: everything before the file's first "{" line
    first_brace = next(i for i, l in enumerate(lines) if l.strip() == "{")
    header = lines[:first_brace]
    # the main_text menuDef: from its "menuDef" line to the "}" that closes it (brace depth back to 0)
    name_line = next(i for i, l in enumerate(lines) if re.match(r"\s*name\s+main_text\s*$", l))
    start = max(i for i in range(name_line) if lines[i].strip() == "menuDef")
    depth = 0
    end = None
    for i in range(start, len(lines)):
        code = lines[i].split("//")[0]
        depth += code.count("{") - code.count("}")
        if i > start and depth == 0 and "}" in code:
            end = i
            break
    block = lines[start:end + 1]

    out_header = []
    pc_sep = False
    y_done = False
    for l in header:
        if not y_done and re.match(r"#define\s+CHOICE_Y_START\s+%d\s*$" % Y_START, l.strip()):
            l = l.replace(str(Y_START), str(Y_START_NEW))
            y_done = True
        if re.match(r"\s*#ifdef\s+PC\s*$", l):
            pc_sep = True
        elif re.match(r"\s*#endif", l):
            pc_sep = False
        m = re.match(r"(\s*#define\s+CHOICE_SEP_)2(\s+)(\d+)(.*)", l, re.S)
        if m and pc_sep:
            # PC: the old second separator is now the third, three places lower; ours is the second, after item 8
            out_header.append(m.group(1) + "2" + m.group(2) + "8" + m.group(4))
            l = m.group(1) + "3" + m.group(2) + str(int(m.group(3)) + SHIFT) + m.group(4)
        out_header.append(l)
    assert y_done, "CHOICE_Y_START %d not found" % Y_START

    out_block = []
    inserted = False
    for l in block:
        m = re.match(r"(\s*CHOICE_[A-Z_]+\(\s*)(\d+)(.*)", l, re.S)
        if m and int(m.group(2)) >= FIRST:
            if not inserted:
                out_block.extend(COOP_BUTTONS)
                inserted = True
            l = m.group(1) + str(int(m.group(2)) + SHIFT) + m.group(3)
        l = l.replace("CHOICE_SEPARATOR_VIS( CHOICE_SEP_2,", "CHOICE_SEPARATOR_VIS( CHOICE_SEP_3,")
        out_block.append(l)
    assert inserted, "no button %d found in main_text" % FIRST
    # the About button, before the Changelog button's itemDef
    cl = next(i for i, l in enumerate(out_block) if re.match(r"\s*name\s+changelogButton\s*$", l))
    item = max(i for i in range(cl) if out_block[i].strip() == "itemDef")
    out_block[item:item] = ABOUT_BUTTON

    text = "".join(["// Generated by tools/menus/gen_main_text.py from IW3SP-MOD's ui/main.menu: main_text with the co-op buttons.\r\n"]
                   + out_header + ["{\r\n"] + out_block + ["}\r\n"])
    os.makedirs(os.path.join(OUT, "ui"), exist_ok=True)
    open(os.path.join(OUT, "ui/coop_main_text.menu"), "wb").write(text.encode("latin-1"))
    print("main_text lines %d-%d, %d include files copied" % (start + 1, end + 1, len(INCLUDES)))


if __name__ == "__main__":
    main()
