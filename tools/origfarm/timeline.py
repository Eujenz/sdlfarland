"""Print the guest-time timeline of a run.py result that recorded watch words (wrows): every change, ms from the first one.

  python tools/origfarm/timeline.py <results.json> [--id fs2-s73w] [--rep N]"""
import json
import sys


def main():
    res = json.load(open(sys.argv[1]))['results']
    ident = sys.argv[sys.argv.index('--id') + 1] if '--id' in sys.argv else None
    rep = int(sys.argv[sys.argv.index('--rep') + 1]) if '--rep' in sys.argv else None
    for r in res:
        if (ident and r['id'] != ident) or (rep is not None and r['rep'] != rep) or not r.get('ok'):
            continue
        print('==', r['id'], 'rep', r['rep'], 'window', r.get('window_ms'))
        prev, g0 = None, None
        for g, v in r['wrows']:
            g0 = g if g0 is None else g0
            d = {k: (hex(x) if x > 9 else x) for k, x in v.items() if prev is None or prev.get(k) != x}
            print('%6d' % (g - g0), d)
            prev = v


if __name__ == '__main__':
    main()
