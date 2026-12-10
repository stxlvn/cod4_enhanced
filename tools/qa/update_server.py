"""A local test server for the in-game updater (CoopUpdate.cpp; qa/update_one.txt): a release 9.9.9 made of this build.

    python -I tools/qa/update_server.py --iw3sp <iw3sp_mod_v4.1.5.zip> --out <an empty folder> [--port 28765]

Serves on 127.0.0.1 only: good.json (a newer release), badhash.json (its archive's checksum is wrong), evil.json (an archive with
a path outside the game folder), pre.json (a pre-release), old.json (an older release).
"""
import argparse
import functools
import hashlib
import http.server
import json
import os
import subprocess
import sys
import zipfile

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
VERSION = "9.9.9"
NAME = "cod4_enhanced-%s.zip" % VERSION


def main():
    ap = argparse.ArgumentParser(description="Test server for the in-game updater.")
    ap.add_argument("--iw3sp", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--port", type=int, default=28765)
    a = ap.parse_args()
    subprocess.run([sys.executable, "-I", os.path.join(REPO, "tools", "release", "make_release.py"), VERSION, "qatest",
                    "--iw3sp", a.iw3sp, "--out", a.out], check=True)
    url = "http://127.0.0.1:%d/" % a.port

    def release(file, zipname, digest=None, with_sum=False, pre=False, tag="v" + VERSION):
        with open(os.path.join(a.out, zipname), "rb") as f:
            blob = f.read()
        assets = [{"name": NAME, "browser_download_url": url + zipname, "size": len(blob),
                   "digest": "sha256:" + (digest or hashlib.sha256(blob).hexdigest())}]
        if with_sum:
            assets.append({"name": NAME + ".sha256", "browser_download_url": url + NAME + ".sha256", "size": 90})
        with open(os.path.join(a.out, file), "w", encoding="ascii") as f:
            json.dump({"tag_name": tag, "draft": False, "prerelease": pre, "assets": assets}, f)

    with zipfile.ZipFile(os.path.join(a.out, "evil.zip"), "w") as z:
        z.writestr("game.dll", b"x")
        z.writestr("cod4coop/../../evil.txt", b"x")
    release("good.json", NAME, with_sum=True)
    release("badhash.json", NAME, digest="0" * 64)
    release("evil.json", "evil.zip")
    release("pre.json", NAME, pre=True)
    release("old.json", NAME, tag="v0.0.9")
    print("serving", url, flush=True)
    handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=a.out)
    http.server.HTTPServer(("127.0.0.1", a.port), handler).serve_forever()


if __name__ == "__main__":
    main()
