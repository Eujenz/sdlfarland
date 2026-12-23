#!/usr/bin/env python3
"""Is a text-stroke difference between the original and the port a text ORIGIN error (the whole string shifted) or a FONT difference (other bitmap)?

For every tile of a region that carries dark ink in the original or the port, count the pixels that differ at the tile's own place and at every shift
(dx, dy) of the port's tile in -2..2.  A string drawn at a wrong origin has a clear minimum at a non-zero shift (near zero differing pixels); a font
difference has no shift that fixes it.  Prints the tiles that differ, their best shift and the remaining differences, and a summary.

    python tools/glyph_origin_probe.py ORIGINAL.png PORT.bmp x y w h [--panel N] [--tile 48x16] [--ink 100]

PANEL: the capture is [original | port | diff] strips (v7v8 files, 640 px each): `--panel 0` takes the left one.  Ink = a pixel whose grey level is
below --ink (dark text) or, with --light, above 200 (white text on navy / dark).  Used for the 2026-12-10 audit of the roster / shop captions
(docs/archive/verify/coverage-gaps-2026-12-10.md).
"""
import argparse
import sys

import numpy as np
from PIL import Image


def load(path, panel):
    im = Image.open(path).convert("RGB")
    if panel is not None and im.size[0] > 640:
        im = im.crop((panel * 640, 0, panel * 640 + 640, 480))
    return np.asarray(im).astype(int)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("original")
    ap.add_argument("port")
    ap.add_argument("x", type=int)
    ap.add_argument("y", type=int)
    ap.add_argument("w", type=int)
    ap.add_argument("h", type=int)
    ap.add_argument("--panel", type=int, default=0)
    ap.add_argument("--tile", default="48x16")
    ap.add_argument("--ink", type=int, default=100)
    ap.add_argument("--light", action="store_true")
    a = ap.parse_args()
    tw, th = (int(v) for v in a.tile.split("x"))
    o = load(a.original, a.panel)
    p = load(a.port, None)
    go, gp = o.mean(axis=2), p.mean(axis=2)
    ink_o = go > 200 if a.light else go < a.ink
    ink_p = gp > 200 if a.light else gp < a.ink
    hist = {}
    rows = []
    for ty in range(a.y, a.y + a.h, th):
        for tx in range(a.x, a.x + a.w, tw):
            so = ink_o[ty:ty + th, tx:tx + tw]
            if not so.any() and not ink_p[ty:ty + th, tx:tx + tw].any():
                continue
            best = None
            for dy in range(-2, 3):
                for dx in range(-2, 3):
                    sp = ink_p[ty + dy:ty + dy + th, tx + dx:tx + dx + tw]
                    if sp.shape != so.shape:
                        continue
                    d = int((so != sp).sum())
                    if best is None or d < best[0] or (d == best[0] and abs(dx) + abs(dy) < abs(best[1]) + abs(best[2])):
                        best = (d, dx, dy)
            zero = int((so != ink_p[ty:ty + th, tx:tx + tw]).sum())
            if zero == 0:
                hist["exact"] = hist.get("exact", 0) + 1
                continue
            key = "origin %+d,%+d" % (best[1], best[2]) if best[1] or best[2] else "font (no shift helps)"
            if best[1] or best[2]:
                key = ("origin %+d,%+d" % (best[1], best[2])) if best[0] <= zero // 3 else "font (no shift helps)"
            hist[key] = hist.get(key, 0) + 1
            rows.append((tx, ty, zero, best))
    for tx, ty, zero, best in rows:
        print("tile %3d,%3d: %3d px differ in place; best shift %+d,%+d leaves %d" % (tx, ty, zero, best[1], best[2], best[0]))
    print("summary:", ", ".join("%s: %d" % kv for kv in sorted(hist.items())))
    return 0


if __name__ == "__main__":
    sys.exit(main())
