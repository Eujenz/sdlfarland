"""V28: frame-by-frame comparison of an effect, original (DOSBox AVI) against the port (FARLAND_ATKSHOTS frames every 100 ms of game time).

  python v28fcmp.py <avi> <port shot prefix e.g. out/v28/pshots_b/a001_> <t_lo> <t_hi> [--tol 8] [--sheet out.png] [--rows 8]

The port frame k is `k * 100` ms after the effect's STAGE 3 start.  The original's start is unknown to +-0.3 s (key delivery, load pause), so the
offset T0 in [t_lo, t_hi] (seconds of the AVI) is searched: for every T0 the share of pixels that differ by more than --tol (per channel, after the
DOSBox 6-bit DAC `(v * 63 / 255) * 4` is applied to the port frame) is averaged over all port frames; the best T0 and the per-frame shares are
printed.  --sheet writes original | port | difference rows of the frames at that T0 (every --rows-th frame)."""
import argparse
import glob
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v28avi as V  # noqa: E402


def load_port(prefix):
    fs = sorted(glob.glob(prefix + '*.bmp'))
    out = []
    for f in fs:
        a = np.asarray(Image.open(f).convert('RGB')).astype(np.int16)
        out.append(((a * 63) // 255) * 4)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('avi')
    ap.add_argument('prefix')
    ap.add_argument('t_lo', type=float)
    ap.add_argument('t_hi', type=float)
    ap.add_argument('--tol', type=int, default=8)
    ap.add_argument('--sheet')
    ap.add_argument('--every', type=int, default=4)
    ap.add_argument('--scale', type=int, default=2)
    a = ap.parse_args()
    pf = load_port(a.prefix)
    fps = V.fps_of(a.avi)
    dur = len(pf) * 0.1
    sc = a.scale
    orig = {}
    for k, fr in V.frames_iter(a.avi, a.t_lo, a.t_hi + dur + 0.2, 1):
        orig[k] = fr.astype(np.int16)
    pfs = [p[::sc, ::sc] for p in pf]

    def share(o, p):
        return float((np.abs(o[::sc, ::sc] - p).max(axis=2) > a.tol).mean())
    best = None
    ks = sorted(orig)
    step_t = 1.0 / fps
    t = a.t_lo
    res = []
    while t <= a.t_hi:
        tot = []
        for i, p in enumerate(pfs):
            k = int(round((t + i * 0.1) * fps))
            if k not in orig:
                tot.append(1.0)
            else:
                tot.append(share(orig[k], p))
        m = float(np.mean(tot))
        res.append((m, t, tot))
        t += step_t * 2
    res.sort(key=lambda r: r[0])
    m, t0, tot = res[0]
    print('best T0 %.3f s: mean diff %.2f %% over %d frames' % (t0, m * 100, len(pfs)))
    print('per-frame diff %%:', ' '.join('%.1f' % (x * 100) for x in tot))
    if a.sheet:
        rows = []
        for i in range(0, len(pfs), a.every):
            k = int(round((t0 + i * 0.1) * fps))
            if k not in orig:
                continue
            o = orig[k][::4, ::4].astype(np.uint8)
            p = pf[i][::4, ::4].astype(np.uint8)
            d = (np.abs(orig[k][::4, ::4] - pf[i][::4, ::4]).max(axis=2) > a.tol).astype(np.uint8) * 255
            rows.append(np.concatenate([o, p, np.stack([d] * 3, axis=2)], axis=1))
        Image.fromarray(np.concatenate(rows, axis=0)).save(a.sheet)


if __name__ == '__main__':
    main()
