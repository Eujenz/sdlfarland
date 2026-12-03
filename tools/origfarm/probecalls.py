"""Print the restart-function calls (restartprobe.py) of a results file: guest ms from the wave buffer set, caller, status, entry delays.

  python tools/origfarm/probecalls.py out/origfarm/results/<file>.json
"""
import json
import sys


def calls(r):
    rows = r.get('wrows') or []
    t0 = r.get('g_set_ms')
    out, last = [], 0
    for g, v in rows:
        c = v.get('cnt', 0)
        if c != last:
            out.append(((g - t0) & 0xffffffff, c - last, hex(v['ret']), v['pos'], v['st'] & 1))
            last = c
    ent = {}
    for g, v in rows:
        for k, x in v.items():
            if k.startswith('e') and k.endswith('_10') and x and k not in ent:
                ent[k] = x
    n = max((v.get('n', 0) for _, v in rows), default=0)
    return out, n, ent


if __name__ == '__main__':
    d = json.load(open(sys.argv[1]))
    for r in d['results']:
        c, n, ent = calls(r)
        print('%s rep %d window %s  entries %d  delays %s' % (r['id'], r['rep'], r.get('window_ms'), n, ent))
        for ms, k, ret, pos, st in c:
            print('   +%5d ms  calls %d  caller %s  pos %d  was_playing %d' % (ms, k, ret, pos, st))
