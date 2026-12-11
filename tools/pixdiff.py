"""Pixel diff of original captures against port --shots frames (docs/archive/verify/v6-v11.md).

  python tools/pixdiff.py ORIG_DIR PORT_DIR OUT_DIR [--tol 24] [--limit 0.02]

Pairs files by stem (orig NAME.png, port NAME.bmp / .png).  Score = fraction of the 640 x 480 pixels whose channel
difference exceeds --tol (0 = identical).  Pairs above --limit get a side-by-side PNG (orig | port | diff mask)
in OUT_DIR.  Prints one line per pair and a summary; exit code 0 always."""
import argparse
import os
import sys

import numpy as np
from PIL import Image


def load(p):
    im = Image.open(p).convert('RGB')
    if im.size != (640, 480):
        im = im.resize((640, 480))
    return np.asarray(im).astype(int)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('orig')
    ap.add_argument('port')
    ap.add_argument('out')
    ap.add_argument('--tol', type=int, default=24)
    ap.add_argument('--limit', type=float, default=0.02)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)

    def stems(d):
        r = {}
        for f in os.listdir(d):
            s, e = os.path.splitext(f)
            if e.lower() in ('.png', '.bmp'):
                r[s] = os.path.join(d, f)
        return r
    o, p = stems(a.orig), stems(a.port)
    for k in sorted(set(o) & set(p)):
        A, B = load(o[k]), load(p[k])
        d = np.abs(A - B).max(axis=2)
        mask = d > a.tol
        score = mask.mean()
        mean = np.abs(A - B).mean()
        flag = 'MISMATCH' if score > a.limit else 'ok'
        print('%-28s score %.4f  mean|d| %.2f  %s' % (k, score, mean, flag))
        if score > a.limit:
            vis = np.zeros((480, 640 * 3, 3), np.uint8)
            vis[:, :640] = A
            vis[:, 640:1280] = B
            vis[:, 1280:][mask] = (255, 0, 0)
            vis[:, 1280:][~mask] = (A[~mask] // 3).astype(np.uint8)
            Image.fromarray(vis).save(os.path.join(a.out, k + '_orig_port_diff.png'))
    for k in sorted(set(o) ^ set(p)):
        print('%-28s only in %s' % (k, 'orig' if k in o else 'port'))


if __name__ == '__main__':
    main()
