#!/usr/bin/env python3
"""Parse Farland Saga .APD animation files and export frames (see docs/formats/apd.md).

usage:
  dump_apd.py FILE.APD [--out-dir DIR] [--frames] [--text]
  dump_apd.py --all GAMEDATA_ROOT [--out-dir DIR]     # every APD of FS and FS2

Outputs (under <port>/out/apd/ by default): <name>_sheet.png = contact sheet of all
frame rectangles (anchor cross = sprite origin), <name>_patterns.png = patterns
composited from their frame lists. --frames also writes each frame as a PNG.
"""
import argparse
import os
import struct
import sys
import traceback

from PIL import Image, ImageDraw

PORT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_OUT = os.path.join(PORT, "out", "apd")


class Apd:
    pass


def cstr(b):
    return b.split(b"\0")[0].decode("cp950", "replace")


def parse(data):
    magic = data[:4]
    if magic not in (b"3DPA", b"2DPA"):
        raise ValueError("bad magic %r" % magic)
    a = Apd()
    a.magic = magic.decode()
    a.declared_size, a.nbmp, a.nframes, a.npat, a.nanim = struct.unpack_from("<IHHHH", data, 4)
    a.pat_slots = 256 if magic == b"3DPA" else 32
    pat_size = 8 + 2 * a.pat_slots
    off = 16
    a.bmps = [cstr(data[off + 256 * i:off + 256 * i + 256]).rstrip(".") for i in range(a.nbmp)]
    off += 256 * a.nbmp
    a.frames = []
    for i in range(a.nframes):
        bmp, key, x, y, w, h, ox, oy = struct.unpack_from("<BBHHHHhh", data, off + 20 * i)
        a.frames.append(dict(bmp=bmp, key=key, x=x, y=y, w=w, h=h, ox=ox, oy=oy))
    off += 20 * a.nframes
    a.patterns = []
    for i in range(a.npat):
        p = off + pat_size * i
        f0, f1, f2, cnt = struct.unpack_from("<HhHH", data, p)
        idx = list(struct.unpack_from("<%dH" % min(cnt, a.pat_slots), data, p + 8))
        a.patterns.append(dict(h0=f0, h1=f1, h2=f2, frames=idx))
    off += pat_size * a.npat
    ents = []
    for i in range(a.nanim):
        p = off + 36 * i
        name = cstr(data[p:p + 32])
        start, length = struct.unpack_from("<HH", data, p + 32)
        ents.append((name, start, length))
    off += 36 * a.nanim
    a.text_start = off
    text = data[off:]
    a.anims = []
    for name, s, l in ents:
        a.anims.append((name, text[s:s + l].decode("latin1")))
    a.text_len = sum(l for _, _, l in ents)
    a.end = off + a.text_len
    if a.end > len(data):
        raise ValueError("file truncated: need %d have %d" % (a.end, len(data)))
    a.trailing = len(data) - a.end
    return a


def find_ci(dirpath, name):
    low = name.lower()
    for f in os.listdir(dirpath):
        if f.lower() == low:
            return os.path.join(dirpath, f)
    return None


def frame_images(a, sprdir):
    sheets = []
    for nm in a.bmps:
        p = find_ci(sprdir, nm)
        sheets.append(Image.open(p).convert("P") if p else None)
    out = []
    for f in a.frames:
        im = sheets[f["bmp"]] if f["bmp"] < len(sheets) else None
        if im is None or f["w"] == 0 or f["h"] == 0:
            out.append(None)
            continue
        box = (f["x"], f["y"], f["x"] + f["w"], f["y"] + f["h"])
        crop = im.crop(box)
        mask = crop.point(lambda v, k=f["key"]: 0 if v == k else 255).convert("L")
        rgba = crop.convert("RGBA")
        rgba.putalpha(mask)
        out.append(rgba)
    return out


