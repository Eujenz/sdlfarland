"""Render the port's frame of the SAME injected scene that `bgstage.py --spawn` makes the ORIGINAL play (LOAD_MAP n; SPAWN_SPRITE obj; ANIM; SCROLL_UNIT; FADE_IN)
and compare it with an original capture.

  python objport.py --game 1 --stage 1 --spawn char_02f,1001,28,19,EVENTA --orig out/obj/o_1_0.png --out out/obj/cmp.png [--exe build3/farland.exe] [--ms 6000]

The port plays the event file of a private copy of the game data (out/objlive/<FS|FS2>, made once, never written back) whose `begin` label points at the
tail (the same bytes bgstage.build puts into the injection) and takes a --shots frame at the end.  The port frame is passed through the DOSBox 6-bit DAC
mapping `(v * 63 / 255) * 4` (docs/formats/map-palette.md) before it is compared: prints the fraction of pixels that differ by more than --tol per channel
over the whole frame and over the bounding box of the pixels that differ between two port runs of different builds (--exe2)."""
import argparse
import glob
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..'))
import bgstage  # noqa: E402
import fsroot   # noqa: E402

BASE = fsroot.base()
REPO = os.path.dirname(os.path.dirname(HERE))


def dac(a):
    return ((a * 63) // 255) * 4


def data_copy(game):
    src = os.path.join(BASE, 'gamedata', 'FS2' if game == 2 else 'FS')
    dst = os.path.join(REPO, 'out', 'objlive', 'FS2' if game == 2 else 'FS')
    if not os.path.isdir(dst):
        shutil.copytree(src, dst)
    return dst


def port_frames(exe, game, stage, spawn, ms, tag, every):
    exe = os.path.abspath(exe)
    gd = data_copy(game)
    ev = 'event13.dat' if game == 2 else 'EVENT01.DAT'
    inj = tempfile.mkdtemp(prefix='objport')
    try:
        bgstage.build(game, inj, [stage], 4000, 500, os.path.abspath(exe), spawn)
        shutil.copyfile(os.path.join(inj, ev), os.path.join(gd, 'DATA', ev))
    finally:
        shutil.rmtree(inj, ignore_errors=True)
    shots = os.path.join(REPO, 'out', 'objlive', 'shots_' + tag)
    shutil.rmtree(shots, ignore_errors=True)
    os.makedirs(shots)
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', FARLAND_SAVE_DIR=shots, PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'])
    subprocess.run([exe, gd] + (['--fs2'] if game == 2 else []) + ['--event', '13' if game == 2 else '1', '--label', 'begin', '--shots', shots, str(every), '--max-ms',
                    str(ms)], env=env, timeout=180, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    fr = sorted(glob.glob(os.path.join(shots, '*.bmp')) + glob.glob(os.path.join(shots, '*.png')))
    if not fr:
        raise SystemExit('no port frame written to ' + shots)
    out = []
    for f in fr:
        im = Image.open(f).convert('RGB')
        out.append(np.asarray(im.resize((640, 480)) if im.size != (640, 480) else im).astype(int))
    return out


def best_frame(frames, o, box, tol):
    """the port frame (DAC-mapped) closest to the original capture inside `box` (x0, y0, x1, y1)"""
    x0, y0, x1, y1 = box
    best = None
    for k, fr in enumerate(frames):
        q = dac(fr)
        sc = float((np.abs(o[y0:y1, x0:x1] - q[y0:y1, x0:x1]).max(axis=2) > tol).mean())
        if best is None or sc < best[0]:
            best = (sc, k, q)
    return best


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', type=int, required=True)
    ap.add_argument('--stage', type=int, required=True)
    ap.add_argument('--spawn', required=True)
    ap.add_argument('--orig')
    ap.add_argument('--out', required=True)
    ap.add_argument('--ms', type=int, default=3000)
    ap.add_argument('--tol', type=int, default=4)
    ap.add_argument('--exe', default=os.path.join(REPO, 'build3', 'farland.exe'))
    ap.add_argument('--exe2', help='second build (before the change) to compare against')
    ap.add_argument('--every', type=int, default=50, help='port frame spacing in ms of virtual time')
    ap.add_argument('--box', default='0,0,640,480', help='x0,y0,x1,y1: score only this rectangle (the objects)')
    a = ap.parse_args()
    box = [int(v) for v in a.box.split(',')]
    o = np.asarray(Image.open(a.orig).convert('RGB').resize((640, 480))).astype(int) if a.orig else None
    rows = []
    res = {}
    for tag, exe in (('new', a.exe), ('old', a.exe2)):
        if not exe:
            continue
        fr = port_frames(exe, a.game, a.stage, a.spawn, a.ms, tag, a.every)
        if o is not None:
            sc, k, q = best_frame(fr, o, box, a.tol)
            print('%s build: best frame %d (%d ms): %.4f of the pixels in the box differ > %d per channel' % (tag, k, k * a.every, sc, a.tol))
        else:
            q = dac(fr[-1])
        res[tag] = q
        rows.append(q)
    if 'old' in res:
        d = np.abs(res['new'] - res['old']).max(axis=2) > 0
        print('new vs old build (best frames): %d pixels differ' % int(d.sum()))
    if o is not None:
        rows.append(o)
    Image.fromarray(np.concatenate(rows, axis=1).astype('uint8')).save(a.out)


if __name__ == '__main__':
    main()
