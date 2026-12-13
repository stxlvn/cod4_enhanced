"""Check the mod's texts, cod4coop/localizedstrings/*.str (CoopTexts.cpp reads them at the game's start): python -I tools/qa/check_texts.py

- each file reads as CoopTexts reads it: REFERENCE <name>, then LANG_ENGLISH / LANG_RUSSIAN "<text>" (or #same), // comments;
- each text has both languages, and its Russian has the same %-fields as its English (CoopTexts shows the English one otherwise);
- every name the code ("T_..." and "CON_..." in src/Components/Modules/Coop), the menus ("@COOP_..." in cod4coop/ui_raw) and the
  scripts (&"COOP_..." in cod4coop/scripts) use is there.
Names the code puts together at run time (T_PING_<kind>, ...) are not seen here; names nothing uses are only counted.
Exit code 1 on a problem.
"""
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TEXTS = os.path.join(REPO, "cod4coop", "localizedstrings")


def fields(f):
    """The %-fields of a printf format, one letter each ('?' for one the code never passes), as CoopTexts.cpp Fields."""
    out, i = [], 0
    while i < len(f):
        if f[i] != "%":
            i += 1
            continue
        if f[i + 1:i + 2] == "%":
            i += 2
            continue
        i += 1
        while i < len(f) and f[i] in "-+ #0123456789.":
            i += 1
        sized = False
        while i < len(f) and f[i] in "lhLzjtI":
            i += 1
            sized = True
        c = f[i] if i < len(f) else ""
        out.append(("d" if c == "i" else c) if c and not sized and c in "sdiuxXcfg" else "?")
        i += 1
    return "".join(out)


def quoted(rest):
    rest = rest.lstrip(" \t")
    if not rest.startswith('"'):
        return None
    out, i = [], 1
    while i < len(rest):
        c = rest[i]
        if c == '"':
            return "".join(out)
        if c == "\\" and i + 1 < len(rest):
            i += 1
            out.append("\n" if rest[i] == "n" else rest[i])
        else:
            out.append(c)
        i += 1
    return None


def read(problems):
    texts = {}
    names = sorted((n for n in os.listdir(TEXTS) if n.lower().endswith(".str")), key=str.lower)
    for fname in names:
        with open(os.path.join(TEXTS, fname), encoding="utf-8-sig") as f:
            lines = f.read().split("\n")
        name = None
        for no, line in enumerate(lines, 1):
            line = line.rstrip("\r \t")
            s = line.lstrip(" \t")
            if not s or s.startswith("//"):
                continue
            word, _, rest = s.partition(" ") if " " in s.split("\t")[0] else s.partition("\t")
            if word == "REFERENCE":
                name = rest.strip(' \t"')
                if name in texts and texts[name]["file"] == fname:
                    problems.append("%s line %d: %s is given twice in this file" % (fname, no, name))
                texts.setdefault(name, {"en": None, "ru": None})["file"] = fname
            elif word in ("LANG_ENGLISH", "LANG_RUSSIAN") and name:
                if word == "LANG_RUSSIAN" and "#same" in rest:
                    value = texts[name]["en"]
                else:
                    value = quoted(rest)
                    if value is None:
                        problems.append("%s line %d: %s: %s has no quoted text" % (fname, no, name, word))
                        continue
                texts[name]["en" if word == "LANG_ENGLISH" else "ru"] = value
    return names, texts


def used():
    found = {}
    pats = [
        (os.path.join("src", "Components", "Modules", "Coop"), (".cpp", ".c", ".hpp", ".h"), re.compile(r'"((?:T|CON)_[A-Z0-9_]*[A-Z0-9])"')),
        (os.path.join("cod4coop", "ui_raw"), (".menu", ".inc"), re.compile(r'"@(COOP_[A-Z0-9_]+)"')),
        (os.path.join("cod4coop", "scripts"), (".gsc",), re.compile(r'&"(COOP_[A-Z0-9_]+)"')),
    ]
    for base, exts, pat in pats:
        for dirpath, _, files in os.walk(os.path.join(REPO, base)):
            for n in files:
                if not n.endswith(exts):
                    continue
                path = os.path.join(dirpath, n)
                with open(path, encoding="utf-8", errors="replace") as f:
                    for no, line in enumerate(f, 1):
                        for m in pat.finditer(line):
                            found.setdefault(m.group(1), "%s:%d" % (os.path.relpath(path, REPO).replace(os.sep, "/"), no))
    return found


def main():
    problems = []
    files, texts = read(problems)
    for name, t in texts.items():
        if t["en"] is None or t["ru"] is None:
            problems.append("%s: %s has no %s text" % (t["file"], name, "English" if t["en"] is None else "Russian"))
        if t["en"] is not None and t["ru"] is not None and fields(t["en"]) != fields(t["ru"]):
            problems.append("%s: %s: the Russian %%-fields (%s) differ from the English ones (%s)" % (t["file"], name, fields(t["ru"]), fields(t["en"])))
    refs = used()
    for name, where in sorted(refs.items()):
        if name not in texts:
            problems.append("%s uses %s, which no .str file has" % (where, name))
    for p in problems:
        print("texts: " + p)
    print("texts: %d in %s; %d names used by the code, menus and scripts, %d not seen used (built at run time or spare)%s" % (
        len(texts), ", ".join(files), len(refs), len(set(texts) - set(refs)), "" if problems else "; OK"))
    return 1 if problems else 0


sys.exit(main())
