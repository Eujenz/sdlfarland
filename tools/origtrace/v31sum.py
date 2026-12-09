"""Summarise v31walk.py output: per move, the walker sprite's (tile, key) segments with the screen-position span and time span.
  python v31sum.py out/v31/walk.jsonl"""
import json
import sys

move = None
seg = {}
rows = []


def flush():
    if move is None:
        return
    print('move', move)
    for (tile, key), (t0, t1, p0, p1) in seg.items():
        print('  tile %s key %d  t %.3f..%.3f  pos %s -> %s' % (tile[:2], key, t0, t1, p0, p1))


for l in open(sys.argv[1]):
    r = json.loads(l)
    if 'move' in r:
        flush()
        move, seg = r, {}
        continue
    raw = bytes.fromhex(r['raw'])
    if r['h'] != int(sys.argv[2] if len(sys.argv) > 2 else 50):
        continue
    k = (tuple(r['tile'][:2]), r['tile'][2])
    if k not in seg:
        seg[k] = [r['t'], r['t'], r['pos'], r['pos']]
    else:
        seg[k][1] = r['t']
        seg[k][3] = r['pos']
flush()
