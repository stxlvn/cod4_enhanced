"""SSE registers kept across a call made in an __asm block (run it on the built game.dll).

Every xmm register belongs to the called function, but MSVC does not count the ones a "call" inside an __asm block destroys: a
float or a copied structure it holds in xmm0-xmm7 over the block comes back as whatever the game's function left there. Found on
24 December: DrawHudElem (CoopSplit.cpp) kept the saved ScreenPlacement in xmm0-xmm3 while the game drew an intro title, so the
bottom half had no name tag and no markers while the titles were up.

The check: dumpbin's disassembly; for every call the compiler did not write itself (the address loaded into the register or a
pushed / jumped address of the game's exe right before it), follow the code after it and report the first read of an xmm register
that nothing has written since.

usage: python tools/qa/check_asm_calls.py build/bin/Release/game.dll
"""
import glob
import re
import struct
import subprocess
import sys

EXE = (0x401000, 0x6C2000)  # iw3sp_mod.exe's code
LINE = re.compile(r"^\s+([0-9A-F]{8}): (\S+)\s*(.*)$")
XMM = re.compile(r"xmm([0-7])")
# the first operand is only written (the others read it as well)
WRITES = ("mov", "cvt", "sqrt", "pshuf", "rcp", "rsqrt", "lddqu")


def disassemble(dll):
	found = sorted(glob.glob(r"C:\Program Files*\Microsoft Visual Studio\*\*\VC\Tools\MSVC\*\bin\Hostx64\x86\dumpbin.exe"))
	if not found:
		sys.exit("FAIL: no dumpbin.exe (Visual Studio's C++ tools)")
	text = subprocess.run([found[-1], "/nologo", "/disasm:nobytes", dll], capture_output=True, text=True, errors="replace").stdout
	code, names, name = [], {}, "?"
	for line in text.splitlines():
		m = LINE.match(line)
		if m:
			code.append((int(m.group(1), 16), m.group(2), m.group(3).split(";")[0].strip()))
			names[len(code) - 1] = name
		elif line and not line[0].isspace() and line.endswith(":"):
			name = line[:-1]
	return code, names


def image(dll):
	"""read a dword of the DLL's image by its address (None outside the file's data)"""
	data = open(dll, "rb").read()
	pe = struct.unpack_from("<I", data, 0x3C)[0]
	count = struct.unpack_from("<H", data, pe + 6)[0]
	table = pe + 24 + struct.unpack_from("<H", data, pe + 20)[0]
	base = struct.unpack_from("<I", data, pe + 24 + 28)[0]
	sections = [struct.unpack_from("<III", data, table + 40 * i + 12) for i in range(count)]  # address, raw size, raw place

	def read(address):
		for va, size, raw in sections:
			if va <= address - base <= va + size - 4:
				return struct.unpack_from("<I", data, raw + address - base - va)[0]
		return None
	return read


def number(text):
	m = re.fullmatch(r"([0-9A-F]+)h?", text)
	return int(m.group(1), 16) if m else None


def reads_writes(op, args):
	"""(xmm registers read, xmm registers written)"""
	parts = args.split(",", 1)
	first = [int(x) for x in XMM.findall(parts[0])] if "[" not in parts[0] else []
	rest = [int(x) for x in XMM.findall(parts[1])] if len(parts) > 1 else []
	if op in ("xorps", "xorpd", "pxor") and first and first == rest:
		return [], first
	if op in ("comiss", "ucomiss", "comisd", "ucomisd"):
		return first + rest, []
	if first and op.startswith(WRITES) and not (op in ("movss", "movsd", "movlps", "movhps", "movlpd", "movhpd") and rest):
		return rest, first
	return rest + first, first


def main():
	code, names = disassemble(sys.argv[1])
	read = image(sys.argv[1])
	at = {address: i for i, (address, _, _) in enumerate(code)}
	calls = bad = 0
	for i, (address, op, args) in enumerate(code):
		if op != "call":
			continue
		target = None
		variable = re.fullmatch(r"dword ptr ds:\[([0-9A-F]+)h?\]", args)  # ("static unsigned func = 0x...; call func")
		if variable:
			target = read(int(variable.group(1), 16))
		elif args not in ("eax", "ebx", "ecx", "edx", "esi", "edi"):
			continue
		for back in range(i - 1, max(i - 12, 0) if not variable else i, -1):
			_, o, a = code[back]
			if o == "mov" and a.startswith(args + ","):
				target = number(a.split(",", 1)[1])
				break
			if o == "call" or o.startswith("ret"):
				break
		if target is None or not EXE[0] <= target < EXE[1]:
			continue
		calls += 1
		start, macro = i + 1, []
		while start + 1 < len(code) and code[start][1] != "xorps" and start < i + 12:  # (what the block does with the result)
			start += 1
		while start < len(code) and code[start][1:] == ("xorps", "xmm%d,xmm%d" % (len(macro), len(macro))) and len(macro) < 8:
			macro.append(code[start][0])  # (ASM_CALL_LOSES_SSE: it says the registers are lost, it gives them no value)
			start += 1
		macro = set(macro) if len(macro) == 8 else set()
		todo, seen, hits = [(i + 1, frozenset(range(8)))], set(), []
		while todo and not hits:
			k, stale = todo.pop()
			steps = 0
			while stale and k < len(code) and steps < 400:
				if (k, stale) in seen:
					break
				seen.add((k, stale))
				steps += 1
				a, o, g = code[k]
				needed, written = reads_writes(o, g)
				used = [r for r in needed if r in stale]
				if used:
					hits.append((a, o, g))
					break
				if a not in macro:
					stale = stale - frozenset(written)
				if o.startswith("ret") or o == "int" or o == "call":  # (after a call of the compiler's own nothing is kept)
					break
				if o.startswith("j"):
					to = at.get(number(g.split()[0]) if g else None)
					if to is not None:
						todo.append((to, stale))
					if o == "jmp":
						break
				k += 1
		if hits:
			bad += 1
			print("0x%X calls the game's 0x%X in an __asm block; then \"%s %s\" at 0x%X reads what the register held before it (%s)"
				% (address, target, hits[0][1], hits[0][2], hits[0][0], names[i]))
	print("asm calls: %d of the game's functions, %d with an SSE value kept across; %s" % (calls, bad, "FAIL" if bad else "OK"))
	return 1 if bad or not calls else 0


if __name__ == "__main__":
	sys.exit(main())
