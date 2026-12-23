#!/usr/bin/env python3
"""Log-based probe of the battle sound effects (docs/engine/audio.md).

Runs the first battle of FS1 event 1 and of FS2 event 2 headless (--turbo --nodraw, FARLAND_AUDIO_TRACE=1: one "audio: play" line per
sound started) and checks that the sounds the original plays are there:

  * footsteps: the "(n)" event of the RUN anims (FS1 BATTLE07, FS2 BATTLE01) once per tile walked;
  * hit marks (BATTLE18) and attack anim sounds (any other BATTLEnn);
  * no WAVE/SWING.WAV for a plain attack (the exe plays it only for spell 65) and no BATTLE01 per damage number in FS1.

usage: python tools/se_probe.py [--exe build3/farland.exe]      exit 0 = all checks passed
"""
import argparse
import collections
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fsroot  # noqa: E402

ROOT = os.path.dirname(HERE)


def run(exe, game_dir, extra, label):
    tmp = tempfile.mkdtemp(prefix="se_probe_")
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", FARLAND_AUDIO_TRACE="1", FARLAND_SAVE_DIR=tmp)
    for d in ("C:/msys64/ucrt64/bin", "/c/msys64/ucrt64/bin", "/ucrt64/bin"):  # the SDL2 DLLs of the MSYS2 build (rc 3221225781 without)
        if os.path.isdir(d):
            env["PATH"] = d + os.pathsep + env.get("PATH", "")
    cmd = [exe, game_dir] + extra + ["--autoplay", "--autobattle", "--turbo", "--nodraw", "--ro-data", "--max-battles", "1", "--max-ms", "900000"]
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, timeout=600, stdin=subprocess.DEVNULL)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    out = p.stdout.decode("utf-8", "replace")
    cnt = collections.Counter()
    for line in out.splitlines():
        if line.startswith("audio: play "):
            _, _, kind, f = line.split(None, 3)
            cnt[(kind, os.path.basename(f).upper())] += 1
    print("%s: rc=%d, %d sounds started" % (label, p.returncode, sum(cnt.values())))
    return p.returncode, cnt


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=os.path.join(ROOT, "build3", "farland.exe"))
    a = ap.parse_args()
    a.exe = os.path.abspath(a.exe)
    base = fsroot.gamedata()
    fail = 0

    def check(ok, what):
        nonlocal fail
        print(("  ok   " if ok else "  FAIL ") + what)
        fail += 0 if ok else 1

    rc, c = run(a.exe, os.path.join(base, "FS"), ["--event", "1"], "FS1 event 1")
    bat = lambda n: c[("battle", "BATTLE%02d.WAV" % n)]  # noqa: E731
    check(rc == 0, "FS1 run exits 0")
    check(bat(7) >= 10, "FS1 footsteps: BATTLE07 x%d (>= 10)" % bat(7))
    check(bat(18) >= 1, "FS1 hit mark: BATTLE18 x%d" % bat(18))
    check(sum(v for (k, f), v in c.items() if k == "battle" and f not in ("BATTLE07.WAV", "BATTLE17.WAV", "BATTLE09.WAV", "BATTLE18.WAV")) >= 1,
          "FS1 attack sounds from the ATTACKn anims")
    check(c[("sfx", "SWING.WAV")] == 0, "FS1 no SWING.WAV for plain attacks")
    check(c[("sfx", "BATTLE01.WAV")] == 0, "FS1 no BATTLE01 per damage number")
    mt = c[("buffer", "METER.WAV")]
    check(mt >= 5, "FS1 EXP meter: METER.WAV restarted once per 20 ms tick (x%d, >= 5)" % mt)

    rc, c = run(a.exe, os.path.join(base, "FS2"), ["--fs2", "--event", "2"], "FS2 event 2")
    bat = lambda n: c[("battle", "BATTLE%02d.WAV" % n)]  # noqa: E731
    check(rc == 0, "FS2 run exits 0")
    check(bat(1) >= 10, "FS2 footsteps: BATTLE01 x%d (>= 10)" % bat(1))
    check(bat(18) >= 1, "FS2 hit mark: BATTLE18 x%d" % bat(18))
    check(c[("sfx", "SWING.WAV")] == 0, "FS2 no SWING.WAV for plain attacks")
    mt = c[("buffer", "METER.WAV")]
    check(mt >= 5, "FS2 EXP meter: METER.WAV restarted once per 20 ms tick (x%d, >= 5)" % mt)
    print("se_probe: %s" % ("PASS" if not fail else "FAIL (%d)" % fail))
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main())
