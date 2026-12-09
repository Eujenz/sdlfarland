#!/usr/bin/env python3
"""Draw-path smoke for the gate (coverage audit G8): the gate's regress --smoke runs with --nodraw, so no draw code runs there.

Each case is one real farland.exe run WITH drawing (SDL_VIDEODRIVER=offscreen, --turbo, virtual clock), an event that reaches its
first battle, with --shots writing a few frames spread over the dialogue and the battle.  Every case runs twice (in parallel) and
the checks are:
  - the process exits cleanly (no crash, no timeout) and the first battle really started (draw ran on battle frames);
  - every frame is 640x480 and (except the very first one, taken before any drawing) neither all one colour nor nearly so (at least MIN_COLOURS distinct colours);
  - the whole frame sequence has at least 2 distinct frames (the screen changes over time);
  - the frame hashes of run A and run B are identical (the virtual clock makes drawing deterministic).
Usage: python tools/draw_smoke.py [--exe build3/farland.exe] [--list]   Prints pass / fail counts, one line per failure."""
import argparse
import concurrent.futures as cf
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, "out", "draw_smoke")
MIN_COLOURS = 8
# game, event, max-ms (a few seconds of virtual time after the first battle starts), shot interval in virtual ms
CASES = [
    ("fs1", 12, 30000, 2500),   # battle at ~11 s
    ("fs1", 7, 38000, 3000),    # battle at ~19 s
    ("fs1", 8, 55000, 4500),    # battle at ~36 s
    ("fs2", 14, 55000, 4500),   # battle at ~34 s
    ("fs2", 15, 92000, 7500),   # battle at ~72 s
]


def find_data():
    env = os.environ.get("FARLAND_DATA")
    if env:
        return env
    sys.path.insert(0, HERE)
    import fsroot
    return os.path.join(fsroot.base(), "extracted", "TGL")


def read_bmp(path):
    """(w, h, pixels as a memoryview of uint32) of a 32 bpp SDL BMP."""
    d = open(path, "rb").read()
    off = struct.unpack_from("<I", d, 10)[0]
    w, h, _, bpp = struct.unpack_from("<iiHH", d, 18)
    if bpp != 32:
        raise ValueError("%s: %d bpp" % (path, bpp))
    return w, abs(h), memoryview(d)[off:off + w * abs(h) * 4].cast("I")


def run_case(case, tag, exe, data):
    game, ev, max_ms, step = case
    name = "%s_%02d_%s" % (game, ev, tag)
    shots = os.path.join(OUT, name)
    shutil.rmtree(shots, ignore_errors=True)
    os.makedirs(shots)
    cmd = [exe, os.path.join(data, "FS" if game == "fs1" else "FS2")]
    if game == "fs2":
        cmd.append("--fs2")
    cmd += ["--event", str(ev), "--autoplay", "--autobattle", "--turbo", "--ro-data", "--max-ms", str(max_ms), "--shots", shots, str(step)]
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy", FARLAND_DEBUG="1")
    t = time.time()
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=120, env=env)
        rc, log = p.returncode, p.stdout + p.stderr
    except subprocess.TimeoutExpired:
        rc, log = "timeout", ""
    frames = sorted(f for f in os.listdir(shots) if f.endswith(".bmp"))
    return {"case": "%s ev%d" % (game, ev), "rc": rc, "battle": "autobattle:" in log, "frames": [os.path.join(shots, f) for f in frames],
            "secs": time.time() - t}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=os.path.join(ROOT, "build3", "farland.exe"))
    a = ap.parse_args()
    exe, data = os.path.abspath(a.exe), find_data()
    t0 = time.time()
    jobs = [(c, tag) for c in CASES for tag in "AB"]
    with cf.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
        res = list(ex.map(lambda j: run_case(j[0], j[1], exe, data), jobs))
    fails, checks = [], 0
    for i, c in enumerate(CASES):
        ra, rb = res[2 * i], res[2 * i + 1]
        hashes = []
        for r in (ra, rb):
            hs = []
            checks += 3
            if r["rc"] != 0:
                fails.append("%s: exit status %s" % (r["case"], r["rc"]))
            if not r["battle"]:
                fails.append("%s: the battle never started within the time limit (draw not exercised on battle frames)" % r["case"])
            if len(r["frames"]) < 5:
                fails.append("%s: only %d frames" % (r["case"], len(r["frames"])))
            for k, f in enumerate(r["frames"]):
                checks += 1
                try:
                    w, h, px = read_bmp(f)
                except Exception as e:  # noqa: BLE001
                    fails.append("%s: %s unreadable (%s)" % (r["case"], os.path.basename(f), e))
                    continue
                n = len(set(px))
                if (w, h) != (640, 480):
                    fails.append("%s: %s is %dx%d" % (r["case"], os.path.basename(f), w, h))
                if n < MIN_COLOURS and k > 0:  # frame 0 is the run's first tick, before anything is drawn
                    fails.append("%s: %s has %d colour(s), looks blank" % (r["case"], os.path.basename(f), n))
                hs.append(hashlib.sha1(px).hexdigest()[:12])
            hashes.append(hs)
        checks += 2
        if len(set(hashes[0])) < 2:
            fails.append("%s: the frames never change" % ra["case"])
        if hashes[0] != hashes[1]:
            fails.append("%s: frame hashes differ between two identical runs" % ra["case"])
    print("draw_smoke: %d cases x2 runs, %d checks, %d frames per run avg, %.1f s: %s" % (
        len(CASES), checks, sum(len(r["frames"]) for r in res) // len(res), time.time() - t0, "FAIL" if fails else "PASS"))
    for f in fails:
        print("FAIL:", f)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
