#!/usr/bin/env python3
"""Render Farland Saga FM2 map files to PNG (see docs/formats/map.md).

usage:
  render_map.py GAMEDATA_ROOT/FS/MAP/STAGE01.MAP [-o out.png] [--debug] [--elev N]
  render_map.py --all GAMEDATA_ROOT [--out-dir DIR] [--debug]   # every MAP of FS and FS2

Writes only where told (default: <port>/out/maps/).
"""
import argparse
import collections
import os
import struct
import sys
import traceback

from PIL import Image, ImageDraw

PORT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fsroot  # noqa: E402

DEFAULT_ROOT = fsroot.gamedata()
DEFAULT_OUT = os.path.join(PORT, "out", "maps")

STEP_X, STEP_Y = 16, 8  # lattice step: screen = (16*(i-j), 8*(i+j))


class Cell:
    __slots__ = ("height", "attr0", "attr1", "terrain", "parts")


def parse_map(data):
    if data[:4] != b"FM2\0":
        raise ValueError("bad magic %r" % data[:4])
    w, h, nlay = struct.unpack_from("<iii", data, 4)
    names = []
    for i in range(nlay):
        raw = data[0x40 + 16 * i:0x50 + 16 * i].split(b"\0")[0]
        names.append(raw.decode("latin1").rstrip("."))
    hdr = struct.unpack_from("<8i", data, 0x20)
    ts = 0x40 + 16 * nlay
    n = w * h + (w - 1) * (h - 1)
    offs = list(struct.unpack_from("<%dI" % n, data, ts)) + [len(data)]
    cells = []
    for k in range(n):
        r = data[offs[k]:offs[k + 1]]
        a, b0, b1, t, cnt = struct.unpack_from("<hBBBB", r, 0)
        if len(r) != 6 + 14 * cnt:
            raise ValueError("cell %d: record length %d != 6+14*%d" % (k, len(r), cnt))
        c = Cell()
        c.height, c.attr0, c.attr1, c.terrain = a, b0, b1, t
        c.parts = [struct.unpack_from("<BBHHHHhh", r, 6 + 14 * j) for j in range(cnt)]
        cells.append(c)
    return dict(w=w, h=h, names=names, hdr=hdr, cells=cells)


def lattice(w, h):
    """Yield (i, j) in file order: anti-diagonal rows s=0,2,4..; i ascending."""
    ni, nj = 2 * w - 1, 2 * h - 1
    for s in range(0, ni + nj - 1, 2):
        for i in range(max(0, s - (nj - 1)), min(s, ni - 1) + 1):
            yield i, s - i


def find_ci(dirpath, name):
    low = name.lower()
    for f in os.listdir(dirpath):
        if f.lower() == low:
            return os.path.join(dirpath, f)
    return None


def load_sheets(mapdir, m):
    sheets = []
    for idx, nm in enumerate(m["names"]):
        p = find_ci(mapdir, nm)
        if not p:
            sheets.append(None)
            continue
        im = Image.open(p)
        if im.mode != "P":
            im = im.convert("P")
        px = im.load()
        votes = collections.Counter()
        for c in m["cells"]:
            for (bi, fl, x0, y0, x1, y1, ox, oy) in c.parts:
                if bi == idx:
                    for (x, y) in ((x0, y0), (x1 - 1, y0), (x0, y1 - 1), (x1 - 1, y1 - 1)):
                        if 0 <= x < im.width and 0 <= y < im.height:
                            votes[px[x, y]] += 1
        key = votes.most_common(1)[0][0] if votes else None
        rgb = im.convert("RGB")
        mask = im.point(lambda v, k=key: 0 if v == k else 255).convert("L") if key is not None else None
        sheets.append((rgb, mask))
    return sheets


TERRAIN_COL = {0: (255, 0, 0), 1: (0, 200, 0), 2: (200, 200, 0), 3: (0, 160, 255),
               4: (255, 128, 0), 5: (160, 0, 255), 6: (255, 0, 200), 7: (0, 255, 200)}


