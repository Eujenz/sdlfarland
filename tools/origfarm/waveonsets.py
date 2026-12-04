"""V35: the wave-onset pattern of the original (capture onsets, `wav` runs; origphases.py) against the port's (clean starts of the FXT log: portphases.py), ms from the wave-buffer set.

  py -3.12 tools/origfarm/waveonsets.py <orig results.json> <compare.json> [id,id,...]

The capture's onset detector needs the wave to play on for 0.25 s, so the port's restarts are reduced to the same kind of event (`clean`) before they are compared."""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import origphases as O                      # noqa: E402
import statistics                           # noqa: E402


def main():
    res = json.load(open(sys.argv[1]))['results']
    ph = {r['id']: r['ph'] for r in json.load(open(sys.argv[2]))}
    want = set(sys.argv[3].split(',')) if len(sys.argv) > 3 else None
    media = os.path.join(os.path.dirname(os.path.abspath(sys.argv[1])), '..', '..', 'origdb', 'media')
    by = {}
    for r in res:
        if r.get('ok') and r.get('wrows'):
            by.setdefault(r['id'], []).append(r)
    for sid, rs in sorted(by.items()):
        base = sid[:-1] if sid.endswith('w') else sid
        if want and base not in want:
            continue
        p = ph.get(base)
        if not p:
            continue
        game = 2 if base.startswith('fs2') else 1
        evs = [e for e in (O.run_events(r, media, p['wave0'], game) for r in rs) if e and e.get('onsets')]
        n = min(len(e['onsets']) for e in evs) if evs else 0
        om = [int(round(statistics.median([e['onsets'][k] - e['SET'] for e in evs]))) for k in range(n)]
        print('%-9s orig  n=%d %s' % (base, len(evs), om))
        print('%-9s port  clean %s (%d restarts) wave0 %s' % ('', p['clean'], len(p['restarts']), p['wave0']))
        print('%-9s       CLOCK %s FX1 %s S3 %s S4 %s' % ('', p['CLOCK'], p['FX1'], p['S3'], p['S4']))


if __name__ == '__main__':
    main()
