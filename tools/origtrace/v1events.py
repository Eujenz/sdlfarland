"""Per-event totals over a set of V1 segments (docs/archive/verify/v1-fs2.md).

  python v1events.py out/v1 NAME [NAME ...]

For every EVENT number: story pages the original showed (distinct pc per event in o_NAME.jsonl), pages without a port counterpart
(`ONLY IN ORIGINAL`), pages only the port has, pages with any difference, and pages with a difference after dropping two noise
classes: `unit 8 extra in port` (forced-victory artifact: the injected `complete` leaves the enemies alive in the port) and hp / maxhp /
mp of units >= 8 (enemy stats are rolled at spawn)."""
import collections
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v1sum_fs2 as v1sum  # noqa: E402


def main():
    d, segs = sys.argv[1], sys.argv[2:]
    pages, only_o, only_p = collections.Counter(), collections.Counter(), collections.Counter()
    diff, clean = collections.defaultdict(set), collections.defaultdict(set)
    for n in segs:
        r = v1sum.parse(os.path.join(d, 'dn_%s.txt' % n))
        last = None
        for line in open(os.path.join(d, 'o_%s.jsonl' % n), encoding='utf-8'):
            try:
                x = json.loads(line)
            except ValueError:
                continue
            if x.get('mode') == 'script' and x.get('say'):
                k = (x['ev'], x.get('pc'))
                if k != last:
                    pages[x['ev']] += 1
                    last = k
        for l in r['only_o_l']:
            m = re.search(r'ev(\d+)', l)
            if m:
                only_o[int(m.group(1))] += 1
        for l in r['only_p_l']:
            m = re.search(r'ev(\d+)', l)
            if m:
                only_p[int(m.group(1))] += 1
        for (ev, lab, t), pcs in r['groups'].items():
            e = int(ev[2:])
            for pc in pcs:
                diff[e].add((n, pc))
                m = re.match(r'unit (\d+)', t)
                uid = int(m.group(1)) if m else 0
                noise = bool(re.match(r'unit 8(#\d+)? extra in port', t)) or \
                    (bool(re.match(r'unit \d+(#\d+)?: (hp|maxhp|mp)[^s]*$', t)) and uid >= 8)
                if not noise:
                    clean[e].add((n, pc))
    print('| event | orig pages | no port counterpart | port-only pages | pages with any difference | ... after dropping noise |')
    print('|---|---|---|---|---|---|')
    for e in sorted(pages):
        print('| %d | %d | %d | %d | %d | %d |' % (e, pages[e], only_o[e], only_p[e], len(diff[e]), len(clean[e])))


if __name__ == '__main__':
    main()
