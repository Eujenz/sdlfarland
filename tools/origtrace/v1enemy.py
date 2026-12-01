"""python v1enemy.py trace.jsonl [EV]  : timeline of the first enemy phase: per record the units whose tile / hp / anim / state changed."""
import json
import sys

tr = [json.loads(l) for l in open(sys.argv[1], encoding='utf-8') if l.strip()]
ev = int(sys.argv[2]) if len(sys.argv) > 2 else None
last = {}
inph = False
t0 = None
for r in tr:
    if r.get('mode') != 'battle' or (ev and r.get('ev') != ev):
        continue
    ph = r.get('phase')
    if ph not in ('enemy', 'act'):
        if inph and ph == 'player' and t0 is not None:
            break
        last = {}
        for u in r.get('units', []):
            last[u['slot']] = (u['x'], u['y'], u['hp'], u.get('anim'), u['st'], u.get('aname'))
        continue
    inph = True
    t0 = t0 or r['t']
    ch = []
    for u in r.get('units', []):
        cur = (u['x'], u['y'], u['hp'], u.get('anim'), u['st'], u.get('aname'))
        o = last.get(u['slot'])
        if o != cur:
            bits = []
            if o is None or o[:2] != cur[:2]:
                bits.append('xy %s->%s' % (o[:2] if o else None, cur[:2]))
            if o is None or o[2] != cur[2]:
                bits.append('hp %s->%s' % (o[2] if o else None, cur[2]))
            if o is None or o[3] != cur[3]:
                bits.append('anim %s%s' % (cur[3], '(' + cur[5] + ')' if cur[5] else ''))
            if o is None or o[4] != cur[4]:
                bits.append('st %s->%s' % (o[4] if o else None, cur[4]))
            if bits:
                ch.append('u%d/%d %s' % (u['id'], u['slot'], ' '.join(bits)))
            last[u['slot']] = cur
    if ch:
        print('%6d %s act=%s  %s' % (r['t'] - t0, ph, r.get('active'), ' | '.join(ch)))
