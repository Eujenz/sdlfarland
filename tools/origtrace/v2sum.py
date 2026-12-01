"""Compact summary of a state trace (JSONL, docs/state-trace.md): one line whenever (mode, event, script label, turn) or the
(state, hp) of the tracked unit ids change.   python v2sum.py trace.jsonl [id,id,...]"""
import json
import sys

ids = {int(x) for x in sys.argv[2].split(',')} if len(sys.argv) > 2 else set()
last = None
for line in open(sys.argv[1], encoding='utf-8'):
    try:
        s = json.loads(line)
    except ValueError:
        continue
    tr = {}
    for u in s.get('units', []):
        if u['id'] in ids:
            tr.setdefault(u['id'], []).append((u['st'], u['hp']))
    key = (s['mode'], s.get('ev'), s.get('label'), s.get('phase') if s['mode'] == 'battle' and s.get('phase') != 'act' else '',
           s.get('turn'), json.dumps(tr, sort_keys=True))
    if key != last:
        print('%7d %-6s ev%-2s %-12s %-7s turn %-3s pc %-6s %s' % (s['t'], s['mode'], s.get('ev'), s.get('label') or '',
              key[3], s.get('turn'), s.get('pc', ''), json.dumps(tr, sort_keys=True) if tr else ''))
    last = key