def render(path, out, debug=False, elev=0):
    mapdir = os.path.dirname(path)
    m = parse_map(open(path, "rb").read())
    sheets = load_sheets(mapdir, m)
    pts = list(lattice(m["w"], m["h"]))
    assert len(pts) == len(m["cells"])
    placed = []
    x0m = y0m = 10 ** 9
    x1m = y1m = -10 ** 9
    missing = 0
    for (i, j), c in zip(pts, m["cells"]):
        ax, ay = STEP_X * (i - j), STEP_Y * (i + j) + elev * c.height
        x0m, x1m = min(x0m, ax - 16), max(x1m, ax + 16)
        y0m, y1m = min(y0m, ay - 8), max(y1m, ay + 8)
        for p in c.parts:
            bi, fl, sx0, sy0, sx1, sy1, ox, oy = p
            if bi >= len(sheets) or sheets[bi] is None:
                missing += 1
                continue
            dx, dy = ax + ox, ay + oy
            x0m, x1m = min(x0m, dx), max(x1m, dx + sx1 - sx0)
            y0m, y1m = min(y0m, dy), max(y1m, dy + sy1 - sy0)
            placed.append((dx, dy, bi, sx0, sy0, sx1, sy1))
    # painter's order: sprites were appended in file order, which is back-to-front
    X0, Y0 = x0m - 4, y0m - 4
    img = Image.new("RGB", (x1m - X0 + 4, y1m - Y0 + 4), (32, 32, 32))
    for dx, dy, bi, sx0, sy0, sx1, sy1 in placed:
        rgb, mask = sheets[bi]
        box = (sx0, sy0, sx1, sy1)
        img.paste(rgb.crop(box), (dx - X0, dy - Y0), mask.crop(box))
    if debug:
        ov = Image.new("RGBA", img.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(ov)
        for (i, j), c in zip(pts, m["cells"]):
            ax, ay = STEP_X * (i - j) - X0, STEP_Y * (i + j) + elev * c.height - Y0
            col = TERRAIN_COL.get(c.terrain, (255, 255, 255))
            blocked = (c.attr0 or c.attr1)
            poly = [(ax, ay - 8), (ax + 16, ay), (ax, ay + 8), (ax - 16, ay)]
            even = (i % 2 == 0)
            if c.parts or c.terrain:
                d.polygon(poly, fill=col + ((70 if even else 30),))
            d.line(poly + [poly[0]], fill=(255, 255, 255, 90) if even else (0, 0, 0, 60))
            if blocked:
                d.line([(ax - 6, ay - 3), (ax + 6, ay + 3)], fill=(255, 0, 0, 255))
                d.line([(ax - 6, ay + 3), (ax + 6, ay - 3)], fill=(255, 0, 0, 255))
        img = Image.alpha_composite(img.convert("RGBA"), ov).convert("RGB")
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    img.save(out)
    return m, missing


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("path", nargs="?")
    ap.add_argument("-o", "--output")
    ap.add_argument("--all", metavar="ROOT", help="gamedata root containing FS and FS2")
    ap.add_argument("--out-dir", default=DEFAULT_OUT)
    ap.add_argument("--debug", action="store_true", help="overlay terrain/attribute lattice")
    ap.add_argument("--elev", type=int, default=0, help="multiply cell height field into y (experimental)")
    a = ap.parse_args()
    if a.all:
        ok = fail = 0
        for g in ("FS", "FS2"):
            d = os.path.join(a.all, g, "MAP")
            for f in sorted(os.listdir(d)):
                if not f.upper().endswith(".MAP"):
                    continue
                out = os.path.join(a.out_dir, g, f[:-4] + (".debug" if a.debug else "") + ".png")
                try:
                    _, miss = render(os.path.join(d, f), out, a.debug, a.elev)
                    ok += 1
                    if miss:
                        print("note: %s/%s: %d parts reference a missing sheet" % (g, f, miss))
                except Exception as e:
                    fail += 1
                    print("FAIL %s/%s: %r" % (g, f, e))
                    traceback.print_exc(limit=1)
        print("rendered %d ok, %d failed" % (ok, fail))
        return 1 if fail else 0
    if not a.path:
        ap.error("path or --all required")
    out = a.output or os.path.join(DEFAULT_OUT, os.path.basename(a.path)[:-4] + ".png")
    render(a.path, out, a.debug, a.elev)
    print(out)


if __name__ == "__main__":
    sys.exit(main() or 0)
