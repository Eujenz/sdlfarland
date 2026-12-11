#!/usr/bin/env python3
"""Per step: the NUMBER.APD patterns (damage / heal digits, MISS!) each side draws before the EXP box (W 160 300), orig vs port."""
import sys, os, glob, re, json
def pats(path):
    s = set()
    for l in open(path, encoding='utf-8', errors='replace'):
        if l.startswith('W 160 300 '):
            break
        if l.startswith('S ') and ' NUMBER ' in l:
            s.add(int(l.split()[3]))
    return s
d = sys.argv[1]
steps = json.load(open(os.path.join(sys.argv[1], '_steps.json') if os.path.exists(os.path.join(sys.argv[1], '_steps.json')) else
                   os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'out', 'origfarm', 'lay', 't1_steps.json')))   # dlbatch writes _steps.json
bad = 0
for f in sorted(glob.glob(os.path.join(d, 'b*_port.dl')), key=lambda s: int(re.findall(r'b(\d+)_port', s)[0])):
    k = int(re.findall(r'b(\d+)_port', f)[0])
    o, p = pats(os.path.join(d, 'b%d.dl' % k)), pats(f)
    if o != p:
        bad += 1
        print('step %2d %-6s orig %s port %s' % (k, steps[k - 1]['name'], sorted(o), sorted(p)))
print('%d steps differ' % bad)
