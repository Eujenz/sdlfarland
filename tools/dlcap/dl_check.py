#!/usr/bin/env python3
"""check_all step: display lists of the port against the goldens recorded from the original (docs/testing/display-list.md).

  python tools/dlcap/dl_check.py [--exe build3/farland.exe] [--all] [--only ID,ID] [--timing] [--calibrate] [--keep DIR]

Scenes are listed in tests/golden/dl_scenes.json ("gate": true = in the default fast subset).  Every scene runs the port headless in its own process
(offscreen, --turbo, drawn but not presented), all in parallel, then dlcmp.py compares each with its golden.  One result line per scene, one
first-divergence block on failure.  exit 0 = pass.  --all runs the full set, --timing adds the motion duration report (never fails),
--calibrate prints the port_ms each scene needs (the virtual time of the last golden event plus 2 s)."""
import argparse
import glob
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import hashlib
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..'))
import dlcmp  # noqa: E402
import fsroot  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
GOLD = os.path.join(ROOT, 'tests', 'golden')


def seq_data(sc, tmp):
    """scratch data dir of a battle-step scene: junctions to gamedata/FS, SAVE30 = the layout with the dummy pool parked (tests/golden/<seq>.save30.dat)"""
    data = os.path.join(tmp, 'd_' + sc['id'])
    os.makedirs(os.path.join(data, 'SAVE'), exist_ok=True)
    gd = os.path.join(fsroot.gamedata(), 'FS')
    for sub in os.listdir(gd):
        if sub.upper() == 'SAVE':
            continue
        src = os.path.join(gd, sub)
        if os.path.isdir(src):
            subprocess.run(['cmd', '/c', 'mklink', '/J', os.path.normpath(os.path.join(data, sub)).replace('/', chr(92)), os.path.normpath(src).replace('/', chr(92))], check=True, stdout=subprocess.DEVNULL)
        else:
            shutil.copyfile(src, os.path.join(data, sub))
    shutil.copyfile(os.path.join(GOLD, sc['seq'] + '.layout'), os.path.join(data, 'SAVE', 'SAVE30.DAT'))
    return data


def run_scene(sc, exe, tmp, env, timeout=180):
    out = os.path.join(tmp, sc['id'] + '.dl')
    if sc.get('seq'):    # one injected spell cast (tools/dlcap/dlbattle.py): real-time game logic on the virtual clock, drawn
        data = seq_data(sc, tmp)
        e = dict(env, FARLAND_TEST_SEQ=os.path.join(GOLD, sc['seq'] + '.seq'), FARLAND_SAVE_DIR=os.path.join(data, 'SAVE'), FARLAND_TURBO='1')
        t = time.time()
        subprocess.run([exe, data, '--load', '30', '--turbo', '--dl', out, '--max-ms', str(sc['port_ms'])], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=e,
                       timeout=timeout, stdin=subprocess.DEVNULL)
        return out, time.time() - t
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


CACHE = os.path.join(ROOT, 'out', 'dl_cache')


def exe_key(exe):
    h = hashlib.sha1()
    with open(exe, 'rb') as f:
        h.update(f.read())
    return h.hexdigest()[:16]


