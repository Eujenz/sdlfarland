"""V22: find popup / dialog boxes (long black vertical + horizontal edges of the Win95 bevel) in a 640 x 480 frame.
  python v22box.py FRAME [--dac]  ->  list of (x0, y0, x1, y1) boxes whose right black edge is >= 20 px long"""
import sys

import numpy as np
from PIL import Image


def boxes(path, dac=False):
    a = np.asarray(Image.open(path).convert('RGB')).astype(int)
    if dac:
        a = (a * 63 // 255) * 4
    blk = (a.sum(axis=2) == 0)
    res = []
    H, W = blk.shape
    # vertical black runs
    for x in range(W):
        y = 0
        while y < H:
            if blk[y, x]:
                y0 = y
                while y < H and blk[y, x]:
                    y += 1
                if y - y0 >= 30:
                    res.append((x, y0, y - 1))
            else:
                y += 1
    # pair a vertical run with a horizontal black run ending at its bottom
    out = []
    for x, y0, y1 in res:
        x0 = x
        while x0 > 0 and blk[y1, x0 - 1]:
            x0 -= 1
        if x - x0 >= 30:
            out.append((x0, None, x, y1, y0))
    return out


if __name__ == '__main__':
    for b in boxes(sys.argv[1], '--dac' in sys.argv):
        print(b)
