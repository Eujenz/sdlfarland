"""V23: compare the original's see-through captures (v23seecam.py: o_see<opt>_<dx>_<dy>.png) with the port's (v23seeport.py: p_see / p_nosee_<dx>_<dy>.png,
already mapped through the 6-bit DAC).  Per camera offset: the changed-pixel mask the option makes (on vs off) in the original and in the port, their overlap,
the parity (camera x + camera y + x + y) of the mask pixels, and the full-frame difference of the option-on frames.

  python v23seecmp.py DIR [--cam 352,336] [--offs 0,0 1,0 ...]"""
import argparse
import os

from PIL import Image


def load(p):
    im = Image.open(p).convert('RGB')
    return im.size, im.load()


def mask(a, b, box, tol=0):
    m = set()
    for y in range(box[1], box[3]):
        for x in range(box[0], box[2]):
            pa, pb = a[x, y], b[x, y]
            if max(abs(pa[i] - pb[i]) for i in range(3)) > tol:
                m.add((x, y))
    return m


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('dir')
    ap.add_argument('--cam', default='352,336')
    ap.add_argument('--box', default='80,310,160,420', help='window x0,y0,x1,y1 at the first camera (moves with the camera offset)')
    ap.add_argument('--offs', nargs='*', default=['0,0', '1,0', '0,1', '1,1', '3,2'])
    a = ap.parse_args()
    cx, cy = [int(v) for v in a.cam.split(',')]
    for off in a.offs:
        dx, dy = [int(v) for v in off.split(',')]
        d = a.dir
        sz, o1 = load(os.path.join(d, 'o_see1_%d_%d.png' % (dx, dy)))
        _, o0 = load(os.path.join(d, 'o_see0_%d_%d.png' % (dx, dy)))
        psz, p1 = load(os.path.join(d, 'p_see_%d_%d.png' % (dx, dy)))
        _, p0 = load(os.path.join(d, 'p_nosee_%d_%d.png' % (dx, dy)))
        if sz != psz:
            print(off, 'size differs', sz, psz)
            continue
        b0 = [int(v) for v in a.box.split(',')]
        box = (b0[0] - dx, b0[1] - dy, b0[2] - dx, b0[3] - dy)
        mo = mask(o1, o0, box, 8)
        mp = mask(p1, p0, box, 8)
        both = mo & mp
        par = lambda s: sum(1 for (x, y) in s if (cx + dx + cy + dy + x + y) % 2)
        base = mask(o0, p0, box, 24)
        on = mask(o1, p1, box, 24)
        # animation-independent check: inside the pixels where the option-off frames agree (same unit pose), the option-on frames must agree too
        agree = set((x, y) for y in range(box[1], box[3]) for x in range(box[0], box[2])) - base
        miss = agree & on
        changed = set(p for p in agree if max(abs(o1[p][i] - o0[p][i]) for i in range(3)) > 8)
        print('   inside the %d pixels where off-frames agree: option changes %d (original), on-frames differ in %d, odd-parity changed %d' % (
            len(agree), len(changed), len(miss), par(changed)))
        print('cam %d,%d  orig mask %d (odd-parity %d)  port mask %d (odd-parity %d)  both %d  only-orig %d  only-port %d | frame diff off %d on %d' % (
            cx + dx, cy + dy, len(mo), par(mo), len(mp), par(mp), len(both), len(mo - mp), len(mp - mo), len(base), len(on)))


if __name__ == '__main__':
    main()
