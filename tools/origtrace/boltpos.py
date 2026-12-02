"""Where is the lightning picture of an original capture (bgbolt.py) relative to the cloud picture?

  python boltpos.py out/bolt/o_3_9.png --pic 3

Both are blitted into the same background layer, so (bolt x - cloud shift) mod width is independent of the rotation counter and of the
camera: it must equal the table x LX[pic] = {496, 0, 144, 0} (and bolt y - cloud y = LY[pic] = {48, 48, 192, 16}).  The script finds the
picture St16C..F (opaque, 6-bit DAC colours) and the cloud picture St16G in the capture by exhaustive matching on sampled pixels and prints
the two offsets."""
import argparse
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot  # noqa: E402

LX = [496, 0, 144, 0]
LY = [48, 48, 192, 16]


def dac(a):
    return ((a * 63) // 255) * 4


def load_bmp(name):
    p = os.path.join(fsroot.base(), 'gamedata', 'FS', 'MAP', name)
    return dac(np.asarray(Image.open(p).convert('RGB')).astype(int))


def best_pos(cap, img, xs, ys, nsamp=600, seed=1):
    """position (x, y) of img (h, w, 3) in cap that matches the most sampled pixels (tolerance 12 per channel), clipped to the screen"""
    rnd = np.random.default_rng(seed)
    h, w = img.shape[:2]
    sy = rnd.integers(0, h, nsamp)
    sx = rnd.integers(0, w, nsamp)
    best = (-1, None)
    for y in ys:
        for x in xs:
            cx, cy = x + sx, y + sy
            ok = (cx >= 0) & (cx < 640) & (cy >= 0) & (cy < 480)
            if ok.sum() < 60:
                continue
            d = np.abs(cap[cy[ok], cx[ok]] - img[sy[ok], sx[ok]]).max(axis=1) <= 12
            sc = d.mean() * min(1.0, ok.sum() / 200.0)
            if sc > best[0]:
                best = (sc, (x, y))
    return best


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('png')
    ap.add_argument('--pic', type=int, required=True)
    a = ap.parse_args()
    cap = np.asarray(Image.open(a.png).convert('RGB').resize((640, 480))).astype(int)
    pic = load_bmp('ST16%s.BMP' % 'CDEF'[a.pic])
    h, w = pic.shape[:2]
    sc, (px, py) = best_pos(cap, pic, range(-w + 20, 620, 2), range(-h + 20, 460, 2))
    # refine to the pixel
    sc, (px, py) = best_pos(cap, pic, range(px - 3, px + 4), range(py - 3, py + 4), nsamp=1500)
    print('picture %d (%dx%d) at screen (%d, %d), match %.2f' % (a.pic, w, h, px, py, sc))
    sky = load_bmp('ST16G.BMP')                      # 950 x 524, drawn rotated left by `rot` columns at (bgx, bgy), wrapping
    sh, sw = sky.shape[:2]
    best = (-1, None)
    rnd = np.random.default_rng(3)
    # the cap pixels away from the bolt picture, on the sky (y < 460), sampled
    pts = []
    while len(pts) < 500:
        x, y = int(rnd.integers(0, 640)), int(rnd.integers(0, 440))
        if px <= x < px + w and py <= y < py + h:
            continue
        pts.append((x, y))
    pts = np.array(pts)
    for off in range(0, sw):                         # off = (bgx - rot) mod width: screen x -> sky column (x - off) mod width
        for dy in range(-sh + 20, 100, 1):
            sy = pts[:, 1] - dy
            ok = (sy >= 0) & (sy < sh)
            if ok.sum() < 150:
                continue
            col = (pts[ok, 0] - off) % sw
            d = np.abs(cap[pts[ok, 1], pts[ok, 0]] - sky[sy[ok], col]).max(axis=1) <= 12
            s = d.mean()
            if s > best[0]:
                best = (s, (off, dy))
        if off % 100 == 0:
            print('.', end='', flush=True)
    print()
    sc2, (off, dy) = best
    print('sky: shift (bgx - rot) mod %d = %d, bgy = %d, match %.2f' % (sw, off, dy, sc2))
    dxp = (px - off) % sw
    print('bolt x - sky shift = %d (mod %d); table LX[%d] = %d; bolt y - bgy = %d, table LY = %d' % (dxp, sw, a.pic, LX[a.pic], py - dy, LY[a.pic]))


if __name__ == '__main__':
    main()
