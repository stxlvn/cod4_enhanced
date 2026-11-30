"""Summarize a mission survey batch (qa/survey_<map>_host/partner.txt run with tools/qa/run_batch.ps1 -Tag <tag>).

    python -I tools/qa/survey_report.py qa-out/logs/batch/<tag>

For each map: the distance between the two players at each coop_status (level.time 5, 20, 45 s), whether the partner moved
at all, script runtime errors on each PC, and the partner's last hash line. A pair far apart (over 1500 units) or a partner
that never moved points at a scene that leaves player 2 behind.
"""
import math
import os
import re
import sys

STATUS = re.compile(r"status: client ([01]) downed \d+ .*? origin \(([-\d.]+) ([-\d.]+) ([-\d.]+)\)")
HASH = re.compile(r"hash ok (\d+) bad (\d+)")


def read(path):
    try:
        with open(path, "rb") as f:
            return f.read().decode("latin-1")
    except OSError:
        return ""


def main(folder):
    hosts = sorted(f for f in os.listdir(folder) if f.startswith("survey_") and f.endswith("_host.log"))
    print("map              dist@5    dist@20   dist@45   p2 moved  errors(h/p)  hash")
    for name in hosts:
        m = name[len("survey_"):-len("_host.log")]
        text = read(os.path.join(folder, name))
        samples = []
        current = {}
        for line in text.splitlines():
            s = STATUS.search(line)
            if not s:
                continue
            current[s.group(1)] = tuple(float(v) for v in s.group(2, 3, 4))
            if "0" in current and "1" in current:
                samples.append((current["0"], current["1"]))
                current = {}
        dists = ["%8d" % math.dist(a, b) for a, b in samples]
        while len(dists) < 3:
            dists.append("       -")
        moved = "-"
        if len(samples) >= 2:
            moved = "yes" if math.dist(samples[0][1], samples[-1][1]) > 64 else "NO"
        herr = read(os.path.join(folder, "survey_%s_host_console.log" % m)).count("script runtime error")
        perr = read(os.path.join(folder, "survey_%s_partner_console.log" % m)).count("script runtime error")
        hashes = HASH.findall(read(os.path.join(folder, "survey_%s_partner.log" % m)))
        h = "ok %s bad %s" % hashes[-1] if hashes else "-"
        print("%-16s %s  %-8s  %d/%d        %s" % (m, "  ".join(dists[:3]), moved, herr, perr, h))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "logs/batch/survey1")
