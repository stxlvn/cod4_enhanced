"""Writes docs/settings-reference.md: every setting (dvar) the mod registers, read from the sources.

    python -I tools/gen_settings_reference.py            write it
    python -I tools/gen_settings_reference.py --check    1 when the file is not what the sources give (build.yml)

Name, default, limits and whether the game saves it come from the Dvar_Register calls, the text is the call's own description.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "src", "Components")
OUT = os.path.join(ROOT, "docs", "settings-reference.md")
CALL = re.compile(r"Dvar_Register(Bool|Int|Float|Enum|String|Color|Vec2|Vec3|Vec4)\s*\(\s*(?=\")")
STRING = re.compile(r'"((?:[^"\\]|\\.)*)"')


def arguments(text, at):
    """The call's arguments, from just after its opening bracket."""
    args, depth, start, i = [], 0, at, at
    while i < len(text):
        c = text[i]
        if c == '"':
            i = STRING.match(text, i).end()
            continue
        if text.startswith("//", i):
            end = text.index("\n", i)
            text = text[:i] + " " * (end - i) + text[end:]
        elif c in "([{":
            depth += 1
        elif c in ")]}":
            if not depth:
                args.append(text[start:i].strip())
                return args
            depth -= 1
        elif c == "," and not depth:
            args.append(text[start:i].strip())
            start = i + 1
        i += 1
    raise ValueError("a call without an end")


def words(arg):
    """The text of one or more string literals side by side, else the expression itself."""
    parts = STRING.findall(arg)
    if not parts or STRING.sub("", arg).strip():
        return None
    return "".join(parts).replace('\\"', '"').replace("\\\\", "\\").replace("\\n", " ")


def number(arg):
    arg = arg.strip()
    if re.fullmatch(r"-?[\d.]+f?", arg):
        value = float(arg.rstrip("f"))
        return "%g" % value
    return arg if arg in ("true", "false") else None


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    rows = []
    for m in CALL.finditer(text):
        if text[text.rfind("\n", 0, m.start()) + 1:m.start()].lstrip().startswith("//"):
            continue
        kind, args = m.group(1), arguments(text, m.end())
        name, about = words(args[0]), words(args[1]) if len(args) > 1 else None
        if kind == "Color":
            about = words(args[-1])
        if not name:
            continue
        default, limits = "", ""
        if kind == "Bool":
            default = {"true": "1", "false": "0"}.get(args[2], number(args[2]) or "")
            limits = "0, 1"
        elif kind in ("Int", "Float"):
            default = number(args[2]) or ""
            low, high = number(args[3]), number(args[4])
            limits = "%s to %s" % (low, high) if low and high else ""
        elif kind == "String":
            text_default = words(args[2])
            default = "" if text_default is None else '"%s"' % text_default
        rows.append(dict(name=name, about=about or "", default=default, limits=limits, saved="saved" in args[-1] or "saved" in args[-2],
                         line=text.count("\n", 0, m.start()) + 1, file=os.path.relpath(path, ROOT).replace(os.sep, "/")))
    return rows


def table(rows):
    out = ["| Setting | Default | Values | What it does |", "|---|---|---|---|"]
    for r in rows:
        cell = lambda s: s.replace("|", "\\|")
        out.append("| `%s` | %s | %s | %s |" % (r["name"], "`%s`" % r["default"] if r["default"] else "", r["limits"], cell(r["about"])))
    return "\n".join(out) + "\n"


def build():
    seen = {}
    for folder, _, files in sorted(os.walk(SRC)):
        for name in sorted(files):
            if name.endswith(".cpp"):
                for r in read(os.path.join(folder, name)):
                    seen.setdefault(r["name"], r)
    rows = sorted(seen.values(), key=lambda r: r["name"].lower())
    ours = [r for r in rows if "/Coop/" in r["file"] or r["name"].startswith("coop_")]
    test = [r for r in ours if re.search(r"_qa_|^coop_(qa|test|bot|localbot)|_log$", r["name"]) or re.match(r"(QA|Test|Host, test|Co-op, test)\b", r["about"])]
    inner = [r for r in ours if r not in test and (r["name"].startswith("ui_") or r["name"].endswith("_bound"))]
    rest = [r for r in ours if r not in test and r not in inner]
    saved, session = [r for r in rest if r["saved"]], [r for r in rest if not r["saved"]]
    theirs = [r for r in rows if r not in ours and r["saved"]]
    print("%d settings: %d saved, %d for one run, %d for tests, %d of IW3SP-MOD's saved ones" %
          (len(rows), len(saved), len(session), len(test), len(theirs)))
    return """# Settings reference

Made by `tools/gen_settings_reference.py` from the sources; do not edit it by hand.

Most of these have a row on the **Enhanced** page (Options → Enhanced) or in the lobby; that is the easy way. In the console (`~`) type
the name to see the value, or `set <name> <value>` to change it. The saved ones are kept in
`players\\\\profiles\\\\<your profile>\\\\iw3sp_mod_config.cfg` in the game folder. Many are read when the game or a level starts, so restart
the game if a change does not show.

## Saved between starts

%s
## For one run of the game

They are back at the default after the next start, or the lobby sets them.

%s
## IW3SP-MOD's own, saved

%s
## For testing

Not meant for playing: they drive bots, write more into `coop.log` or break something on purpose. In a network game leave them alone, the
two PCs would no longer agree.

%s""".replace("\\\\", "\\") % (table(saved), table(session), table(theirs), table(test))


def main():
    text = build()
    if "--check" in sys.argv:
        with open(OUT, encoding="utf-8") as f:
            if f.read().replace("\r\n", "\n") != text:
                print("docs/settings-reference.md is not up to date: run python -I tools/gen_settings_reference.py")
                return 1
        print("docs/settings-reference.md is up to date; OK")
        return 0
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
