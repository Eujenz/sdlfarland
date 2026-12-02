"""V23: summarise v23odds.py output: per configuration the observed share of dodged / plain / critical weapon attacks of the ORIGINAL against the chance the
HitRoll formula (0x4074f4: p = max(base, 1) x facing / state factor, chance = max(1, p * A / D) %) predicts from the guest's own AGR words.

  python v23oddsum.py out/v23/odds1.jsonl [...]"""
import json
import math
import sys
from collections import defaultdict


def expected(att_f, def_f, state, A, D, base=3):
    p = max(base, 1)
    if state in (1, 3, 4, 5, 8):
        p *= 3
    elif att_f == def_f:
        p *= 2
    elif att_f != (def_f ^ 3):
        p += p // 2
    return min(100, max(1, int(p * A / D))) if A > 0 else 1


def main():
    recs = defaultdict(list)
    for f in sys.argv[1:]:
        for ln in open(f):
            r = json.loads(ln)
            if r['dhp'] is not None:
                recs[r['cfg']].append(r)
    print('%-9s %4s | %-31s | %-31s' % ('config', 'n', 'crit (observed / expected, z)', 'dodge (observed / expected, z)'))
    for cfg, rs in recs.items():
        vals = sorted({r['dhp'] for r in rs if r['dhp'] > 0})
        plain = vals[0] if vals else 0
        crit_min = plain * 1.3
        n = len(rs)
        nm = sum(1 for r in rs if r['dhp'] == 0)
        nc = sum(1 for r in rs if r['dhp'] > crit_min)
        ec = ed = 0.0
        for r in rs:
            pc = expected(r['af'], r['tf'], r['state'], r['A'], r['D']) / 100.0
            pd = 0.0 if r['state'] in (1, 3, 4, 5, 8) else expected(r['af'], r['tf'], 0, r['D'], r['A']) / 100.0
            ec += pc * (1 - pd)
            ed += pd

        def z(o, e):
            p = e / n
            sd = math.sqrt(n * p * (1 - p)) or 1
            return (o - e) / sd
        print('%-9s %4d | %3d / %6.1f = %5.1f%% / %5.1f%%  z %+5.2f | %3d / %6.1f = %5.1f%% / %5.1f%%  z %+5.2f   damages %s' % (
            cfg, n, nc, ec, 100.0 * nc / n, 100.0 * ec / n, z(nc, ec), nm, ed, 100.0 * nm / n, 100.0 * ed / n, z(nm, ed), vals))


if __name__ == '__main__':
    main()
