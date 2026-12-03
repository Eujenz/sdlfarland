"""Per-step windows (guest ms) of results files side by side: min / median / max of each, and the deviation of the later files from the first.

  python tools/origfarm/cmpruns.py base.json new.json [more.json]  [--tol 40]
"""
import json
import statistics
import sys


def load(p):
    d = json.load(open(p))
    by = {}
    for r in d['results']:
        if r.get('ok') and r.get('window_ms') is not None:
            by.setdefault(r['id'], []).append(r['window_ms'])
    return d, by


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    tol = int(sys.argv[sys.argv.index('--tol') + 1]) if '--tol' in sys.argv else 40
    if '--tol' in sys.argv:
        args.remove(sys.argv[sys.argv.index('--tol') + 1])
    docs = [load(p) for p in args]
    ids = sorted(set().union(*[set(b) for _, b in docs]))
    print('%-12s' % 'step' + ''.join('%28s' % p.split('/')[-1][:26] for p in args))
    bad = 0
    for i in ids:
        row = '%-12s' % i
        ref = statistics.median(docs[0][1][i]) if i in docs[0][1] else None
        for k, (_, b) in enumerate(docs):
            w = b.get(i)
            if not w:
                row += '%28s' % '-'
                continue
            med = statistics.median(w)
            flag = ''
            if k and ref is not None and abs(med - ref) > tol:
                flag = ' !'
                bad += 1
            row += '%28s' % ('n%d %d / %d / %d%s' % (len(w), min(w), med, max(w), flag))
        print(row)
    for p, (d, _) in zip(args, docs):
        print('%s: wall %.1f s, %d tasks, %d workers' % (p, d['wall_s'], d['tasks'], d['workers']))
    print('steps off by more than %d ms vs the first file: %d' % (tol, bad))


if __name__ == '__main__':
    main()
