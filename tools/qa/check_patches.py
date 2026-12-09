"""Check the co-op patches of the game's scripts without the game.

    python -I tools/qa/check_patches.py --original <dir> [--compare <dir>] [--patches cod4coop/patches] [--scripts cod4coop/scripts]
    python -I tools/qa/check_patches.py            (no game scripts: the patch files, the calls, @replace's co-op side; CI)

--original: the game's scripts as the game loads them (the stock fastfiles plus IW3SP-MOD's), e.g. a test copy's
            cod4coop/original after a run with COD4COOP_DUMP=1 (game code: keep it on your PC, it never goes into the repo).
--compare:  the texts the game patched itself in the same run (cod4coop/patched): every result here must equal them byte for
            byte, which proves this script does what game.dll does (CoopScripts.cpp).

Applies what game.dll applies in a co-op session, in its order: the four rules (getent of the player, attacker ==
level.player, the player's threat bias group, the developer scripts' stubs), then the text patches of
cod4coop/patches/<script>.patch. Reports every patch whose anchor is not found, or found twice for a single patch, every
patch file for a script that is not in --original, and every maps\\_coop*::function that a patch or a co-op script calls
but no co-op script defines. Exit code 0 only when all is well.
"""
import argparse
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def read_latin1(path):
    with open(path, "rb") as f:
        return f.read().decode("latin-1")


def is_space(c):
    return c in " \t\r\n"


def is_ident(c):
    return c.isalnum() or c in "_."


def is_alnum_(c):
    return c.isalnum() or c == "_"


# ---- the four rules (CoopScripts.cpp PatchGetEntPlayer, PatchAttackerChecks, PatchThreatBiasGroups, PatchDevScripts)

def match_loose(s, i, lit):
    for ch in lit:
        if ch == " ":
            while i < len(s) and is_space(s[i]):
                i += 1
            continue
        if i >= len(s) or s[i].lower() != ch:
            return -1
        i += 1
    return i


def patch_getent_player(text):
    n = 0
    pos = 0
    repl = 'getentarray( "player", "classname" )[0]'
    while True:
        pos = text.find("etent", pos)
        if pos < 0:
            break
        start = pos - 1
        if pos == 0 or text[start].lower() != "g" or (start > 0 and is_alnum_(text[start - 1])):
            pos += 1
            continue
        end = match_loose(text, start, 'getent ( "player" , "classname" )')
        if end < 0:
            pos += 1
            continue
        text = text[:start] + repl + text[end:]
        pos = start + len(repl)
        n += 1
    return text, n


def enclosing_function(text, pos):
    ls = text.rfind("\n", 0, pos + 1)
    while ls >= 0:
        b = ls + 1
        if b < len(text) and (text[b].isalpha() or text[b] == "_"):
            e = b
            while e < len(text) and is_alnum_(text[e]):
                e += 1
            q = e
            while q < len(text) and text[q] in " \t":
                q += 1
            if q < len(text) and text[q] == "(":
                return text[b:e]
        if ls == 0:
            break
        ls = text.rfind("\n", 0, ls)
    return ""


SKIP_FILES = {"maps/_ac130.gsc", "maps/ac130_code.gsc", "maps/_friendlyfire.gsc", "maps/_damagefeedback.gsc",
              "scripts/_player_stats.gsc"}
KEEP_FUNCTIONS = {"achieve_three_of_kind", "achieve_four_of_kind", "achieve_enemy_killed_by_flash_banged",
                  "achieve_carkilled_by_player", "player_score_think", "helicopter_crash", "achievement",
                  "macmillan_proud_hook"}


