"""Replay one DB step of the original in the port and save a frame every few ms (FARLAND_ATKSHOTS / FARLAND_ATKSHOTS_MS), then print the mean colour
trace of those frames next to the FXT palette events (game ms).  No emulator.

  python tools/origfarm/portshots.py <db id e.g. fs1-c9-pal> <jobs.json> [--ms 10] [--exe build3/farland.exe] [--out out/v31/pshots]

Output: <out>/trace.json = [[game ms, R, G, B, luma], ...] (frames downscaled to 160x120) and the PAL / STAGE lines of the port log."""
import argparse
import glob
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compare  # noqa: E402
import farm     # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('id')
    ap.add_argument('job')
    ap.add_argument('--ms', type=int, default=10)
    ap.add_argument('--exe', default='build3/farland.exe')
    ap.add_argument('--out', default=os.path.join(farm.OUT, 'pshots'))
    ap.add_argument('--tag', default='ps')
    a = ap.parse_args()
    import shutil
    from PIL import Image
    import numpy as np
    shutil.rmtree(a.out, ignore_errors=True)
    os.makedirs(a.out, exist_ok=True)
    os.environ['FARLAND_ATKSHOTS'] = os.path.abspath(a.out)
    os.environ['FARLAND_ATKSHOTS_MS'] = str(a.ms)
    job = json.load(open(a.job))
    st = next(s for s in job['steps'] if s['id'] == a.id)
    sn = job['snapshots'][st['snapshot']]
    steps_f, layout = compare.abspath(sn['steps']), compare.abspath(sn['layout'])
    steps = json.load(open(steps_f))
    n = next(i for i, s in enumerate(steps, 1) if s['name'] == st['step'])
    db = json.load(open(os.path.join(farm.DB, a.id + '.json')))
    plan = next(r['plan'] for r in db['runs'] if r.get('plan'))
    snap = json.load(open(os.path.join(farm.SNAPS, st['snapshot'], 'snap.json')))
    log = compare.run_port(sn['game'], steps_f, layout, {n: plan}, snap['park'], {n}, compare.abspath(a.exe), a.tag, 0)
    rows = []
    for f in glob.glob(os.path.join(a.out, '*.bmp')):
        t = int(re.search(r'_(\d+)\.bmp', f).group(1))
        im = np.asarray(Image.open(f).convert('RGB').resize((160, 120))).reshape(-1, 3)
        m = im.mean(0)
        rows.append([t, round(float(m[0]), 1), round(float(m[1]), 1), round(float(m[2]), 1), round(float(im.mean()), 1)])
    rows.sort()
    json.dump(rows, open(os.path.join(a.out, 'trace.json'), 'w'))
    for ln in open(log, errors='replace'):
        if re.match(r'FXT \d+ \d+ (PAL|STAGE|CLOCK)', ln):
            print(ln.rstrip())


if __name__ == '__main__':
    main()
