#!/usr/bin/env python3
"""Scan every WAVE/**/*.WAV of a game folder against the loader of src/audio.c (sample_decode): PCM (format 1), 1 or 2 channels,
8 or 16 bit, a data chunk.  Prints the format histogram and every file the loader would refuse; exit code 1 if there is one.

    python tools/wave_scan.py [GAME_DIR ...]      default: gamedata/FS and gamedata/FS2 found through tools/fsroot.py
"""
import collections
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fsroot  # noqa: E402


def probe(path):
    b = open(path, "rb").read()
    if len(b) < 12 or b[:4] != b"RIFF" or b[8:12] != b"WAVE":
        return None, "not RIFF/WAVE"
    p, fmt, data = 12, None, None
    while p + 8 <= len(b):
        tag, cl = b[p:p + 4], struct.unpack_from("<I", b, p + 4)[0]
        if tag == b"fmt " and len(b) - (p + 8) >= 16:
            fmt = struct.unpack_from("<HHIIHH", b, p + 8)  # tag, ch, rate, byterate, align, bits
        elif tag == b"data":
            data = min(cl, len(b) - (p + 8))
            break
        p += 8 + cl + (cl & 1)
    if fmt is None or data is None:
        return None, "no fmt/data chunk"
    tag, ch, rate, _, _, bits = fmt
    why = None
    if tag != 1:
        why = "format tag %d (not PCM)" % tag
    elif ch not in (1, 2):
        why = "%d channels" % ch
    elif bits not in (8, 16):
        why = "%d bits" % bits
    elif rate == 0:
        why = "rate 0"
    return (tag, ch, rate, bits, data), why


def main():
    dirs = sys.argv[1:]
    if not dirs:
        base = fsroot.gamedata()
        dirs = [os.path.join(base, "FS"), os.path.join(base, "FS2")]
    bad = 0
    for d in dirs:
        wave = os.path.join(d, "WAVE")
        hist, n = collections.Counter(), 0
        for dp, _, fns in os.walk(wave):
            for fn in fns:
                if not fn.lower().endswith(".wav"):
                    continue
                n += 1
                info, why = probe(os.path.join(dp, fn))
                if info:
                    hist[(info[1], info[2], info[3])] += 1
                if why:
                    bad += 1
                    print("UNSUPPORTED %s: %s" % (os.path.relpath(os.path.join(dp, fn), d), why))
        print("%s: %d files" % (os.path.basename(d), n))
        for (ch, rate, bits), c in sorted(hist.items()):
            print("   %d ch %6d Hz %2d bit: %d" % (ch, rate, bits, c))
    print("unsupported: %d" % bad)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