def patch_attacker_checks(name, text):
    if name.lower() in SKIP_FILES:
        return text, 0
    n = 0
    for frm, to in (("attacker == level.player", "isplayer( attacker )"), ("attacker != level.player", "!isplayer( attacker )")):
        pos = 0
        while True:
            pos = text.find(frm, pos)
            if pos < 0:
                break
            if (pos > 0 and is_ident(text[pos - 1])) or (pos + len(frm) < len(text) and is_ident(text[pos + len(frm)])):
                pos += len(frm)
                continue
            if enclosing_function(text, pos) in KEEP_FUNCTIONS:
                pos += len(frm)
                continue
            text = text[:pos] + to + text[pos + len(frm):]
            pos += len(to)
            n += 1
    return text, n


def patch_threat_bias(text):
    frm = "level.player setthreatbiasgroup("
    to = "maps\\_coop_common::players_setthreatbiasgroup("
    n = 0
    pos = 0
    while True:
        pos = text.find(frm, pos)
        if pos < 0:
            break
        text = text[:pos] + to + text[pos + len(frm):]
        pos += len(to)
        n += 1
    return text, n


def patch_dev_scripts(text):
    n = 0
    for nm in ("_debug", "_createfxmenu", "_arcademode"):
        frm = "maps\\" + nm
        to = "maps\\_coop_stub" + nm
        pos = 0
        while pos < len(text):
            at = text.lower().find(frm.lower(), pos)
            if at < 0:
                break
            end = at + len(frm)
            k = end
            while k < len(text) and text[k] in " \t":
                k += 1
            ok = k < len(text) and (text[k] == ";" or (text[k] == ":" and k + 1 < len(text) and text[k + 1] == ":"))
            if not ok or (at > 0 and is_ident(text[at - 1])):
                pos = end
                continue
            text = text[:at] + to + text[end:]
            pos = at + len(to)
            n += 1
    return text, n


# ---- the text patches (CoopScripts.cpp LoadTextPatches, FindAnchor, ApplyTextPatches)

def load_patches(root):
    patches, errors, replaces = {}, [], []
    files = []
    for dp, _, names in os.walk(root):
        for n in names:
            if n.endswith(".patch"):
                files.append(os.path.join(dp, n))
    for path in sorted(files, key=lambda p: os.path.relpath(p, root).replace(os.sep, "/")):
        script = os.path.relpath(path, root).replace(os.sep, "/")[:-len(".patch")]
        rel = os.path.relpath(path, REPO).replace(os.sep, "/")
        with open(path, "rb") as f:
            data = f.read().decode("latin-1")
        mode, cur, anchor, with_ = None, None, [], []
        for no, line in enumerate(data.split("\n"), 1):
            if line.endswith("\r"):
                line = line[:-1]
            if mode is None:
                if line.startswith("@replace "):
                    parts = line.split()
                    if len(parts) != 3 or "::" not in parts[2]:
                        errors.append("%s:%d: not \"@replace <function> <maps\\module::function>\"" % (rel, no))
                    else:
                        mod, fn = parts[2].split("::", 1)
                        replaces.append({"script": script, "func": parts[1], "with_script": mod.replace("\\", "/") + ".gsc",
                                         "with_func": fn, "where": "%s:%d" % (rel, no)})
                elif line in ("@find", "@find all"):
                    cur = {"all": line == "@find all", "where": "%s:%d" % (rel, no)}
                    anchor, with_, mode = [], [], "anchor"
                elif line and not line.startswith("#") and line.strip(" \t"):
                    errors.append("%s:%d: a line outside @find ... @end that is not a comment" % (rel, no))
            elif line == "@with" and mode == "anchor":
                mode = "with"
            elif line == "@end" and mode == "with":
                cur["anchor"], cur["with"] = "\n".join(anchor), "\n".join(with_)
                if not cur["anchor"]:
                    errors.append("%s: an empty anchor" % cur["where"])
                else:
                    patches.setdefault(script, []).append(cur)
                mode = None
            elif line.startswith("@"):
                errors.append("%s:%d: %r out of place (patch from %s)" % (rel, no, line, cur["where"]))
                mode = None
            elif mode == "anchor":
                anchor.append(line)
            else:
                with_.append(line)
        if mode is not None:
            errors.append("%s: the patch from %s has no @end" % (rel, cur["where"]))
    return patches, errors, replaces


