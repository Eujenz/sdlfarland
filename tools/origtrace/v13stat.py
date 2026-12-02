"""V13 hit-rate check of the status spells: the original's landed / missed samples per spell against the port's expectation.

  python v13stat.py out/v13/o14.log out/v13/p14.log out/v13/p14_steps.json

For every step of a status spell (main target = the first changed-or-listed slot of the port replay) the port replay gives, over its K RNG offsets, the
share p of offsets in which the state of the main target changes; the original gives one sample (landed 0 / 1).  Per spell the table adds up the
original's hits and the port's expected hits (sum of p) over all samples of that spell (the single steps and the `rep` steps) and prints the
two-sided binomial tail (normal approximation) so that a wrong sign of the E_att - E_def term would show as a large deviation."""
import collections
import json
import math
import sys

sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from v3cmp import parse_orig, parse_dry  # noqa: E402


def main():
    orig = parse_orig(sys.argv[1])
    dry = parse_dry(sys.argv[2])
    steps = json.load(open(sys.argv[3]))
    per = collections.defaultdict(lambda: [0, 0, 0.0, 0.0])      # spell -> [samples, orig hits, port expected hits, variance]
    for n in sorted(set(orig) & set(dry)):
        st = steps[n - 1]
        if st['tkind'] != 'e':
            continue
        o = orig[n]
        main = st['pool'][st.get('pool_main', 0)]
        # status samples only: spells whose replay ever changes the state of the main target
        ps = [any(t[0] == main and t[3] != t[4] for t in d['tg']) for d in dry[n].values()]
        if not any(ps):
            continue
        p = sum(ps) / len(ps)
        u = o['units'].get(main)
        hit = 1 if u and u['st'][0] != u['st'][1] else 0
        r = per[st['id']]
        r[0] += 1
        r[1] += hit
        r[2] += p
        r[3] += p * (1 - p)
    print('spell  samples  orig landed  port expected  (z)')
    for sid, (n, h, e, v) in sorted(per.items()):
        z = (h - e) / math.sqrt(v) if v > 0 else 0.0
        print('%5d  %7d  %11d  %13.2f  %+.2f' % (sid, n, h, e, z))


if __name__ == '__main__':
    main()
