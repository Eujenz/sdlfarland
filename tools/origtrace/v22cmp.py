"""V22 pixel compare: original DOSBox capture vs port frame.  The port frame is first put through DOSBox's 6-bit DAC
(v * 63 / 255) * 4, then compared per channel; the original's pointer (a 32 x 32 box at --mask X,Y) can be ignored.

  python v22cmp.py ORIG.png PORT.bmp [--mask X,Y] [--out SIDE.png] [--tol 4]
prints: differing pixel fraction, bbox of the differences, and per-row bands; writes orig | port | diff when --out."""
import argparse
import sys

import numpy as np
from PIL import Image


def dac(a):
    return ((a.astype(int) * 63 // 255) * 4)


def load(p, port):
    a = np.asarray(Image.open(p).convert('RGB')).astype(int)
    if a.shape[:2] != (480, 640):
        a = np.asarray(Image.open(p).convert('RGB').resize((640, 480))).astype(int)
    return dac(a) if port else a


def compare(orig, port, mask=None, tol=4, out=None):
    o, p = load(orig, False), load(port, True)
    d = np.abs(o - p).max(axis=2) > tol
    if mask:
        x, y = mask
        d[max(0, y - 4):y + 28, max(0, x - 4):x + 20] = False
    n = int(d.sum())
    res = dict(frac=n / d.size, n=n)
    if n:
        ys, xs = np.nonzero(d)
        res['bbox'] = (int(xs.min()), int(ys.min()), int(xs.max()), int(ys.max()))
    if out:
        diff = np.zeros_like(o)
        diff[d] = (255, 0, 0)
        side = np.concatenate([o, p, diff], axis=1).astype('uint8')
        Image.fromarray(side).save(out)
    return res


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('orig')
    ap.add_argument('port')
    ap.add_argument('--mask')
    ap.add_argument('--out')
    ap.add_argument('--tol', type=int, default=4)
    a = ap.parse_args()
    m = tuple(int(v) for v in a.mask.split(',')) if a.mask else None
    print(compare(a.orig, a.port, m, a.tol, a.out))
