#!/usr/bin/env python3
"""check_all step: display lists of the port against the goldens recorded from the original (docs/display-list.md).

  python tools/dlcap/dl_check.py [--exe build3/farland.exe] [--all] [--only ID,ID] [--timing] [--calibrate] [--keep DIR]

Scenes are listed in tests/golden/dl_scenes.json ("gate": true = in the default fast subset).  Every scene runs the port headless in its own process
(offscreen, --turbo, drawn but not presented), all in parallel, then dlcmp.py compares each with its golden.  One result line per scene, one
first-divergence block on failure.  exit 0 = pass.  --all runs the full set, --timing adds the motion duration report (never fails),
--calibrate prints the port_ms each scene needs (the virtual time of the last golden event plus 2 s)."""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..'))
import dlcmp  # noqa: E402
import fsroot  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
GOLD = os.path.join(ROOT, 'tests', 'golden')


def run_scene(sc, exe, tmp, env, timeout=180):
    out = os.path.join(tmp, sc['id'] + '.dl')
    game_dir = os.path.join(fsroot.gamedata(), 'FS2' if sc['game'] == 2 else 'FS')
    cmd = [exe, game_dir, '--event', str(sc['event']), '--label', sc.get('label', 'begin'), '--play', '--autoplay', '--turbo', '--ro-data',
           '--dl', out, '--max-ms', str(sc['port_ms'])] + sc.get('args', [])
    if sc['game'] == 2:
        cmd.append('--fs2')
    sdir = os.path.join(tmp, 's_' + sc['id'])
    os.makedirs(sdir, exist_ok=True)
    e = dict(env, FARLAND_SAVE_DIR=sdir)
    t = time.time()
    subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=e, timeout=timeout, stdin=subprocess.DEVNULL)
    return out, time.time() - t


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', default=os.path.join(ROOT, 'build3', 'farland.exe'))
    ap.add_argument('--all', action='store_true')
    ap.add_argument('--only')
    ap.add_argument('--timing', action='store_true')
    ap.add_argument('--calibrate', action='store_true')
    ap.add_argument('--keep')
    a = ap.parse_args()
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    scenes = json.load(open(os.path.join(GOLD, 'dl_scenes.json')))
    if a.only:
        ids = a.only.split(',')
        scenes = [s for s in scenes if s['id'] in ids]
    elif not a.all:
        scenes = [s for s in scenes if s.get('gate')]
    tmp = tempfile.mkdtemp(prefix='dl_check_')
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy')
    for d in ('C:/msys64/ucrt64/bin', '/c/msys64/ucrt64/bin', '/ucrt64/bin'):
        if os.path.isdir(d):
            env['PATH'] = d + os.pathsep + env.get('PATH', '')
    exe = os.path.abspath(a.exe)
    rc, t0 = 0, time.time()
    try:
        with ThreadPoolExecutor(max_workers=min(len(scenes), os.cpu_count() or 4) or 1) as ex:
            futs = [(sc, ex.submit(run_scene, sc, exe, tmp, env)) for sc in scenes]
            results = [(sc, f.result()) for sc, f in futs]
        wall = time.time() - t0
        tot_frames = 0
        for sc, (out, dt) in results:
            if not os.path.exists(out):
                print('dl_check %s: port wrote no display list -> FAIL' % sc['id'])
                rc = 1
                continue
            spec = dict(dlcmp.DEFAULT_SPEC)
            sp = os.path.join(GOLD, sc.get('spec', sc.get('golden', sc['id'])) + '.spec.json')
            if os.path.exists(sp):
                spec.update(json.load(open(sp)))
            gold = os.path.join(GOLD, sc.get('golden', sc['id']) + '.dl.gz')
            r = dlcmp.compare(gold, out, spec)
            tot_frames += r['port_frames']
            ok = not r['div'] and not r['sdiv']
            known = sc.get('known')
            rc |= 0 if (ok or known) else 1
            print('dl_check %s: %.1f s, %d frames, events %d/%d, sprite sync bad %d of %d -> %s' % (
                sc['id'], dt, r['port_frames'], r['matched_events'], r['golden_events'], r['sync_bad'], r['sync_points'], ('PASS' if ok else ('KNOWN' if known else 'FAIL'))))
            if known and not ok:
                print('  known: %s' % known)
            if r['div']:
                d = r['div']
                print('  first event divergence #%d: golden %s | port %s' % (d[1], dlcmp.show(d[2]), dlcmp.show(d[3])))
            if r['sdiv']:
                k, fa, fb, oa, ob = r['sdiv']
                print('  first sprite divergence at sync %d: golden-only %s | port-only %s' % (k, oa[:3], ob[:3]))
            if a.timing or spec.get('timing_gate'):
                rows, summ = dlcmp.timing(gold, out, spec)
                bad = [x for x in rows if x[6] == 'OUT']
                print('  timing: %d segments, %d outside the band (golden %d / port %d segments)' % (len(rows), len(bad), summ['golden_segments'], summ['port_segments']))
                for x in bad[:8]:
                    print('    %s #%d: original %d ms, port %d ms, displacement %s / %s' % x[:6])
                if bad and spec.get('timing_gate'):
                    rc = 1
            if a.calibrate:
                ge = dlcmp.events(dlcmp.load(gold), spec)
                pe = dlcmp.events(dlcmp.load(out), spec)
                n = min(len(ge), len(pe))
                pf = dlcmp.load(out)
                print('  calibrate: matched %d events, last at port ms %d' % (n, pf[pe[n - 1][1]]['t'] if n else 0))
            if a.keep:
                os.makedirs(a.keep, exist_ok=True)
                shutil.copyfile(out, os.path.join(a.keep, sc['id'] + '.dl'))
        print('dl_check: %d scenes, %d port frames, wall %.1f s -> %s' % (len(results), tot_frames, wall, 'PASS' if rc == 0 else 'FAIL'))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return rc


if __name__ == '__main__':
    sys.exit(main())
