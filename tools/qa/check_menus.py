"""Check the mod's text menus, cod4coop/ui_raw (CoopMenus.cpp loads them with the game's menu parser):

    python -I tools/qa/check_menus.py [<another ui_raw folder>]

Every NAME_IN_CAPITALS a menu file uses is a #define of the file or of a file it includes. The game's parser leaves a name it
does not know in place: in a script it becomes an unknown command, which also takes the command after it with it. That is how the
main menu's open script lost "savegameshow resume" (the generator had left LOCAL_ARCADE_RESET's #define behind) and a profile
with no last save got Resume drawn over New game. The game says so only in its console log ("unknown UI script ... in block").
No expression negates a group, "!( a && b )": the game's expression parser drops the "(" that follows a "!" (as it does after a
function's name), so only a is negated and the START screen's keyboard text was never shown. "!( a )" and "!f( a )" are fine.
The menus are the ones cod4coop/ui_raw/ui/coop_menus.txt lists. #if blocks are not worked out: a name that some #if, #ifdef,
#ifndef or #elif line of the menu asks about may stay undefined (CHOICE_SEP_1 in a menu without separators).
Exit code 1 on a problem.
"""
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RAW = os.path.join(REPO, "cod4coop", "ui_raw")
NAME = re.compile(r"\b[A-Z][A-Z0-9]*(?:_[A-Z0-9]+)+\b")


def code_of(text):
    """The text without comments and without what is between double quotes."""
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    out = []
    for line in text.split("\n"):
        line = re.sub(r'"[^"]*"', '""', line)
        out.append(line.split("//")[0])
    return out


def negated_groups(lines):
    """(line number, text) of every "!( ... )" whose inside has a && or || outside inner parentheses."""
    found = []
    for n, line in enumerate(lines):
        for m in re.finditer(r"!\s*\(", line):
            depth, i, inside = 1, m.end(), ""
            while i < len(line) and depth:
                c = line[i]
                depth += (c == "(") - (c == ")")
                if depth == 1 and c not in "()":
                    inside += c
                i += 1
            if "&&" in inside or "||" in inside:
                found.append((n + 1, line[m.start():i].strip()))
    return found


def read(rel, seen, defines, asked, uses, missing, groups):
    path = os.path.join(RAW, rel)
    if rel in seen:
        return
    seen.add(rel)
    if not os.path.isfile(path):
        missing.append(rel)
        return
    raw = open(path, "rb").read().decode("latin-1")
    for m in re.finditer(r'^\s*#\s*include\s+"([^"]+)"', raw, re.M):
        read(m.group(1), seen, defines, asked, uses, missing, groups)
    lines = code_of(raw)
    groups += [(rel, n, text) for n, text in negated_groups(lines)]
    i = 0
    while i < len(lines):
        line = lines[i]
        m = re.match(r"\s*#\s*(\w+)\s*(.*)", line)
        if m:
            body = m.group(2)
            if m.group(1) == "define":
                d = re.match(r"(\w+)(\(([^)]*)\))?(.*)", body)
                defines.add(d.group(1))
                params = set(p.strip() for p in (d.group(3) or "").split(","))
                rest = d.group(4)
                while line.rstrip().endswith("\\") and i + 1 < len(lines):
                    i += 1
                    line = lines[i]
                    rest += " " + line
                for n in NAME.findall(rest):
                    if n not in params:
                        uses.append((rel, i + 1, n))
            elif m.group(1) in ("if", "ifdef", "ifndef", "elif"):
                asked.update(NAME.findall(body))
            # (#undef, #include: nothing used there)
            i += 1
            continue
        for n in NAME.findall(line):
            uses.append((rel, i + 1, n))
        i += 1


def main():
    global RAW
    if len(sys.argv) > 1:
        RAW = sys.argv[1]
    listing = open(os.path.join(RAW, "ui", "coop_menus.txt"), "rb").read().decode("latin-1")
    menus = re.findall(r'loadMenu\s*\{\s*"([^"]+)"', listing)
    bad = 0
    names = 0
    for menu in menus:
        seen, defines, asked, uses, missing, groups = set(), set(), set(), [], [], []
        read(menu, seen, defines, asked, uses, missing, groups)
        for rel, line, text in groups:
            print("%s: %s line %d negates a group, of which the game negates only the first part: %s" % (menu, rel, line, text))
            bad += 1
        for rel in missing:
            print("%s: includes %s, which is not in cod4coop/ui_raw" % (menu, rel))
            bad += 1
        reported = set()
        for rel, line, n in uses:
            names += 1
            if n in defines or n in asked or n in reported:
                continue
            reported.add(n)
            print("%s: %s (first at %s line %d) is no #define of the file or its includes" % (menu, n, rel, line))
            bad += 1
    print("menus: %d file(s), %d name(s) in capitals checked; %s" % (len(menus), names, "OK" if not bad else "%d problem(s)" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
