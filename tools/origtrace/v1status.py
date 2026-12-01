"""python v1status.py DIR : status effects (unit state 0 -> k) and HP-loss events of the first enemy phase, original vs port, per event.
Counts one transition per unit; spells hit several units at the same time, so the sums are 'target hits'."""
import collections
import glob
import json
import os
import re
import sys


def phase(path):
    st, hp = collections.Counter(), 0
    last, inph, t0 = {}, False, None
    for l in open(path, encoding='utf-8'):
        r = json.loads(l)
        if r.get('mode') != 'battle':
            continue
        ph = r.get('phase')
        if ph in ('enemy', 'act'):
            inph = True
            for u in r['units']:
                o = last.get(u['slot'])
                if o is not None:
                    if o[0] == 0 and u['st'] not in (0, 1, 10) and u['md'] != 7:
                        st[u['st']] += 1
                    if u['hp'] < o[1] and u['st'] != 1:
                        hp += 1
                last[u['slot']] = (u['st'], u['hp'])
        else:
            if inph and ph == 'player':
                break
            last = {u['slot']: (u['st'], u['hp']) for u in r.get('units', [])}
    return st, hp


d = sys.argv[1]
tot = {'o': collections.Counter(), 'p': collections.Counter()}
for p in sorted(glob.glob(os.path.join(d, 'o*.jsonl')), key=lambda x: int(re.search(r'o(\d+)', x).group(1))):
    n = int(re.search(r'o(\d+)', p).group(1))
    q = os.path.join(d, 'p%d.jsonl' % n)
    if not os.path.exists(q) or n in (26, 50):
        continue
    so, ho = phase(p)
    sp, hp = phase(q)
    print('ev%d  orig: damaged-unit events %2d, status %s | port: %2d, status %s' % (
        n, ho, dict(sorted(so.items())), hp, dict(sorted(sp.items()))))
    tot['o'].update(so)
    tot['p'].update(sp)
print('TOTAL status hits  orig', dict(sorted(tot['o'].items())), ' port', dict(sorted(tot['p'].items())))
