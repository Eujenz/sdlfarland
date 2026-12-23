#!/usr/bin/env python3
"""Per-class palette grade timelines of two state traces (original vs port), schema docs/testing/state-trace.md.

  python tools/palcmp.py orig.jsonl port.jsonl [--ev N] [--min-ms 150]

`palg` = grade in percent of the master colour for the classes [ui 0x10-0x1f, map 0x20-0x8f, chars 0x90-0xcf,
units 0xd0-0xef].  Every class is segmented on its own into excursions (<= 90 dim, >= 110 bright; one per run of samples
inside one event; samples of mode 'scene' are skipped like tools/origtrace/diff.py does), and the excursions of the two
sides are listed per class and event in order with start (ms since the event file started), duration and extreme.
Unlike diff.py (which merges the classes) this shows which class lingers longer in one side."""
import argparse
import json
import sys

CLASSES = ('ui', 'map', 'chars', 'units')


def load(p):
    out = []
    for line in open(p, encoding='utf-8'):
        line = line.strip()
        if line:
            try:
                out.append(json.loads(line))
            except ValueError:
                pass
    return out


def excursions(tr, min_ms):
    """{(ev, class): [(start, dur, extreme, kind)]}"""
    res = {}
    cur = [None] * 4
    last_t = [None] * 4

    def close(c, ev, end):
        e = cur[c]
        if e and end - e[1] >= min_ms:
            res.setdefault((e[0], CLASSES[c]), []).append((e[1], end - e[1], e[2], e[3]))
        cur[c] = None

    for r in tr:
        g = r.get('palg')
        if not g or r.get('mode') == 'scene':
            continue
        ev, t = r.get('ev'), r.get('evt', 0)
        for c in range(4):
            v = g[c]
            kind = 'dim' if v <= 90 else 'bright' if v >= 110 else None
            e = cur[c]
            if e and (kind != e[3] or ev != e[0] or t < e[1]):
                close(c, e[0], last_t[c] if last_t[c] is not None and last_t[c] >= e[1] else e[1])
                e = None
            if kind and not e:
                cur[c] = [ev, t, v, kind]
            elif kind:
                e[2] = min(e[2], v) if kind == 'dim' else max(e[2], v)
            last_t[c] = t
    for c in range(4):
        if cur[c]:
            close(c, cur[c][0], last_t[c] if last_t[c] is not None else cur[c][1])
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('orig')
    ap.add_argument('port')
    ap.add_argument('--ev', type=int)
    ap.add_argument('--min-ms', type=int, default=150)
    a = ap.parse_args()
    eo, ep = excursions(load(a.orig), a.min_ms), excursions(load(a.port), a.min_ms)
    keys = sorted(set(eo) | set(ep), key=lambda k: (k[0] if k[0] is not None else -1, CLASSES.index(k[1])))
    tot = {c: [0, 0] for c in CLASSES}
    for k in keys:
        if a.ev is not None and k[0] != a.ev:
            continue
        lo, lp = eo.get(k, []), ep.get(k, [])
        print('ev%s %-5s' % k)
        for i in range(max(len(lo), len(lp))):
            o = lo[i] if i < len(lo) else None
            p = lp[i] if i < len(lp) else None
            f = lambda e: ('%-6s %6.1fs for %5.1fs ext %3d' % (e[3], e[0] / 1000., e[1] / 1000., e[2])) if e else '-' * 33
            print('   orig %s | port %s' % (f(o), f(p)))
            tot[k[1]][0] += o[1] if o else 0
            tot[k[1]][1] += p[1] if p else 0
    print('total excursion time per class (s): ' + ', '.join('%s orig %.1f port %.1f' % (c, v[0] / 1000., v[1] / 1000.) for c, v in tot.items()))


if __name__ == '__main__':
    sys.exit(main())
