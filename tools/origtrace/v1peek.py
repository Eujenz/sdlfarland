"""python v1peek.py trace.jsonl PC [--ev N]   : print the units at the first dialogue page whose script pc == PC
   python v1peek.py trace.jsonl --pages        : list dialogue pages (ev, pc, t) and mode changes"""
import json
import sys

args = [a for a in sys.argv[1:] if not a.startswith('--')]
tr = [json.loads(l) for l in open(args[0], encoding='utf-8') if l.strip()]
if '--pages' in sys.argv:
    last = None
    for r in tr:
        k = (r.get('mode'), r.get('ev'), r.get('pc') if r.get('say') else None, r.get('turn'), r.get('phase'))
        if k != last:
            print(r['t'], k, r.get('bgm'), r.get('cam'))
            last = k
    sys.exit()
pc = int(args[1])
for r in tr:
    if r.get('pc') == pc and r.get('say'):
        print(r['t'], 'cam', r.get('cam'), 'face', r.get('face'), 'bgm', r.get('bgm'), 'map', r.get('map'))
        for u in r['units']:
            print('  ', {k: u.get(k) for k in ('slot', 'id', 'race', 'x', 'y', 'f', 'st', 'md', 'vis', 'sx', 'sy', 'anim', 'pat', 'apd')})
        break
