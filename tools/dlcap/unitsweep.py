#!/usr/bin/env python3
"""Run unitcmp over every b<N>.dl / b<N>_port.dl pair of a batch directory and cluster the differences:
per (signature, side, kind) where kind = 'offmap' (world y < 200: parked units off the battlefield), 'newpos' (a position only one side draws at all),
'pattern' (a position both sides draw, with a pattern / flip / level only one side shows)."""
import sys, os, glob, json, re, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import unitcmp

d = sys.argv[1]
steps = json.load(open(os.path.join(sys.argv[1], '_steps.json') if os.path.exists(os.path.join(sys.argv[1], '_steps.json')) else
                   os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'out', 'origfarm', 'lay', 't1_steps.json')))   # dlbatch writes _steps.json
cl = collections.defaultdict(list)
n = 0
for f in sorted(glob.glob(os.path.join(d, 'b*_port.dl')), key=lambda s: int(re.findall(r'b(\d+)_port', s)[0])):
    k = int(re.findall(r'b(\d+)_port', f)[0])
    o, on = unitcmp.load(os.path.join(d, 'b%d.dl' % k))
    p, pn = unitcmp.load(f)
    n += 1
    for sig in set(o) | set(p):
        for side, A, B in (('port', p.get(sig, {}), o.get(sig, {})), ('orig', o.get(sig, {}), p.get(sig, {}))):
            posB = {(s[1], s[2]) for s in B}
            for s in set(A) - set(B):
                kind = 'offmap' if s[2] < 200 else ('pattern' if (s[1], s[2]) in posB else 'newpos')
                cl[(sig, (on.get(sig) or pn.get(sig))[:24], side, kind)].append((k, steps[k - 1]['name'], s))
print('%d steps' % n)
for key, v in sorted(cl.items(), key=lambda kv: -len({x[0] for x in kv[1]})):
    st = sorted({x[1] for x in v})
    print('%-10s %-24s only-%-4s %-7s steps %2d  e.g. %s  %s' % (key[0], key[1], key[2], key[3], len(st), st[:6], [x[2] for x in v[:3]]))
