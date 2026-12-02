"""Render ONE port frame of a map background at a given frame count and compare it with an original capture.

  python bgport.py --game 2 --stage 69 --frames 387 --orig out/bg2c/o_69_0.png --out out/m69/a.png [--around 1] [--exe build3/farland.exe]
Frames are 50 ms of virtual time apart (FARLAND_STAGE_FRAMES), camera 0,0, no units (like a script LOAD_MAP).  --around k also tries frames +-k and
prints the fraction of pixels (tol 24) that differ for each; the best one is written side by side (orig | port | mask) to --out."""
import argparse
import os
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot  # noqa: E402  (data root: FS_BASE, walk up, or the main checkout of a worktree)
BASE = fsroot.base()


def load(p):
    im = Image.open(p).convert('RGB')
    return np.asarray(im.resize((640, 480)) if im.size != (640, 480) else im).astype(int)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', type=int, required=True)
    ap.add_argument('--stage', type=int, required=True)
    ap.add_argument('--frames', type=int, required=True)
    ap.add_argument('--orig', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--around', type=int, default=0)
    ap.add_argument('--tol', type=int, default=24)
    ap.add_argument('--scroll', default='0,0')
    ap.add_argument('--exe', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'build3', 'farland.exe'))
    a = ap.parse_args()
    gd = os.path.join(BASE, 'gamedata', 'FS2' if a.game == 2 else 'FS')
    o = load(a.orig)
    best = None
    tmp = tempfile.mkdtemp(prefix='bgport')
    for d in range(-a.around, a.around + 1):
        shot = os.path.join(tmp, 'x%d.bmp' % d)
        env = dict(os.environ, SDL_VIDEODRIVER='offscreen', FARLAND_STAGE_SCROLL=a.scroll, FARLAND_STAGE_FRAMES=str(a.frames + d),
                   PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'])
        subprocess.run([a.exe, gd] + (['--fs2'] if a.game == 2 else []) + ['--stage', str(a.stage), '--units', '999', '--shot', shot],
                       env=env, timeout=120, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        p = load(shot)
        m = np.abs(o - p).max(axis=2) > a.tol
        sc = float(m.mean())
        print('frames %d: %.4f' % (a.frames + d, sc))
        if best is None or sc < best[0]:
            best = (sc, p, m)
        os.remove(shot)
    os.rmdir(tmp)
    sc, p, m = best
    mask = np.stack([m * 255] * 3, axis=2)
    Image.fromarray(np.concatenate([o, p, mask], axis=1).astype('uint8')).save(a.out)


if __name__ == '__main__':
    main()
