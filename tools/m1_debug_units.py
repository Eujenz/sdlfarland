#!/usr/bin/env python3
"""M1 debug renderer: FM2 map in ENGINE geometry + STAGE units with idle sprites (see docs/engine/engine-exe.md "M1 answers").

usage: m1_debug_units.py MAP_NO STAGE_NO [-o out.png] [--root ../gamedata/FS]

Engine geometry (FS.EXE 0x414edb / 0x4154c8 / 0x419287):
  cell k (file order) <-> tile (a,b): for a in 0..W+H-2: for b in max(W-1-a, a-(W-1)) .. min(a+W-1, W+2H-3-a)
  world = ( 32*(a-b) + OX , 16*(a+b) + OY - 8*height )   OX = -32*(L-T), OY = -16*(L+T), (L,T,R,B) = i32 at map+0x30..0x3C
  draw order: for t = a+b ascending: parts with flag 0 of row t, sprites whose depth key (x+y) == t, parts with flag 1.
  map colour key = top-left pixel of the sheet bitmap.
Sprites: sprite\\char_%02dA.apd (race = STAGE word 1); facing word 3: 0=F.,1=F.+hflip,2=B.+hflip,3=B.; anim STAND.
Not part of the game; a verification aid only (needs Pillow).
"""
import argparse
import collections
import os
import re
import struct
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fsroot  # noqa: E402
import parse_stage  # noqa: E402
import render_map   # noqa: E402

PORT = os.path.dirname(HERE)


def tile_order(W, H):
    """Yield (a,b) for every cell in FILE order."""
    for a in range(W + H - 1):
        lo = max(W - 1 - a, a - (W - 1))
        hi = min(a + W - 1, W + 2 * H - 3 - a)
        for b in range(lo, hi + 1):
            yield a, b


