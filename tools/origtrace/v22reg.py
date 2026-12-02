"""V22: compare a REGION of an original capture with a port frame (DOSBox 6-bit DAC applied to the port) and print the count of differing pixels
plus the best (dx, dy) shift of the port against the original.

  python v22reg.py ORIG.png PORT.bmp X0,Y0,X1,Y1 [--tol 4] [--zoom OUT.png]
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v22cmp import load  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('orig')
    ap.add_argument('port')
    ap.add_argument('box')
    ap.add_argument('--tol', type=int, default=4)
    ap.add_argument('--zoom')
    a = ap.parse_args()
    x0, y0, x1, y1 = [int(v) for v in a.box.split(',')]
    o, p = load(a.orig, False), load(a.port, True)
    d = np.abs(o[y0:y1, x0:x1] - p[y0:y1, x0:x1]).max(axis=2) > a.tol
    best = None
    for dy in range(-4, 5):
        for dx in range(-4, 5):
            q = p[y0 + dy:y1 + dy, x0 + dx:x1 + dx]
            n = int((np.abs(o[y0:y1, x0:x1] - q).max(axis=2) > a.tol).sum())
            if best is None or n < best[0]:
                best = (n, dx, dy)
    print('diff px %d of %d, best shift of port: dx %d dy %d -> %d' % (int(d.sum()), d.size, best[1], best[2], best[0]))
    if a.zoom:
        w, h = x1 - x0, y1 - y0
        im = Image.new('RGB', (w * 4 + 8, h * 2))
        im.paste(Image.fromarray(o[y0:y1, x0:x1].astype('uint8')).resize((w * 2, h * 2), Image.NEAREST), (0, 0))
        im.paste(Image.fromarray(p[y0:y1, x0:x1].astype('uint8')).resize((w * 2, h * 2), Image.NEAREST), (w * 2 + 8, 0))
        im.save(a.zoom)


main()
