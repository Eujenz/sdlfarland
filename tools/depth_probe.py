#!/usr/bin/env python3
"""Regression probe for the sprite depth-sort key of script effect sprites (docs/testing/occlusion.md).

The original sorts a sprite by the tile record x + y of its instance (FS.EXE 0x433e3f / 0x4340b0 store `x + y` at +0x46, the redraw loop
0x4356ef sorts on it).  SYS 16 / 17 (0x415528) only move the sprite's pixel position onto unit 9; the tile record stays where PLACE_UNIT
put it.  FS1 EVENT06 `complete` (T.T. splits into clones over the lake) places clones 100..103 at (11,24) (11,24) (11,26) (11,28) and shows
them at unit 9's pixel; the port used to copy unit 9's tile too, which gave the low clones the key of unit 9 and let the tree crowns cover them.

Runs that scene headless (--turbo --nodraw, state trace) and checks the tile records of the four clones stay at the PLACE_UNIT tiles for
the whole scene.   usage: python tools/depth_probe.py [--exe build3/farland.exe]      exit 0 = pass
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fsroot  # noqa: E402

ROOT = os.path.dirname(HERE)
EXPECT = {100: (11, 24), 101: (11, 24), 102: (11, 26), 103: (11, 28)}  # EVENT06 `complete`: PLACE_UNIT 100..103


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=os.path.join(ROOT, "build3", "farland.exe"))
    a = ap.parse_args()
    exe = os.path.abspath(a.exe)
    game_dir = os.path.join(fsroot.gamedata(), "FS")
    tmp = tempfile.mkdtemp(prefix="depth_probe_")
    trace = os.path.join(tmp, "t.jsonl")
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy", FARLAND_SAVE_DIR=tmp)
    for d in ("C:/msys64/ucrt64/bin", "/c/msys64/ucrt64/bin", "/ucrt64/bin"):
        if os.path.isdir(d):
            env["PATH"] = d + os.pathsep + env.get("PATH", "")
    cmd = [exe, game_dir, "--event", "6", "--play", "--hook", "complete", "--autoplay", "--turbo", "--nodraw", "--ro-data",
           "--trace", trace, "--max-ms", "600000"]
    try:
        subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=env, timeout=300, stdin=subprocess.DEVNULL)
        seen, bad = {}, []
        with open(trace, encoding="utf-8") as f:
            for line in f:
                r = json.loads(line)
                if r.get("ev") != 6 or not 3028 <= r.get("pc", 0) <= 3470:
                    continue
                for u in r.get("units", []):
                    if u["id"] in EXPECT:
                        seen[u["id"]] = seen.get(u["id"], 0) + 1
                        if (u["x"], u["y"]) != EXPECT[u["id"]] and (u["id"], u["x"], u["y"]) not in bad:
                            bad.append((u["id"], u["x"], u["y"]))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    ok = set(seen) == set(EXPECT) and not bad
    print("depth_probe: clone samples %s, wrong tile records %s -> %s" % (seen, bad, "PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
