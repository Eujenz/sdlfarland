"""Pool several reference DBs (run.py output dirs) into one: python tools/origfarm/mergedb.py OUT_DIR TAG=DIR [TAG=DIR ...]

V33: the original's effect windows depend on the emulated CPU speed (DOSBox `cycles=max 105%` follows the host load: 4 farm workers measured
FS1 c38 3.98 s, 1 worker 3.93 s).  There is no single "true" window, so the reference is the pool of the conditions that were really measured;
every run keeps a `setting` tag (the TAG given here) so a later reader can split them again.  Nothing is written to the source DBs.
"""
import json
import os
import sys


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    pool = {}
    for arg in sys.argv[2:]:
        tag, d = arg.split('=', 1)
        for fn in sorted(os.listdir(d)):
            if not fn.endswith('.json'):
                continue
            e = json.load(open(os.path.join(d, fn)))
            for r in e['runs']:
                r = dict(r)
                r.setdefault('setting', tag)
                pool.setdefault(e['id'], []).append(r)
    for sid, runs in sorted(pool.items()):
        json.dump(dict(id=sid, runs=runs), open(os.path.join(out, sid + '.json'), 'w'), indent=1)
        w = sorted(r['window_ms'] for r in runs if r.get('window_ms') is not None)
        print('%-12s %2d runs  %s' % (sid, len(w), '%d - %d' % (w[0], w[-1]) if w else '-'))


if __name__ == '__main__':
    main()
