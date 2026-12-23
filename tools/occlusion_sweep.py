#!/usr/bin/env python3
"""Static sweep: how often is a unit standing on a tile partly covered by map parts drawn after it (docs/testing/occlusion.md).

The map renderer (FS.EXE 0x4356ef / 0x4157db, port src/map.c) draws, for t = x + y ascending: the layer-0 parts of diagonal t, the sprites whose
tile has x + y == t, then the layer-1 parts of diagonal t.  So a sprite at diagonal k is overpainted by every part of a cell on a diagonal > k
(any layer) and by the layer-1 parts of diagonal k.  For every cell of every FS / FS2 map this script puts a body box (28 x 46 px, feet on the
tile centre, -8 px per height unit like the renderer) there and counts the box pixels that such parts paint opaquely (colour key = palette
index of the sheet's top-left pixel).

  coverage < 2 %      clear
  2 % .. 60 %         partial   (a unit stands next to / half behind a tree, cliff or building)
  >= 60 %             hidden    (the unit is mostly behind it)
  "head only"         the top 14 rows are free (< 5 %) and the lower 32 rows are >= 50 % covered: the floating-head look

Tile kinds from the cell record (cells without parts are void and skipped): walkable (attr0 == 0 and attr1 == 0), rough (attr0 != 0, attr1 == 0),
no-entry (attr1 != 0: water, cliff faces, rim; a unit stands there only in a script, e.g. EVENT06 clones over the lake).
usage: python tools/occlusion_sweep.py [--game 1|2|both] [--csv out.csv]
"""
import argparse
import os
import struct
import sys
from collections import defaultdict

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fsroot  # noqa: E402

BW, BH, BY0 = 28, 46, 46  # body box: x -14..13, y -46..-1 relative to the tile centre
HEAD = 14


def load_map(path):
    d = open(path, "rb").read()
    assert d[:4] == b"FM2\0"
    W, H, ns = struct.unpack_from("<iii", d, 4)
    hdr = struct.unpack_from("<8i", d, 0x20)
    names = [d[0x40 + 16 * i:0x50 + 16 * i].split(b"\0")[0].decode("latin1").rstrip(".") for i in range(ns)]
    tbl = 0x40 + 16 * ns
    n = W * H + (W - 1) * (H - 1)
    offs = struct.unpack_from("<%dI" % n, d, tbl)
    cells = []
    c = 0
    for a in range(W + H - 1):
        for b in range(max(W - 1 - a, a - (W - 1)), min(a + W - 1, W + 2 * H - 3 - a) + 1):
            o = offs[c]
            h, a0, a1, ter, cnt = struct.unpack_from("<hBBBB", d, o)
            parts = [struct.unpack_from("<BBHHHHhh", d, o + 6 + 14 * j) for j in range(cnt)]
            cells.append((a, b, h, a0, a1, parts))
            c += 1
    L, T = hdr[4], hdr[5]
    return names, cells, -32 * (L - T), -16 * (L + T)


def sheet_masks(mapdir, names):
    files = {f.lower(): f for f in os.listdir(mapdir)}
    out = []
    for nm in names:
        f = files.get(nm.lower())
        if not f:
            out.append(None)
            continue
        im = Image.open(os.path.join(mapdir, f))
        a = np.array(im.convert("P") if im.mode != "P" else im)
        out.append(a != a[0, 0])
    return out


