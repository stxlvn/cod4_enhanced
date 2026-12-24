"""Tests of the in-game updater's core (CoopUpdateCore.cpp) outside the game, from MW2 Enhanced's tools/updcore_test.sh.

    python -I tools/qa/updcore_test.py [archive.zip ...]      (about 20 s; CXX: the compiler, else g++ or clang++ from PATH)

1. the self test: versions, the paths an archive may write, SHA-256;
2. archives made here by Python's zipfile (deflate levels 0-9, stored, empty files, one large file) and the archives given (a
   release's), unpacked by the core and compared file by file with Python's own unpacking;
3. damaged copies of each: nothing may crash, and no damaged file may come out as a good one.
"""
import glob
import hashlib
import os
import random
import shutil
import subprocess
import sys
import zipfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
OUT = os.path.join(REPO, "build", "updcore_test")


def compiler():
    found = os.environ.get("CXX") or shutil.which("g++") or shutil.which("clang++")
    if not found:
        kits = sorted(glob.glob(os.path.join(REPO, "..", "..", "tools", "llvm-mingw", "*", "bin", "i686-w64-mingw32-clang++.exe")))
        found = kits[-1] if kits else None
    return found or sys.exit("no C++ compiler: set CXX")


def expected(path):
    with zipfile.ZipFile(path) as z:
        rows = [(hashlib.sha256(d).hexdigest(), len(d), i.filename) for i in z.infolist() if not i.is_dir() for d in [z.read(i)]]
    return ["%s %d %s" % r for r in rows]


def check(exe, path):
    run = subprocess.run([exe, "zip", path], capture_output=True, text=True)
    same = run.returncode == 0 and run.stdout.split("\n")[:-1] == expected(path)
    n = 300 if os.path.getsize(path) < 5 << 20 else 20
    fuzz = subprocess.run([exe, "fuzz", path, "1", str(n)], capture_output=True, text=True)
    good = same and fuzz.returncode == 0 and "wrong bytes 0" in fuzz.stdout
    return good, "%s %s: %d files %s; %s" % ("ok  " if good else "FAIL", os.path.basename(path), len(run.stdout.split("\n")) - 1,
                                               "as Python's" if same else "NOT as Python's", fuzz.stdout.strip() or "fuzz exit %d" % fuzz.returncode)


def main():
    os.makedirs(OUT, exist_ok=True)
    exe = os.path.join(OUT, "updcore_test.exe")
    subprocess.run([compiler(), "-std=c++20", "-O2", "-static", "-w", "-I" + os.path.join(HERE, "updcore", "stub"), "-o", exe,
                    os.path.join(HERE, "updcore", "updcore_test.cpp"),
                    os.path.join(REPO, "src", "Components", "Modules", "Coop", "CoopUpdateCore.cpp"), "-lbcrypt"], check=True)
    rnd = random.Random(7)
    files = {
        "cod4coop/random.bin": rnd.randbytes(300000),
        "cod4coop/text.txt": ("".join(rnd.choice("abc ") for _ in range(50000)) * 3).encode(),
        "cod4coop/zeros.bin": bytes(2000000),
        "cod4coop/empty.txt": b"",
        "cod4coop/sub/dir/one.txt": b"x",
        "game.dll": bytes(range(256)) * 700,
    }
    archives = []
    for level in list(range(10)) + [None]:
        path = os.path.join(OUT, "stored.zip" if level is None else "deflate%d.zip" % level)
        with zipfile.ZipFile(path, "w", zipfile.ZIP_STORED if level is None else zipfile.ZIP_DEFLATED, compresslevel=level) as z:
            for name, data in files.items():
                z.writestr(name, data)
            z.writestr("cod4coop/dir/", b"")  # a directory entry (left out by the core)
        archives.append(path)
    self_test = subprocess.run([exe, "selftest"], capture_output=True, text=True)
    print(self_test.stdout.strip())
    ok = self_test.returncode == 0
    with ThreadPoolExecutor(4) as pool:
        for good, line in pool.map(lambda p: check(exe, p), archives + sys.argv[1:]):
            print(line)
            ok &= good
    print("updcore: all passed" if ok else "updcore: FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