def find_anchor(text, anchor, frm):
    segs = anchor.split("\n")
    at = text.find(segs[0], frm)
    while at >= 0:
        t = at + len(segs[0])
        ok = True
        for seg in segs[1:]:
            if text.startswith("\r\n", t):
                t += 2
            elif text.startswith("\n", t):
                t += 1
            else:
                ok = False
                break
            if not text.startswith(seg, t):
                ok = False
                break
            t += len(seg)
        if ok:
            return at, t - at
        at = text.find(segs[0], at + 1)
    return -1, 0


def apply_patches(name, text, plist, problems):
    n = 0
    for p in plist:
        at, ln = find_anchor(text, p["anchor"], 0)
        if p["all"] and at >= 0:
            pos = at
            count = 0
            while pos >= 0:
                text = text[:pos] + p["with"] + text[pos + ln:]
                count += 1
                pos, ln = find_anchor(text, p["anchor"], pos + len(p["with"]))
            p["matches"] = count
            n += 1
            continue
        if at < 0:
            problems.append("%s: anchor not found in %s: %r" % (p["where"], name, p["anchor"][:80]))
            continue
        if find_anchor(text, p["anchor"], at + 1)[0] >= 0:
            problems.append("%s: anchor found twice in %s (a single patch): %r" % (p["where"], name, p["anchor"][:80]))
            continue
        text = text[:at] + p["with"] + text[at + ln:]
        p["matches"] = 1
        n += 1
    return text, n


# ---- calls into the co-op scripts

CALL = re.compile(r"maps\\(_coop\w*)::(\w+)")
INCLUDE_LINE = re.compile(r"^[ \t]*#include[ \t]+([A-Za-z0-9_\\]+)", re.M | re.I)
DEF = re.compile(r"^(\w+)\s*\(", re.M)


# a control character in a script (other than tab and line ends) is a bad token for the game's compiler: a script edited from a
# Python string wrote "maps\airlift" as "maps" BEL "irlift" (QA 2026-12-09, airlift: "bad token")
def check_control_chars(where, text, problems):
    for i, c in enumerate(text):
        if ord(c) < 32 and c not in "\t\r\n":
            line = text.count("\n", 0, i) + 1
            problems.append("%s:%d: control character %r (a backslash eaten by an escape?)" % (where, line, c))
            return


# IW3SP-MOD's own scripts (scripts/<level>/*.gsc) replace some game functions with their copies (ReplaceFunc) when the level
# starts, after the co-op @replace lines are registered: a text patch inside such a game function never runs unless the copy has
# the same patch (QA 2026-12-09: Heat's minigun and air support patches were dead; Killhouse and War Room had their copies)
BASE_REPLACE = re.compile(r"ReplaceFunc[(]\s*maps.(\w+)::(\w+)")


def check_base_mod_replacements(originals, patches, problems):
    replaced = {}
    for name, text in originals.items():
        if not name.startswith("scripts/"):
            continue
        for m in BASE_REPLACE.finditer(text):
            replaced[("maps/%s.gsc" % m.group(1).lower(), m.group(2).lower())] = name
    for script, plist in patches.items():
        text = originals.get(script)
        if text is None:
            continue
        for p in plist:
            at, _ = find_anchor(text, p["anchor"], 0)
            if at < 0:
                continue
            fn = enclosing_function(text, at).lower()
            base = replaced.get((script.lower(), fn))
            if base and base not in patches:
                problems.append("%s: lands in %s %s(), which IW3SP-MOD's %s replaces when the level starts (ReplaceFunc): "
                                "it never runs; patch %s too" % (p["where"], script, fn, base, base))