def work(sc, exe, ekey, tmp, env, timing, calibrate, keep):
    """port log of one scene (cached by the exe hash and the scene definition) and its comparison; returns (rc, text lines, frames, seconds)"""
    L = []
    key = hashlib.sha1((ekey + json.dumps(sc, sort_keys=True)).encode()).hexdigest()[:16]
    cached = os.path.join(CACHE, '%s_%s.dl' % (sc['id'], key))
    t = time.time()
    if os.path.exists(cached):
        out, how = cached, 'cached'
    else:
        out, _ = run_scene(sc, exe, tmp, env)
        how = 'run'
        if os.path.exists(out):
            os.makedirs(CACHE, exist_ok=True)
            for old in glob.glob(os.path.join(CACHE, sc['id'] + '_*.dl')):
                os.remove(old)
            shutil.copyfile(out, cached)
            out = cached
    if not os.path.exists(out):
        return 1, ['dl_check %s: port wrote no display list -> FAIL' % sc['id']], 0, 0
    spec = dict(dlcmp.DEFAULT_SPEC)
    sp = os.path.join(GOLD, sc.get('spec', sc.get('golden', sc['id'])) + '.spec.json')
    if os.path.exists(sp):
        spec.update(json.load(open(sp)))
    gold = os.path.join(GOLD, sc.get('golden', sc['id']) + '.dl.gz')
    r = dlcmp.compare(gold, out, spec)
    ok = not r['div'] and not r['sdiv'] and not r.get('eo')
    known = sc.get('known')
    rc = 0 if (ok or known) else 1
    L.append('dl_check %s: %s %.1f s, %d frames, events %d/%d, sprite sync bad %d of %d -> %s' % (
        sc['id'], how, time.time() - t, r['port_frames'], r['matched_events'], r['golden_events'], r['sync_bad'], r['sync_points'],
        'PASS' if ok else ('KNOWN' if known else 'FAIL')))
    if known and not ok:
        L.append('  known: %s' % known)
    if r['div']:
        d = r['div']
        L.append('  first event divergence #%d: golden %s | port %s' % (d[1], dlcmp.show(d[2]), dlcmp.show(d[3])))
    if r.get('eo'):
        L.append('  effect sprite order %s: golden %s | port %s' % r['eo'])
    if r['sdiv']:
        k, fa, fb, oa, ob = r['sdiv']
        L.append('  first sprite divergence at sync %d: golden-only %s | port-only %s' % (k, oa[:3], ob[:3]))
    if timing or spec.get('timing_gate'):
        rows, summ = dlcmp.timing(gold, out, spec)
        bad = [x for x in rows if x[6] == 'OUT']
        L.append('  timing: %d segments, %d outside the band (golden %d / port %d segments)' % (len(rows), len(bad), summ['golden_segments'], summ['port_segments']))
        for x in bad[:8]:
            L.append('    %s #%d: original %d ms, port %d ms, displacement %s / %s' % x[:6])
        if bad and spec.get('timing_gate') and not known:
            rc = 1
    if calibrate:
        ge = dlcmp.events(dlcmp.load(gold), spec)
        pe = dlcmp.events(dlcmp.load(out), spec)
        n = min(len(ge), len(pe))
        pf = dlcmp.load(out)
        L.append('  calibrate: matched %d events, last at port ms %d' % (n, pf[pe[n - 1][1]]['t'] if n else 0))
    if keep:
        os.makedirs(keep, exist_ok=True)
        shutil.copyfile(out, os.path.join(keep, sc['id'] + '.dl'))
    return rc, L, r['port_frames'], 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', default=os.path.join(ROOT, 'build3', 'farland.exe'))
    ap.add_argument('--all', action='store_true')
    ap.add_argument('--only')
    ap.add_argument('--timing', action='store_true')
    ap.add_argument('--calibrate', action='store_true')
    ap.add_argument('--no-cache', action='store_true')
    ap.add_argument('--keep')
    a = ap.parse_args()
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    scenes = json.load(open(os.path.join(GOLD, 'dl_scenes.json')))
    if a.only:
        ids = a.only.split(',')
        scenes = [s for s in scenes if s['id'] in ids]
    elif not a.all:
        scenes = [s for s in scenes if s.get('gate')]
    if a.no_cache:
        shutil.rmtree(CACHE, ignore_errors=True)
    tmp = tempfile.mkdtemp(prefix='dl_check_')
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy')
    for d in ('C:/msys64/ucrt64/bin', '/c/msys64/ucrt64/bin', '/ucrt64/bin'):
        if os.path.isdir(d):
            env['PATH'] = d + os.pathsep + env.get('PATH', '')
    exe = os.path.abspath(a.exe)
    ekey = exe_key(exe)
    rc, t0, frames = 0, time.time(), 0
    try:
        with ProcessPoolExecutor(max_workers=min(len(scenes), os.cpu_count() or 4) or 1) as ex:
            futs = [ex.submit(work, sc, exe, ekey, tmp, env, a.timing, a.calibrate, a.keep) for sc in scenes]
            for f in futs:
                r, lines, fr, _ = f.result()
                rc |= r
                frames += fr
                print(chr(10).join(lines))
        print('dl_check: %d scenes, %d port frames, wall %.1f s -> %s' % (len(scenes), frames, time.time() - t0, 'PASS' if rc == 0 else 'FAIL'))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return rc


if __name__ == '__main__':
    sys.exit(main())
