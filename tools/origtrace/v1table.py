"""Per-segment table for docs/archive/verify/v1-fs2.md from out/v1/{o,p,d}_NAME.* (see v1sum_fs2.py).

  python v1table.py out/v1 NAME [NAME ...]     -> markdown rows: segment | events (page counts) | pages orig/port | aligned | differing |
                                                  only orig | only port | battle snapshots (orig/port/compared/differing)

`differing` counts aligned pages with a unit / face / bgm / var / camera / sprite difference (timing and palette excluded)."""
import json
import os
import sys
import collections

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v1sum_fs2 as v1sum  # noqa: E402


def events(path):
    c = collections.OrderedDict()
    last = None
    for line in open(path, encoding='utf-8'):
        try:
            r = json.loads(line)
        except ValueError:
            continue
        if r.get('mode') == 'script' and r.get('say'):
            k = (r['ev'], r.get('pc'))
            if k != last:
                c[r['ev']] = c.get(r['ev'], 0) + 1
                last = k
    return c


def main():
    d = sys.argv[1]
    for name in sys.argv[2:]:
        df = os.path.join(d, 'dn_%s.txt' % name)
        if not os.path.exists(df):
            print('| %s | (no diff) |' % name)
            continue
        r = v1sum.parse(df)
        o = events(os.path.join(d, 'o_%s.jsonl' % name))
        ev = ','.join('%d' % k for k in o) or '-'
        differing = len({(k[0], k[1], pc) for k, pcs in r['groups'].items() for pc in pcs})
        print('| %s | %s | %d / %d | %d | %d | %d | %d | %d / %d / %d / %d |' % (
            name, ev, r['pages'][0], r['pages'][1], r['cmp'][0], differing, r['only_o'], r['only_p'],
            r['battle'][0], r['battle'][1], r['bcmp'][0], r['bcmp'][1]))


if __name__ == '__main__':
    main()
