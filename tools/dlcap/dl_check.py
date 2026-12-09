#!/usr/bin/env python3
"""check_all step: EVENT06 `begin` display list of the port against the golden recorded from the original.

  python tools/dlcap/dl_check.py [--exe build3/farland.exe] [--golden tests/golden/fs1_event06_begin.dl.gz] [--keep OUT.dl]

Runs the port headless (offscreen, --turbo, drawn but not presented), writes the display list and hands both to dlcmp.py.
Prints one result line (plus one first-divergence block on failure).  exit 0 = pass."""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..'))
import dlcmp  # noqa: E402
import fsroot  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', default=os.path.join(ROOT, 'build3', 'farland.exe'))
    ap.add_argument('--golden', default=os.path.join(ROOT, 'tests', 'golden', 'fs1_event06_begin.dl.gz'))
    ap.add_argument('--spec', default=os.path.join(ROOT, 'tests', 'golden', 'fs1_event06_begin.spec.json'))
    ap.add_argument('--keep')
    ap.add_argument('--max-ms', default='64000')
    a = ap.parse_args()
    game_dir = os.path.join(fsroot.gamedata(), 'FS')
    tmp = tempfile.mkdtemp(prefix='dl_check_')
    out = os.path.join(tmp, 'p.dl')
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy', FARLAND_SAVE_DIR=tmp)
    for d in ('C:/msys64/ucrt64/bin', '/c/msys64/ucrt64/bin', '/ucrt64/bin'):
        if os.path.isdir(d):
            env['PATH'] = d + os.pathsep + env.get('PATH', '')
    cmd = [os.path.abspath(a.exe), game_dir, '--event', '6', '--play', '--autoplay', '--turbo', '--ro-data', '--dl', out, '--max-ms', a.max_ms]
    try:
        t = time.time()
        subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=env, timeout=120, stdin=subprocess.DEVNULL)
        dt = time.time() - t
        if not os.path.exists(out):
            print('dl_check: port wrote no display list -> FAIL')
            return 1
        if a.keep:
            shutil.copyfile(out, a.keep)
        spec = dict(dlcmp.DEFAULT_SPEC)
        if os.path.exists(a.spec):
            import json
            spec.update(json.load(open(a.spec)))
        r = dlcmp.compare(a.golden, out, spec)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    ok = not r['div'] and not r['sdiv']
    print('dl_check: port run %.1f s, %d frames, events %d/%d matched, sprite sync %d bad %d of %d -> %s' % (
        dt, r['port_frames'], r['matched_events'], r['golden_events'], r['sync_bad'], r['sync_bad'], r['sync_points'], 'PASS' if ok else 'FAIL'))
    if r['div']:
        d = r['div']
        print('  first event divergence #%d: golden %s | port %s' % (d[1], dlcmp.show(d[2]), dlcmp.show(d[3])))
    if r['sdiv']:
        k, fa, fb, oa, ob = r['sdiv']
        print('  first sprite divergence at sync %d: golden-only %s | port-only %s' % (k, oa[:3], ob[:3]))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