def contact(items, cols, cellw, cellh, bg=(48, 48, 64)):
    """items: list of (image_or_None, ox, oy, label)"""
    rows = (len(items) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * cellw, max(1, rows) * cellh), bg)
    d = ImageDraw.Draw(sheet)
    for n, (im, ox, oy, label) in enumerate(items):
        cx, cy = (n % cols) * cellw, (n // cols) * cellh
        ax, ay = cx + cellw // 2, cy + cellh * 2 // 3
        d.rectangle([cx, cy, cx + cellw - 1, cy + cellh - 1], outline=(80, 80, 100))
        if im is not None:
            sheet.paste(im.convert("RGB"), (ax + ox, ay + oy), im.split()[3])
        d.line([ax - 3, ay, ax + 3, ay], fill=(255, 0, 255))
        d.line([ax, ay - 3, ax, ay + 3], fill=(255, 0, 255))
        d.text((cx + 2, cy + 1), str(label), fill=(255, 255, 0))
    return sheet


def pattern_image(a, imgs, pat, size=(160, 160)):
    im = Image.new("RGBA", (size[0] * 2, size[1] * 2), (0, 0, 0, 0))
    ax, ay = size[0], size[1] * 3 // 2
    for fi in pat["frames"]:
        if fi < len(imgs) and imgs[fi] is not None:
            f = a.frames[fi]
            im.alpha_composite(imgs[fi], (ax + f["ox"], ay + f["oy"]))
    return im


def dump(path, outdir, frames=False, text=False):
    data = open(path, "rb").read()
    a = parse(data)
    base = os.path.splitext(os.path.basename(path))[0]
    imgs = frame_images(a, os.path.dirname(path))
    os.makedirs(outdir, exist_ok=True)
    mw = max([f["w"] for f in a.frames] + [16])
    mh = max([f["h"] for f in a.frames] + [16])
    cw = max(mw + 40, 72)
    ch = max(mh + 40, 72)
    cols = max(1, min(12, 1600 // cw))
    items = [(im, f["ox"], f["oy"], i) for i, (im, f) in enumerate(zip(imgs, a.frames))]
    if items:
        contact(items, cols, cw, ch).save(os.path.join(outdir, base + "_sheet.png"))
    pitems = []
    for i, p in enumerate(a.patterns):
        if p["frames"]:
            pi = pattern_image(a, imgs, p)
            pitems.append((pi, -pi.width // 2 + 0, -pi.height * 3 // 4, i))
    if pitems:
        pw, ph = pitems[0][0].size
        sheet = contact([(im, ox, oy, l) for im, ox, oy, l in pitems], max(1, min(8, 1600 // pw)), pw, ph)
        sheet.save(os.path.join(outdir, base + "_patterns.png"))
    if frames:
        fd = os.path.join(outdir, base + "_frames")
        os.makedirs(fd, exist_ok=True)
        for i, im in enumerate(imgs):
            if im is not None:
                im.save(os.path.join(fd, "%03d.png" % i))
    if text:
        print(path, a.magic, "bmps", a.bmps, "frames", a.nframes, "patterns", a.npat)
        for name, t in a.anims:
            print("  %s: %s" % (name, t.replace("\r\n", " | ")))
    return a


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("path", nargs="?")
    ap.add_argument("--all", metavar="ROOT")
    ap.add_argument("--out-dir", default=DEFAULT_OUT)
    ap.add_argument("--frames", action="store_true")
    ap.add_argument("--text", action="store_true")
    a = ap.parse_args()
    if a.all:
        ok = fail = nofiles = 0
        for g in ("FS", "FS2"):
            d = os.path.join(a.all, g, "SPRITE")
            for f in sorted(os.listdir(d)):
                if not f.upper().endswith(".APD"):
                    continue
                try:
                    ap_ = dump(os.path.join(d, f), os.path.join(a.out_dir, g), a.frames, a.text)
                    ok += 1
                    missing = [b for b in ap_.bmps if not find_ci(d, b)]
                    if missing:
                        nofiles += 1
                        print("note: %s/%s references missing bmp %s" % (g, f, missing))
                except Exception as e:
                    fail += 1
                    print("FAIL %s/%s: %r" % (g, f, e))
                    traceback.print_exc(limit=2)
        print("dumped %d ok, %d failed, %d with missing bmp" % (ok, fail, nofiles))
        return 1 if fail else 0
    if not a.path:
        ap.error("path or --all required")
    dump(a.path, a.out_dir, a.frames, a.text)


if __name__ == "__main__":
    sys.exit(main() or 0)
