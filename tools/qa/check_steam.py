"""Checks the names CoopSteam.cpp asks steam_api.dll for against the DLL's export table, without loading the DLL or Steam.

    python -I tools/qa/check_steam.py [<steam_api.dll>] [--src src]

The mod calls the DLL's flat C exports by name (GetProcAddress); a name the DLL does not have turns the whole Steam link off at
run time ("has no <name>"). A test run never loads the real DLL (the stand-in swaps the packets instead), so this is the check
that the names are right: every row of EXPORTS must be there under its name or its older one, and the file must be a 32-bit DLL
(the game is 32-bit). Default DLL: build/steam_api/2025.164.1/x86/steam_api.dll (sh tools/steam_api.sh puts it there).
What it does not check: the arguments of the calls, and what Steam answers.
"""
import os
import re
import struct
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def exports(path):
    b = open(path, "rb").read()
    pe = struct.unpack_from("<I", b, 0x3C)[0]
    if b[pe:pe + 4] != b"PE\0\0":
        sys.exit(path + ": not a PE file")
    machine, sections = struct.unpack_from("<HH", b, pe + 4)
    opt = pe + 24
    magic = struct.unpack_from("<H", b, opt)[0]
    opt_size = struct.unpack_from("<H", b, pe + 20)[0]
    dirs = opt + (96 if magic == 0x10B else 112)
    exp_rva = struct.unpack_from("<I", b, dirs)[0]
    secs = []
    for i in range(sections):
        o = opt + opt_size + 40 * i
        vsize, va, rsize, raw = struct.unpack_from("<IIII", b, o + 8)
        secs.append((va, max(vsize, rsize), raw))

    def off(rva):
        for va, size, raw in secs:
            if va <= rva < va + size:
                return rva - va + raw
        sys.exit("%s: rva %x is in no section" % (path, rva))

    e = off(exp_rva)
    count, names_rva = struct.unpack_from("<I", b, e + 24)[0], struct.unpack_from("<I", b, e + 32)[0]
    out = set()
    for i in range(count):
        n = off(struct.unpack_from("<I", b, off(names_rva) + 4 * i)[0])
        out.add(b[n:b.index(b"\0", n)].decode("ascii"))
    return machine, out


def main():
    args = sys.argv[1:]
    src = os.path.join(REPO, "src")
    if "--src" in args:
        i = args.index("--src")
        src = args[i + 1]
        del args[i:i + 2]
    dll = args[0] if args else os.path.join(REPO, "build", "steam_api", "2025.164.1", "x86", "steam_api.dll")
    if not os.path.isfile(dll):
        sys.exit("no " + dll + ": run sh tools/steam_api.sh first")
    text = open(os.path.join(src, "Components", "Modules", "Coop", "CoopSteam.cpp"), encoding="utf-8").read()
    table = text[text.index("const Export EXPORTS[]"):]
    table = table[:table.index("};")]
    rows = re.findall(r'&Api::(\w+)\), "(\w+)", (?:"(\w+)"|nullptr) \}', table)
    slots = re.findall(r"\(__cdecl\* (\w+)\)", text[text.index("struct Api"):text.index("struct Export")])
    machine, have = exports(dll)
    bad = 0
    if machine != 0x14C:
        print("FAIL: the DLL's machine is %#x, not 0x14c (32-bit x86)" % machine)
        bad += 1
    if sorted(slots) != sorted(r[0] for r in rows):
        print("FAIL: struct Api and EXPORTS do not list the same calls: %s" % sorted(set(slots) ^ set(r[0] for r in rows)))
        bad += 1
    for slot, name, older in rows:
        if name in have:
            continue
        if older and older in have:
            print("note: %s is there under its older name %s" % (name, older))
            continue
        print("FAIL: the DLL exports neither %s%s" % (name, " nor " + older if older else ""))
        bad += 1
    print("steam_api.dll: %d exports; %d call(s) of CoopSteam.cpp looked up; %s" % (len(have), len(rows), "FAIL" if bad else "OK"))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
