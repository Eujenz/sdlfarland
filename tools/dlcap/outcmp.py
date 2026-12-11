#!/usr/bin/env python3
"""Per step: the unit outcome after the cast, original (b<N>_plan.json 'after', read from guest memory by dlbatch.py) vs port (b<N>_port_seq.log SEQ lines):
state, HP, MP, EXP of every slot the port reports."""
import sys, os, glob, re, json
d = sys.argv[1]
steps = json.load(open(os.path.join(sys.argv[1], '_steps.json') if os.path.exists(os.path.join(sys.argv[1], '_steps.json')) else
                   os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'out', 'origfarm', 'lay', 't1_steps.json')))   # dlbatch writes _steps.json
bad = n = 0
for f in sorted(glob.glob(os.path.join(d, 'b*_plan.json')), key=lambda s: int(re.findall(r'b(\d+)_plan', s)[0])):
    k = int(re.findall(r'b(\d+)_plan', f)[0])
    after = json.load(open(f)).get('after')
    lg = os.path.join(d, 'b%d_port_seq.log' % k)
    if not after or not os.path.exists(lg):
        continue
    n += 1
    diffs = []
    for l in open(lg):
        m = re.match(r'SEQ \d+ slot (\d+) id \d+ hp \d+>(-?\d+) mp \d+>(-?\d+) exp \d+>(-?\d+) lv \S+ st \d+>(\d+)', l)
        if not m:
            continue
        sl, hp, mp, ex, st = map(int, m.groups())
        o = after.get(str(sl))
        if not o:
            continue
        p = dict(st=st, hp=hp, mp=mp, exp=ex)
        dd = {key: (o[key], p[key]) for key in p if o[key] != p[key]}
        if dd:
            diffs.append('slot %d %s' % (sl, ' '.join('%s orig %d port %d' % (a, b[0], b[1]) for a, b in dd.items())))
    if diffs:
        bad += 1
        print('step %2d %-6s %s' % (k, steps[k - 1]['name'], '; '.join(diffs)))
print('%d of %d steps differ' % (bad, n))