def check_calls(scripts_dir, patches, problems):
    defined = {}
    sources = []
    for dp, _, names in os.walk(scripts_dir):
        for n in names:
            if n.endswith(".gsc"):
                path = os.path.join(dp, n)
                text = read_latin1(path)
                mod = os.path.splitext(n)[0].lower()
                defined.setdefault(mod, set()).update(m.group(1).lower() for m in DEF.finditer(text))
                sources.append((os.path.relpath(path, REPO).replace(os.sep, "/"), text))
                check_control_chars(os.path.relpath(path, REPO).replace(os.sep, "/"), text, problems)
                # an #include costs the level's compile one script variable per function of the included file (maps\_utility:
                # 467) until the scripts are linked; sniperescape ran out of them (QA 2026-12-04): write the calls in full
                for m in INCLUDE_LINE.finditer(text):
                    problems.append("%s: #include %s: call its functions by their full name instead "
                                    "(tools/scripts/qualify_includes.py)" % (os.path.relpath(path, REPO).replace(os.sep, "/"), m.group(1)))
    for plist in patches.values():
        for p in plist:
            sources.append((p["where"], p["with"]))
            check_control_chars(p["where"], p["with"], problems)
    seen = set()
    for where, text in sources:
        for m in CALL.finditer(text):
            mod, fn = m.group(1).lower(), m.group(2).lower()
            if fn not in defined.get(mod, set()) and (where, mod, fn) not in seen:
                seen.add((where, mod, fn))
                problems.append("%s: calls maps\\%s::%s, which no co-op script defines" % (where, m.group(1), m.group(2)))
    return sum(len(v) for v in defined.values())


GAME_CALL = re.compile(r"((?:maps|common_scripts)(?:\\\w+)+)::(\w+)")
BARE_CALL = re.compile(r"(?<![\w:\\])(\w+)\s*\(")
UTILITY_SCRIPTS = ("maps/_utility.gsc", "common_scripts/utility.gsc", "maps/_anim.gsc", "maps/_hud_util.gsc",
                   "maps/_vehicle.gsc", "maps/_spawner.gsc")


