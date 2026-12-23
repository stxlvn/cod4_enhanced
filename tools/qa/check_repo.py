#!/usr/bin/env python3
"""Checks of the repository that need neither the game nor a build (MW2 Enhanced's tools/pr_checks.py and tools/check_gsc.py).

  python -I tools/qa/check_repo.py

  1. scripts   the co-op scripts (cod4coop/scripts) and the new text of the patches: what the game's compiler does not take. It
               does not say which file or line failed, the level just does not load: a keyword used as a variable, "?" or foreach
               (GSC of this game has neither), brackets that do not balance, a function defined twice in one file
  2. files     no game file (fastfile, picture, sound, exe) and nothing over 20 MB beyond what the repository already had
  3. privacy   no Windows or Linux user folder and no private address of a PC in a text file
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
KEYWORDS = "if else for while do switch case default break continue return wait waittill waittillframeend waittillmatch notify endon thread true false undefined".split()
KEYWORD_AS_VAR = re.compile(r"(?<![\w.\]])(" + "|".join(KEYWORDS) + r")\s*=(?!=)")
NOT_IN_GSC = re.compile(r"(?<![\w.])(foreach\s*\(|float\s*\()")
GAME_FILES = (".ff", ".iwi", ".exe", ".zone", ".ogg", ".wav", ".mp3", ".bik", ".iwd", ".svg", ".xwm", ".flac", ".dds")
BINARY = GAME_FILES + (".otf", ".ttf", ".dll", ".png", ".jpg", ".zip", ".bmp", ".tga", ".lib", ".pdb", ".ico")
USER_PATH = re.compile(r"[A-Za-z]:[\\/]+Users[\\/]+(?![<{%$]|user\b|User\b|name\b|you\b|YOU\b|Public\b|Default\b|\*)[^\\/\s\"'`)]+"
                       r"|/(?:home|Users)/(?![<{$]|user\b|runner\b|name\b)[A-Za-z][A-Za-z0-9_-]+/")
PRIVATE_IP = re.compile(r"(?<![\d.])26\.\d{1,3}\.\d{1,3}\.\d{1,3}(?![\d.])")  # (Radmin VPN's range: a player's own address)
OURS = ("cod4coop/", "src/Components/Modules/Coop/", "qa/", "tools/", ".github/", "README", "CHANGELOG", "docs/")
bad = []


def git(*args):
    return subprocess.run(["git", "-C", ROOT] + list(args), capture_output=True, text=True, check=True).stdout


def code_only(text):
    """The text with strings and comments blanked (newlines kept, so line numbers stay)."""
    def blank(m):
        return re.sub(r"[^\n]", " ", m.group(0))
    return re.sub(r'"(?:[^"\\\n]|\\.)*"|//[^\n]*|/\*.*?(?:\*/|\Z)', blank, text, flags=re.S)


def check_gsc(name, text, whole):
    code = code_only(text.replace("\r\n", "\n"))
    seen = {}
    for n, line in enumerate(code.split("\n"), 1):
        m = KEYWORD_AS_VAR.search(line)
        if m:
            bad.append("%s:%d: the keyword '%s' used as a variable" % (name, n, m.group(1)))
        if "?" in line:
            bad.append("%s:%d: '?' outside a string (GSC has no a ? b : c)" % (name, n))
        m = NOT_IN_GSC.search(line)
        if m:
            bad.append("%s:%d: %s) is not in this game's GSC" % (name, n, m.group(1)))
        m = re.match(r"([A-Za-z_]\w*)\s*\([^;]*\)\s*$", line)  # (a definition starts at column 0, a statement is indented)
        if whole and m:
            key = m.group(1).lower()
            if key in seen:
                bad.append("%s:%d: function '%s' already defined at line %d" % (name, n, m.group(1), seen[key]))
            seen.setdefault(key, n)
    for o, c in ("()", "[]", "{}"):
        if whole and code.count(o) != code.count(c):
            bad.append("%s: %d '%s' against %d '%s'" % (name, code.count(o), o, code.count(c), c))


def main():
    # (new files that are not committed yet too)
    files = [f for f in git("ls-files", "--cached", "--others", "--exclude-standard").split("\n") if f and os.path.isfile(os.path.join(ROOT, f))]
    scripts = texts = pieces = 0
    for path in files:
        full, low = os.path.join(ROOT, path), path.lower()
        ours = path.startswith(OURS)
        if ours and low.endswith(GAME_FILES) and path != "tools/premake5.exe":
            bad.append("%s: a game file does not belong in the repository" % path)
        if os.path.getsize(full) > 20 * 1024 * 1024:
            bad.append("%s: over 20 MB" % path)
        if not ours or low.endswith(BINARY):
            continue
        data = open(full, "rb").read()
        if b"\0" in data[:4096]:
            continue
        text = data.decode("utf-8", errors="replace")
        texts += 1
        for n, line in enumerate(text.split("\n"), 1):
            m = USER_PATH.search(line) or PRIVATE_IP.search(line)
            if m and not path.endswith("check_repo.py"):
                bad.append("%s:%d: a private path or address (write <game dir>, %%USERPROFILE%% or <address>)" % (path, n))
        if path.startswith("cod4coop/scripts/") and low.endswith(".gsc"):
            check_gsc(path, text, True)
            scripts += 1
        elif path.startswith("cod4coop/patches/") and low.endswith(".patch"):
            for piece in re.findall(r"^@with\b[^\n]*\n(.*?)^@end", text.replace("\r\n", "\n"), re.S | re.M):
                check_gsc(path, piece, False)
                pieces += 1
            scripts += 1
    for line in bad:
        print(line)
    print("check_repo: %d files, %d of them texts of the mod's, %d scripts and patches (%d pieces); %s" % (len(files), texts, scripts, pieces, "%d problem(s)" % len(bad) if bad else "OK"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
