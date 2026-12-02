"""Match original captures (bgstage.py) against a port frame sequence (farland --stage N [--fs2] --units 999 with FARLAND_STAGE_FRAMES / FARLAND_STAGE_SCROLL /
FARLAND_STAGE_EVERY=<prefix>) and report the best frame per capture.

  python bgmatch.py ORIG.png PREFIX [--tol 24] [--save out.png]
Score = fraction of the 640 x 480 pixels whose channel difference exceeds --tol, per frame; prints the best 3 frames.  With --save the best frame is written
as orig | port | diff mask."""
import argparse
import glob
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
    ap.add_argument('prefix')
    ap.add_argument('--tol', type=int, default=24)
    ap.add_argument('--save')
    ap.add_argument('--mask', help='x0,y0,x1,y1: only score this rectangle')
    a = ap.parse_args()
    o = load(a.orig)
    frames = sorted(glob.glob(a.prefix + '_*.bmp'))
    box = [int(v) for v in a.mask.split(',')] if a.mask else [0, 0, 640, 480]
    res = []
    for f in frames:
        p = load(f)
        d = np.abs(o - p).max(axis=2)[box[1]:box[3], box[0]:box[2]] > a.tol
        res.append((float(d.mean()), f))
    res.sort()
    for sc, f in res[:3]:
        print('%.4f %s' % (sc, f))
    if a.save and res:
        p = load(res[0][1])
        d = (np.abs(o - p).max(axis=2) > a.tol)
        mask = np.stack([d * 255] * 3, axis=2)
        Image.fromarray(np.concatenate([o, p, mask], axis=1).astype('uint8')).save(a.save)


if __name__ == '__main__':
    main()