class Apd:
    def __init__(self, path):
        d = open(path, "rb").read()
        nb, nf, npat, na = struct.unpack_from("<4H", d, 8)
        self.names = [d[0x10 + 256 * i:0x10 + 256 * (i + 1)].split(b"\0")[0].decode("latin1") for i in range(nb)]
        off = 0x10 + 256 * nb
        self.frames = [struct.unpack_from("<BBHHHHhh", d, off + 20 * i) for i in range(nf)]
        off += 20 * nf
        psz = 520 if d[:4] == b"3DPA" else 72
        self.pats = []
        for i in range(npat):
            _h0, _h1, h2, cnt = struct.unpack_from("<HhHH", d, off + psz * i)
            self.pats.append((h2, struct.unpack_from("<%dH" % cnt, d, off + psz * i + 8)))
        off += psz * npat
        self.anims = {}
        for i in range(na):
            nm = d[off + 36 * i:off + 36 * i + 32].split(b"\0")[0].decode("latin1")
            st, ln = struct.unpack_from("<HH", d, off + 36 * i + 32)
            self.anims[nm] = (st, ln)
        self.txt = d[off + 36 * na:]
        self.dir = os.path.dirname(path)
        self.sheet = {}

    def first_pattern(self, name):
        st, ln = self.anims[name]
        return int(re.search(r"P(\d+)", self.txt[st:st + ln].decode("latin1")).group(1))

    def sheetimg(self, i):
        if i not in self.sheet:
            nm = self.names[i]
            p = render_map.find_ci(self.dir, nm if nm.lower().endswith(".bmp") else nm + ".bmp")
            self.sheet[i] = Image.open(p).convert("P") if p else None
        return self.sheet[i]

    def draw(self, img, X, Y, pat, hflip):
        h2, frames = self.pats[pat]
        for f in frames:
            sh, key, x, y, w, h, ox, oy = self.frames[f]
            im = self.sheetimg(sh)
            if im is None:
                continue
            crop = im.crop((x, y, x + w, y + h))
            mask = crop.point(lambda v, k=key: 0 if v == k else 255).convert("L")
            rgb = crop.convert("RGB")
            if hflip:
                rgb, mask = rgb.transpose(Image.FLIP_LEFT_RIGHT), mask.transpose(Image.FLIP_LEFT_RIGHT)
                dx = X - (ox + w)
            else:
                dx = X + ox
            img.paste(rgb, (dx, Y + oy - h2), mask)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("map_no", type=int)
    ap.add_argument("stage_no", type=int)
    ap.add_argument("-o", "--output")
    ap.add_argument("--root", default=os.path.join(fsroot.gamedata(), "FS"))
    a = ap.parse_args()
    out = a.output or os.path.join(PORT, "out", "m1_units_map%02d_stage%03d.png" % (a.map_no, a.stage_no))
    mapdir = os.path.join(a.root, "MAP")
    m = render_map.parse_map(open(os.path.join(mapdir, "STAGE%02d.MAP" % a.map_no), "rb").read())
    W, H = m["w"], m["h"]
    L, T, R, B = m["hdr"][4:8]
    OX, OY = -32 * (L - T), -16 * (L + T)
    Wp, Hp = max(640, 32 * ((R - B) - (L - T))), max(480, 16 * ((R + B) - (L + T)))
    tiles = list(tile_order(W, H))
    assert len(tiles) == len(m["cells"])
    cell_at = {ab: k for k, ab in enumerate(tiles)}
    # sheets: colour key = top-left pixel
    sheets = []
    for nm in m["names"]:
        im = Image.open(render_map.find_ci(mapdir, nm)).convert("P")
        key = im.getpixel((0, 0))
        sheets.append((im.convert("RGB"), im.point(lambda v, k=key: 0 if v == k else 255).convert("L")))
    M, TOP = 160, 60
    img = Image.new("RGB", (Wp + 2 * M, Hp + 2 * M + TOP), (32, 32, 32))
    rows = collections.defaultdict(list)
    for k, (ta, tb) in enumerate(tiles):
        rows[ta + tb].append((ta, tb, m["cells"][k]))
    recs = parse_stage.parse(open(os.path.join(a.root, "DATA", "STAGE%03d.DAT" % a.stage_no), "rb").read())["records"]
    units = collections.defaultdict(list)
    for r in recs:
        units[r["x"] + r["y"]].append(r)
    apds = {}

    def parts(t, flag):
        for ta, tb, c in sorted(rows.get(t, [])):
            ax, ay = 32 * (ta - tb) + OX, 16 * (ta + tb) + OY - 8 * c.height
            for (bi, fl, sx0, sy0, sx1, sy1, ox, oy) in c.parts:
                if fl == flag:
                    rgb, mask = sheets[bi]
                    box = (sx0, sy0, sx1, sy1)
                    img.paste(rgb.crop(box), (ax + ox + M, ay + oy + M + TOP), mask.crop(box))

    skipped = []
    for t in range(2 * (W + H)):
        parts(t, 0)
        for r in units.get(t, []):
            x, y = r["x"], r["y"]
            k = cell_at.get((x, y))
            if k is None:
                skipped.append((r["unit_id"], "no cell at (%d,%d)" % (x, y)))
                continue
            if r["race"] == 68 or (r["state"] == 10 and r["mode"] != 7):
                continue                                        # invisible placeholder (engine draws nothing)
            wx, wy = 32 * (x - y) + OX, 16 * (x + y) + OY - 8 * m["cells"][k].height
            d = r["side"]                                       # word 3 = facing, not team
            name = ("F." if d in (0, 1) else "B.") + ("HIDE" if r["state"] == 10 else "STAND")
            if r["race"] not in apds:
                apds[r["race"]] = Apd(render_map.find_ci(os.path.join(a.root, "SPRITE"), "CHAR_%02dA.APD" % r["race"]))
            ap_ = apds[r["race"]]
            ap_.draw(img, wx + M, wy + M + TOP, ap_.first_pattern(name), d in (1, 2))
            dr = ImageDraw.Draw(img)
            cx, cy = wx + M, wy + M + TOP
            dr.polygon([(cx, cy - 16), (cx + 32, cy), (cx, cy + 16), (cx - 32, cy)], outline=(255, 255, 0))
            dr.text((cx - 6, cy + 18), str(r["unit_id"]), fill=(255, 255, 255))
        parts(t, 1)
    ImageDraw.Draw(img).rectangle([M, M + TOP, M + Wp, M + TOP + Hp], outline=(255, 0, 0))   # world rect (scroll limits)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out)
    print(out, img.size, "world %dx%d" % (Wp, Hp), "skipped:", skipped)


if __name__ == "__main__":
    main()
