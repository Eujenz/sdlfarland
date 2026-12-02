"""V16: run the cases of v16reach.py on the PORT (FARLAND_TEST_SEQ action -1 = reach dump, src/battle.c) and compare with the original's json.

  python v16port.py --cases out/v16/cases.json --layout out/v16/l14_SAVE30.DAT --orig out/v16/o_reach.json --exe build3/farland.exe --out out/v16/p_reach
Every step first puts all units back on the layout's tiles and equipment, then moves / pokes like the original driver."""
import argparse
import json
import os
import re
import struct
import subprocess
import sys

REC = 0x7c


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cases', required=True)
    ap.add_argument('--layout', required=True)
    ap.add_argument('--orig')
    ap.add_argument('--exe', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--data', default=os.path.join(os.environ.get('FS_BASE', '.'), 'gamedata', 'FS2'))
    a = ap.parse_args()
    cases = json.load(open(a.cases))
    d = open(a.layout, 'rb').read()
    hdr = struct.unpack_from('<I', d, 0)[0]
    base = {}
    for k in range(50):
        b = d[hdr + REC * k: hdr + REC * (k + 1)]
        if struct.unpack_from('<H', b, 0)[0]:
            base[k] = (struct.unpack_from('<i', b, 8)[0], struct.unpack_from('<i', b, 0xc)[0], struct.unpack_from('<4H', b, 0x14))
    sd = a.out + '_save'
    os.makedirs(sd, exist_ok=True)
    open(os.path.join(sd, 'SAVE30.DAT'), 'wb').write(d)
    lines = []
    for c in cases:
        sets = []
        for k, (x, y, eq) in base.items():
            sets += ['%d:x=%d' % (k, x), '%d:y=%d' % (k, y)]
            for f, v in zip(('wp', 'ar', 'a1', 'a2'), eq):
                sets.append('%d:%s=%d' % (k, f, v))
        for sl, (x, y) in c.get('units', {}).items():
            sets += ['%s:x=%d' % (sl, x), '%s:y=%d' % (sl, y)]
        sets += ['%d:x=%d' % (c['slot'], c['x']), '%d:y=%d' % (c['slot'], c['y'])]
        sets += c.get('sets', [])
        lines.append('1 2 3 %d -1 %d %d %s' % (c['slot'], c['x'], c['y'], ' '.join(sets)))
    seq = a.out + '_seq.txt'
    open(seq, 'w').write('\n'.join(lines) + '\n')
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy', FARLAND_TEST_SEQ=seq, FARLAND_SAVE_DIR=os.path.abspath(sd))
    env['PATH'] = 'C:/msys64/ucrt64/bin;' + env['PATH']
    r = subprocess.run([a.exe, a.data, '--fs2', '--load', '30', '--turbo', '--nodraw', '--max-ms', '600000'], env=env, capture_output=True, text=True, timeout=600)
    out = r.stderr + r.stdout
    res = {}
    for ln in out.splitlines():
        m = re.match(r'REACHROW (\d+) (-?\d+) (.*)', ln)
        if m:
            n = int(m.group(1))
            res.setdefault(cases[n - 1]['name'], []).append([int(v) for v in m.group(3).split()])
    json.dump(res, open(a.out + '.json', 'w'))
    print('port cases', len(res))
    if a.orig:
        o = json.load(open(a.orig))
        bad = 0
        for name, rows in res.items():
            if name not in o or 'rows' not in o[name]:
                continue
            orows = o[name]['rows']
            diff = [(dy - 10, dx - 10, orows[dy][dx], rows[dy][dx]) for dy in range(21) for dx in range(21) if orows[dy][dx] != rows[dy][dx]]
            print('%-14s %s  (%d cells differ)' % (name, 'MATCH' if not diff else 'DIFF', len(diff)))
            if diff:
                bad += 1
                print('   (dy, dx, original, port):', diff[:16])
        print('cases with differences:', bad)


if __name__ == '__main__':
    main()