def check_game_calls(scripts_dir, originals, problems):
    """Co-op scripts have no #include: a call of a game script's function without its path does not compile ("unknown
    function", the level does not load: vectorscale, QA 2026-12-05), and a full path must name a function of that script."""
    game_defs = {}
    for name, text in originals.items():
        if name.endswith(".gsc"):
            game_defs[name[:-4].lower()] = {m.group(1).lower() for m in DEF.finditer(text)}
    utility = set()
    for u in UTILITY_SCRIPTS:
        utility |= game_defs.get(u[:-4].lower(), set())
    for dp, _, names in os.walk(scripts_dir):
        for n in names:
            if not n.endswith(".gsc"):
                continue
            path = os.path.join(dp, n)
            rel = os.path.relpath(path, REPO).replace(os.sep, "/")
            text = read_latin1(path)
            code = re.sub(r'"[^"\n]*"', '""', re.sub(r"//[^\n]*", "", text))
            own = {m.group(1).lower() for m in DEF.finditer(text)}
            seen = set()
            for m in BARE_CALL.finditer(code):
                fn = m.group(1).lower()
                if fn in utility and fn not in own and fn not in seen:
                    seen.add(fn)
                    problems.append("%s: calls %s() without its script's path (co-op scripts have no #include)" % (rel, m.group(1)))
            for m in GAME_CALL.finditer(code):
                mod = m.group(1).replace("\\", "/").lower()
                if mod.startswith("maps/_coop"):
                    continue
                fns = game_defs.get(mod)
                if fns is not None and m.group(2).lower() not in fns and (mod, m.group(2).lower()) not in seen:
                    seen.add((mod, m.group(2).lower()))
                    problems.append("%s: calls %s::%s, which that game script does not define" % (rel, m.group(1), m.group(2)))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--original", help="without it only the patch files, the calls and the co-op side of @replace are checked")
    ap.add_argument("--compare")
    ap.add_argument("--patches", default=os.path.join(REPO, "cod4coop", "patches"))
    ap.add_argument("--scripts", default=os.path.join(REPO, "cod4coop", "scripts"))
    a = ap.parse_args()

    patches, problems, replaces = load_patches(a.patches)
    total = sum(len(v) for v in patches.values())
    originals = {}
    for dp, _, names in (os.walk(a.original) if a.original else []):
        for n in names:
            path = os.path.join(dp, n)
            originals[os.path.relpath(path, a.original).replace(os.sep, "/")] = read_latin1(path)
    for script in (patches if a.original else []):
        if script not in originals:
            problems.append("%s.patch: the game's %s is not in %s (not loaded in the runs dumped there, or a wrong name)"
                            % (script, script, a.original))
    results = {}
    for name, text in sorted(originals.items()):
        if not name.endswith(".gsc"):
            continue
        t, n1 = patch_getent_player(text)
        t, n2 = patch_attacker_checks(name, t)
        t, n3 = patch_threat_bias(t)
        t, n4 = patch_dev_scripts(t)
        t, n5 = apply_patches(name, t, patches.get(name, []), problems)
        results[name] = (t, (n1, n2, n3, n4, n5))
    fns = check_calls(a.scripts, patches, problems)
    if a.original:
        check_game_calls(a.scripts, originals, problems)
        check_base_mod_replacements(originals, patches, problems)
    # @replace: the game's function must exist in its script, the co-op one in the co-op scripts
    own = {}
    for dp, _, names in os.walk(a.scripts):
        for n in names:
            if n.endswith(".gsc"):
                rel = os.path.relpath(os.path.join(dp, n), a.scripts).replace(os.sep, "/")
                own[rel] = read_latin1(os.path.join(dp, n))
    for r in replaces:
        target = own.get(r["script"]) if r["script"] in own else originals.get(r["script"])
        if target is None and not a.original:
            pass  # the game's side needs --original
        elif target is None:
            problems.append("%s: @replace: %s is neither a co-op script nor in %s" % (r["where"], r["script"], a.original))
        elif r["func"].lower() not in {m.group(1).lower() for m in DEF.finditer(target)}:
            problems.append("%s: @replace: %s has no function %s" % (r["where"], r["script"], r["func"]))
        if r["with_script"] not in own:
            problems.append("%s: @replace: %s is not a co-op script" % (r["where"], r["with_script"]))
        elif r["with_func"].lower() not in {m.group(1).lower() for m in DEF.finditer(own[r["with_script"]])}:
            problems.append("%s: @replace: %s has no function %s" % (r["where"], r["with_script"], r["with_func"]))

    mismatches = 0
    if a.compare:
        for name, (t, counts) in results.items():
            dumped = os.path.join(a.compare, name)
            if os.path.exists(dumped):
                game = read_latin1(dumped)
                if game != t:
                    mismatches += 1
                    i = next((k for k in range(min(len(game), len(t))) if game[k] != t[k]), min(len(game), len(t)))
                    problems.append("%s: differs from the game's patched text at offset %d: game %r, here %r"
                                    % (name, i, game[i - 20:i + 40], t[i - 20:i + 40]))
            elif any(counts):
                mismatches += 1
                problems.append("%s: patched here (%s), but the game left it alone (no file in %s)" % (name, counts, a.compare))

    applied = sum(1 for plist in patches.values() for p in plist if p.get("matches"))
    print("check_patches: %d text patches in %d files, %d applied; %d @replace; %d game scripts read; %d co-op script functions known%s"
          % (total, len(patches), applied, len(replaces), len(originals), fns,
             "; compared with the game's patched texts: %d differ" % mismatches if a.compare else ""))
    for p in problems:
        print("PROBLEM " + p)
    print("PASS" if not problems else "FAIL: %d problem(s)" % len(problems))
    return 0 if not problems else 1


if __name__ == "__main__":
    sys.exit(main())
