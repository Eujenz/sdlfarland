"""python v1sum.py out/v1 [N ...] : one line per event from the diff.py outputs dN.txt.
A story page counts as matched when, after dropping RNG-class lines (hp / maxhp / mp / exp of generic id-10 units), no difference is left."""
import glob
import os
import re
import sys

d = sys.argv[1]
evs = [int(x) for x in sys.argv[2:]] or sorted(int(re.search(r'd(\d+)\.txt', p).group(1)) for p in glob.glob(os.path.join(d, 'd*.txt')))
RNG = re.compile(r'^(hp|maxhp|mp|exp) ')


def residual(lines):
    out = []
    for ln in lines:
        m = re.match(r'\s+unit (10(?:#\d+)?): (.*)$', ln)
        if m:
            bits = [b.strip() for b in m.group(2).split(', ')]
            bits = [b for b in bits if not RNG.match(b)]
            if bits:
                out.append('unit %s: %s' % (m.group(1), ', '.join(bits)))
        else:
            out.append(ln.strip())
    return out


for n in evs:
    p = os.path.join(d, 'd%d.txt' % n)
    if not os.path.exists(p):
        continue
    sec, blocks = None, {'STORY': [], 'BATTLE': []}
    cmpd, head = {'STORY': 0, 'BATTLE': 0}, {}
    cur = None
    enemy = ''
    for ln in open(p, encoding='utf-8'):
        ln = ln.rstrip('\n')
        if ln.startswith('== STORY'):
            sec = 'STORY'
            head['STORY'] = ln[3:]
        elif ln.startswith('== BATTLE'):
            sec = 'BATTLE'
            head['BATTLE'] = ln[3:]
        elif re.match(r'\s+\d+ scenes compared', ln) and sec in cmpd:
            cmpd[sec] = int(ln.split()[0])
        elif ln.startswith('== ENEMY'):
            sec = 'ENEMY'
        elif ln.startswith('== summary'):
            sec = None
        elif sec in ('STORY', 'BATTLE'):
            if ln.startswith('-- '):
                cur = [ln, []]
                blocks[sec].append(cur)
            elif ln.startswith('     ') and cur is not None:
                cur[1].append(ln)
        elif sec == 'ENEMY' and ln.startswith('-- '):
            enemy = ln[3:]
    tot = cmpd['STORY']
    ok = tot - sum(1 for b in blocks['STORY'] if residual(b[1]))
    bt = cmpd['BATTLE']
    bok = bt - sum(1 for b in blocks['BATTLE'] if [x for x in residual(b[1]) if not x.startswith('cam ')])
    print('ev%d: story %d/%d matched [%s] | battle snaps %d (%d clean, cam ignored) | enemy: %s' % (
        n, ok, tot, head.get('STORY', '')[13:], bt, bok, enemy[:70]))
