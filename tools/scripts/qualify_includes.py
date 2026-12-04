"""Drop the #include lines of co-op scripts: every call into an included game script gets its full name instead.

    python -I tools/scripts/qualify_includes.py <dumped game scripts folder (the one holding maps/)> <co-op script> ...

Why: the IW3 compiler gives a script that includes another one a script variable for every function of the included file,
held until the level's scripts are linked. maps\\_utility has 467 functions, common_scripts\\utility 54: each co-op module
with both includes cost about 520 of the VM's 65536 child variables, and sniperescape with seven co-op modules ran out of
them while compiling ("exceeded maximum number of script variables", QA 2026-12-04). A call written maps\\_utility::flag( "x" )
costs nothing of the kind.

The tool reads only the function names of the included game scripts. In a co-op script it rewrites, outside strings and
comments, every call ("name(", "self name(", "thread name(") and every function pointer ("::name") whose name is not defined
in the script itself but in one of its includes, to <include>::name, and removes the #include lines. A name that two
includes define is reported and left alone (the script would have to say which one).
"""
import os
import re
import sys

HEADER = re.compile(r"^([A-Za-z_][A-Za-z0-9_]*)\s*\(", re.M)
INCLUDE = re.compile(r"^[ \t]*#include[ \t]+([A-Za-z0-9_\\]+)[ \t]*;[ \t]*\r?\n", re.M | re.I)


def names_of(text):
    return {m.group(1).lower() for m in HEADER.finditer(text)}


def spans(text):
    """(start, end, is_code) pieces: strings and comments are not code."""
    out, i, n, start = [], 0, len(text), 0
    while i < n:
        if text.startswith("//", i) or text.startswith("/*", i) or text[i] == '"':
            if i > start:
                out.append((start, i, True))
            if text.startswith("//", i):
                e = text.find("\n", i)
                e = n if e < 0 else e
            elif text.startswith("/*", i):
                e = text.find("*/", i + 2)
                e = n if e < 0 else e + 2
            else:
                e = i + 1
                while e < n and text[e] != '"':
                    e += 2 if text[e] == "\\" else 1
                e = min(n, e + 1)
            out.append((i, e, False))
            i = start = e
            continue
        i += 1
    if start < n:
        out.append((start, n, True))
    return out


WORD = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")


def qualify(text, own, includes, problems, path):
    """includes: [(qualifier, names)]"""
    owner = {}
    for q, names in includes:
        for nm in names:
            owner.setdefault(nm, []).append(q)
    pieces = []
    count = 0
    for a, b, code in spans(text):
        seg = text[a:b]
        if not code:
            pieces.append(seg)
            continue
        out, last = [], 0
        for m in WORD.finditer(seg):
            w = m.group(0)
            lw = w.lower()
            if lw in own or lw not in owner:
                continue
            s, e = m.start(), m.end()
            before = seg[:s].rstrip(" \t")
            after = seg[e:].lstrip(" \t")
            pointer = before.endswith("::") and not re.search(r"[A-Za-z0-9_\\]::$", before)
            call = after.startswith("(") and not before.endswith(".") and not before.endswith("::")
            if not (pointer or call):
                continue
            if len(owner[lw]) > 1:
                problems.append("%s: %s is in %s: left alone" % (path, w, " and ".join(owner[lw])))
                continue
            q = owner[lw][0]
            if pointer:
                # "::name" -> "maps\_utility::name"
                k = len(before) - 2
                out.append(seg[last:k] + q + "::" + w)
            else:
                out.append(seg[last:s] + q + "::" + w)
            last = e
            count += 1
        out.append(seg[last:])
        pieces.append("".join(out))
    return "".join(pieces), count


def main(src, paths):
    problems = []
    for path in paths:
        with open(path, encoding="latin-1", newline="") as f:
            text = f.read()
        incs = INCLUDE.findall(text)
        if not incs:
            print("%s: no #include" % path)
            continue
        includes = []
        for inc in incs:
            game = os.path.join(src, inc.replace("\\", os.sep) + ".gsc")
            if not os.path.exists(game):
                problems.append("%s: include %s is not in %s: file left alone" % (path, inc, src))
                includes = None
                break
            with open(game, encoding="latin-1") as g:
                includes.append((inc, names_of(g.read())))
        if includes is None:
            continue
        body = INCLUDE.sub("", text)
        new, n = qualify(body, names_of(body), includes, problems, path)
        with open(path, "w", encoding="latin-1", newline="") as f:
            f.write(new)
        print("%s: %d #include removed, %d call(s) and pointer(s) qualified" % (path, len(incs), n))
    for p in problems:
        print("PROBLEM " + p)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2:]))
