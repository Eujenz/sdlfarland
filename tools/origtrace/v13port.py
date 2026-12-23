"""V13 port side: replay the steps the original ran (v13drive.py log + parking tiles) in the port and print the SEQ / DRY lines.

  python v13port.py --steps out/v13/l14_steps.json --olog out/v13/o14.log --park out/v13/o14_park.json \
        --layout out/v13/l14_SAVE30.DAT --data out/v13/fs2data --exe build3/farland.exe --out out/v13/p14 [--only 3,4] [--k 80]

--data is a data dir whose SAVE folder is private (a scratch dir of directory junctions to gamedata/FS2 + a copy of FS.EXE): the layout is written
there as SAVE30.DAT with the dummy pool moved to the parking tiles, then `farland --load 30` runs FARLAND_TEST_SEQ (src/battle.c seq_update).
The seq lines carry every position the original placed (target, extras, friends) as slot:x= / slot:y= sets plus the hp / st sets."""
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
    ap.add_argument('--steps', required=True)
    ap.add_argument('--olog', required=True)
    ap.add_argument('--park', required=True)
    ap.add_argument('--layout', required=True)
    ap.add_argument('--data', required=True)
    ap.add_argument('--exe', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--only')
    ap.add_argument('--k', type=int, default=80)
    ap.add_argument('--timeout', type=int, default=600)
    ap.add_argument('--game', type=int, default=2)
    ap.add_argument('--trace', action='store_true', help='V18: also write the port state trace <out>.jsonl (step numbers renumbered to the original steps)')
    ap.add_argument('--turbo', type=int, default=1, help='0 = real-time run (frame-accurate timing for traces)')
    ap.add_argument('--vclock', action='store_true', help='virtual-clock mode (--vclock: real-time game logic on a virtual clock, no waiting; docs/testing/vclock.md); needs --turbo 0')
    a = ap.parse_args()
    steps = json.load(open(a.steps))
    park = json.load(open(a.park))
    plans = {}
    for ln in open(a.olog):
        m = re.match(r'PLAN (\d+) (.*)', ln)
        if m:
            plans[int(m.group(1))] = json.loads(m.group(2))
    only = {int(x) for x in a.only.split(',')} if a.only else None
    # the driver may have chosen another caster (friend steps): the comparison needs the real actor per step
    json.dump([dict(st, actor=plans[n]['actor']) if n in plans else st for n, st in enumerate(steps, 1)], open(a.out + '_steps.json', 'w'))
    # layout with parked pool
    d = bytearray(open(a.layout, 'rb').read())
    hdr = struct.unpack_from('<I', d, 0)[0]
    pool = steps[0]['pool']
    base = {int(k): v for k, v in steps[0]['base'].items()}
    for sl, (x, y) in zip(pool, park):
        struct.pack_into('<ii', d, hdr + REC * sl + 8, x, y)
        struct.pack_into('<h', d, hdr + REC * sl + 0x34, steps[0]['pool_mgr'])
    os.makedirs(os.path.join(a.data, 'SAVE'), exist_ok=True)
    open(os.path.join(a.data, 'SAVE', 'SAVE30.DAT'), 'wb').write(d)
    # seq file; the n-th line = step n of the original (the port numbers its steps by line, so keep only the planned ones in order)
    lines, order = [], []
    prev = {}
    for n, st in enumerate(steps, 1):
        p = plans.get(n)
        if p is None or (only and n not in only):
            continue
        sets = []
        pos = {}
        for sl in prev:
            pos[sl] = tuple(base[sl]) if sl in base else tuple(park[pool.index(sl)])
        for sl, xy in p['place'].items():
            pos[int(sl)] = tuple(xy)
        for sl, (x, y) in sorted(pos.items()):
            sets += ['%d:x=%d' % (sl, x), '%d:y=%d' % (sl, y)]
        sets += p['sets']
        prev = {int(k): 1 for k in p['place']}
        r = p['rng']
        lines.append('%d %d %d %d %d %d %d %s' % (r[0], r[1], r[2], p['actor'], p['id'], p['tx'], p['ty'], ' '.join(sets)))
        order.append(n)
    seq = a.out + '_seq.txt'
    open(seq, 'w').write('\n'.join(lines) + '\n')
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy', FARLAND_TEST_SEQ=seq, FARLAND_TEST_SEQ_K=str(a.k),
               FARLAND_SAVE_DIR=os.path.join(a.data, 'SAVE'))
    env['PATH'] = 'C:/msys64/ucrt64/bin;' + env['PATH']
    r = subprocess.run([a.exe, a.data] + (['--fs2'] if a.game == 2 else []) + ['--load', '30'] + (['--turbo', '--nodraw'] if a.turbo else []) + (['--vclock'] if a.vclock else []) + (['--trace', a.out + '_raw.jsonl'] if a.trace else []) + ['--max-ms', '3000000'], env=env,
                       capture_output=True, text=True, timeout=a.timeout)
    out = r.stderr + r.stdout
    # renumber the port's lines (1..len) back to the original's step numbers
    def ren(m):
        return m.group(1) + str(order[int(m.group(2)) - 1]) + m.group(3)
    res = []
    for ln in out.splitlines():
        if ln.startswith(('SEQ ', 'DRY ', 'DRYB ', 'DRYU ', 'FXT ')):
            ln = re.sub(r'^(SEQ |DRYB |DRYU |DRY )(\d+)( )', ren, ln)
            res.append(ln)
    open(a.out + '.log', 'w').write('\n'.join(res) + '\n')
    if a.trace and os.path.exists(a.out + '_raw.jsonl'):
        # V18: the port trace with the step key renumbered from the replay line to the original's step number
        import json as _j
        with open(a.out + '_raw.jsonl') as fi, open(a.out + '.jsonl', 'w') as fo:
            for ln in fi:
                try:
                    d_ = _j.loads(ln)
                except ValueError:
                    continue
                if d_.get('step') and 0 < d_['step'] <= len(order):
                    d_['step'] = order[d_['step'] - 1]
                fo.write(_j.dumps(d_) + '\n')
    print(len(res), 'lines ->', a.out + '.log')


if __name__ == '__main__':
    main()