def sweep_map(path):
    names, cells, ox, oy = load_map(path)
    masks = sheet_masks(os.path.dirname(path), names)
    # world rects of all parts
    plist = []  # (diag, flag, X, Y, mask)
    for (x, y, h, a0, a1, parts) in cells:
        wx, wy = 32 * (x - y) + ox, 16 * (x + y) + oy - 8 * h
        for (sh, fl, x0, y0, x1, y1, pox, poy) in parts:
            if sh >= len(masks) or masks[sh] is None:
                continue
            m = masks[sh][y0:y1, x0:x1]
            if m.size and m.any():
                plist.append((x + y, fl, wx + pox, wy + poy, m))
    buckets = defaultdict(list)
    for i, (dg, fl, X, Y, m) in enumerate(plist):
        for bx in range(X // 64, (X + m.shape[1]) // 64 + 1):
            for by in range(Y // 64, (Y + m.shape[0]) // 64 + 1):
                buckets[(bx, by)].append(i)
    res = []
    for (x, y, h, a0, a1, parts) in cells:
        k = x + y
        cx, cy = 32 * (x - y) + ox, 16 * (x + y) + oy - 8 * h
        bx0, by0 = cx - BW // 2, cy - BY0
        cov = np.zeros((BH, BW), bool)
        seen = set()
        for bx in range(bx0 // 64, (bx0 + BW) // 64 + 1):
            for by in range(by0 // 64, (by0 + BH) // 64 + 1):
                for i in buckets.get((bx, by), ()):
                    if i in seen:
                        continue
                    seen.add(i)
                    dg, fl, X, Y, m = plist[i]
                    if not (dg > k or (dg == k and fl)):
                        continue
                    ix0, iy0 = max(bx0, X), max(by0, Y)
                    ix1, iy1 = min(bx0 + BW, X + m.shape[1]), min(by0 + BH, Y + m.shape[0])
                    if ix0 >= ix1 or iy0 >= iy1:
                        continue
                    cov[iy0 - by0:iy1 - by0, ix0 - bx0:ix1 - bx0] |= m[iy0 - Y:iy1 - Y, ix0 - X:ix1 - X]
        f = cov.mean()
        head = cov[:HEAD].mean()
        low = cov[HEAD:].mean()
        kind = "noentry" if a1 else ("rough" if a0 else "walk")
        if not parts:
            continue
        res.append((x, y, kind, f, head < 0.05 and low >= 0.5))
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", default="both")
    ap.add_argument("--csv")
    a = ap.parse_args()
    root = fsroot.gamedata()
    games = {"1": ["FS"], "2": ["FS2"], "both": ["FS", "FS2"]}[a.game]
    tot = defaultdict(lambda: [0, 0, 0, 0, 0])  # n, partial, hidden, head-only, clear
    per_map = []
    for g in games:
        md = os.path.join(root, g, "MAP")
        for f in sorted(os.listdir(md)):
            if not f.upper().endswith(".MAP"):
                continue
            r = sweep_map(os.path.join(md, f))
            cnt = defaultdict(lambda: [0, 0, 0, 0])
            for (x, y, kind, cov, ho) in r:
                c = cnt[kind]
                c[0] += 1
                c[1] += 0.02 <= cov < 0.6
                c[2] += cov >= 0.6
                c[3] += ho
            for kind, c in cnt.items():
                t = tot[(g, kind)]
                t[0] += c[0]; t[1] += c[1]; t[2] += c[2]; t[3] += c[3]
            w = cnt["walk"]
            per_map.append((g, f, w[0], w[1], w[2], w[3]))
            print("%-4s %-12s walk tiles %4d partial %4d hidden %4d head-only %3d" % (g, f, w[0], w[1], w[2], w[3]), flush=True)
    print()
    for (g, kind), t in sorted(tot.items()):
        print("%-4s %-6s tiles %6d  partial %5d (%.1f%%)  hidden %5d (%.1f%%)  head-only %4d (%.2f%%)" % (
            g, kind, t[0], t[1], 100.0 * t[1] / t[0], t[2], 100.0 * t[2] / t[0], t[3], 100.0 * t[3] / t[0]))
    if a.csv:
        with open(a.csv, "w") as f:
            f.write("game,map,walk,partial,hidden,head_only\n")
            for r in per_map:
                f.write(",".join(map(str, r)) + "\n")


if __name__ == "__main__":
    main()
