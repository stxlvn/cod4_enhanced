"""Check game.dll's call hooks against the game's exe without running the game.

    python -I tools/qa/check_hooks.py <game dir>/iw3sp_mod.exe [--src src]

Utils::Hook(address, stub, HOOK_CALL) writes a 5-byte CALL at the address. Over a CALL that is what one wants; over a JMP
it is a bug unless a RET follows the JMP: a function that ends in a tail jump (its epilogue already ran, then JMP to the next
function) gets a CALL instead, the stub returns into the bytes after the jump, and they run on the caller's stack frame
(12 December: UpdateShellShockSound's tail jump at 0x42A7EC, hooked as a CALL for the split screen, broke
CG_DrawActiveFrame's EBP and Aftermath, which starts in a shell shock, crashed on its first frames).

Reads every Utils::Hook( under --src whose address is a number, a NAME = 0x... constant of the same file, or the variable
of a for loop over a list of numbers just before it, and reports each HOOK_CALL over a JMP (E9 or EB) that no RET follows.
Hooks over other instructions are left alone: a stub that replaces an instruction does it again itself. Exit code 0 only
when all is well.
"""
import argparse
import glob
import os
import re
import struct
import sys


def load_exe(path):
    data = open(path, 'rb').read()
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    sections = struct.unpack_from('<H', data, pe + 6)[0]
    optional = struct.unpack_from('<H', data, pe + 20)[0]
    base = struct.unpack_from('<I', data, pe + 24 + 28)[0]
    table = []
    at = pe + 24 + optional
    for _ in range(sections):
        vsize, va, rsize, raw = struct.unpack_from('<IIII', data, at + 8)
        table.append((va, max(vsize, rsize), raw, rsize))
        at += 40

    def read(address, count):
        rva = address - base
        for va, size, raw, rsize in table:
            if va <= rva < va + size and rva - va + count <= rsize:
                return data[raw + rva - va: raw + rva - va + count]
        return None

    return read


HOOK = re.compile(r'Utils::Hook\(\s*([^,]+?)\s*,[^;]*?\b(HOOK_CALL|HOOK_JUMP|true|false)\s*\)')
CONST = re.compile(r'\b([A-Za-z_]\w*)\s*=\s*(0[xX][0-9A-Fa-f]+)')
NUMBER = re.compile(r'0[xX][0-9A-Fa-f]+')


def addresses(text, start, arg, consts):
    if NUMBER.fullmatch(arg):
        return [int(arg, 16)]
    if arg in consts:
        return [consts[arg]]
    before = text[max(0, start - 600):start]
    loops = list(re.finditer(r'for\s*\([^:;]*\b' + re.escape(arg) + r'\s*:\s*\{([^}]*)\}', before))
    if loops:
        return [int(n, 16) for n in NUMBER.findall(loops[-1].group(1))]
    return []


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('exe')
    parser.add_argument('--src', default='src')
    args = parser.parse_args()
    read = load_exe(args.exe)
    hooks = problems = unread = 0
    for path in sorted(glob.glob(os.path.join(args.src, '**', '*.cpp'), recursive=True)):
        text = open(path, encoding='utf-8', errors='replace').read()
        consts = {name: int(value, 16) for name, value in CONST.findall(text)}
        for match in HOOK.finditer(text):
            line_start = text.rfind('\n', 0, match.start()) + 1
            if text[line_start:match.start()].lstrip().startswith('//'):
                continue
            line = text.count('\n', 0, match.start()) + 1
            found = addresses(text, match.start(), match.group(1), consts)
            if not found:
                unread += 1
                continue
            for address in found:
                hooks += 1
                if match.group(2) not in ('HOOK_CALL', 'false'):
                    continue
                code = read(address, 6)
                if code is None:
                    continue
                if code[0] == 0xE9 and code[5] not in (0xC3, 0xC2):
                    problems += 1
                    print(f'{path}:{line}: HOOK_CALL over the tail JMP at {address:#x} (no RET after it): use HOOK_JUMP')
                elif code[0] == 0xEB:
                    problems += 1
                    print(f'{path}:{line}: HOOK_CALL over a short JMP at {address:#x}')
    print(f'{hooks} hooks read ({unread} with an address this script cannot work out)')
    print('OK' if not problems else f'FAIL: {problems} problem(s)')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
