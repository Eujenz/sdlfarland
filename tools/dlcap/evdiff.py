"""python evdiff.py GOLDEN PORT SPEC_ID_OR_JSON [START] [N]: the two event streams side by side around an index"""
import io, json, sys
sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding='utf-8', errors='replace')
sys.path.insert(0, __file__.rsplit('evdiff', 1)[0])
import dlcmp
spec = dict(dlcmp.DEFAULT_SPEC)
spec.update(json.load(open(sys.argv[3])))
st, n = (int(sys.argv[4]) if len(sys.argv) > 4 else 0), (int(sys.argv[5]) if len(sys.argv) > 5 else 30)
ev = []
for f in sys.argv[1:3]:
    e = dlcmp.events(dlcmp.load(f), spec)
    if spec['start_at_first']:
        e = e[next((i for i, x in enumerate(e) if x[0][0] in spec['start_at_first']), 0):]
    ev.append(e)
s = lambda e: ('T %d %d %s' % (e[0][1], e[0][2], bytes.fromhex(e[0][3]).decode('big5', 'replace')[:10]) if e[0][0] == 'T' else ' '.join(map(str, e[0])))
for i in range(st, min(st + n, max(map(len, ev)))):
    a = s(ev[0][i]) if i < len(ev[0]) else ''
    b = s(ev[1][i]) if i < len(ev[1]) else ''
    print('%3d %-36s | %-36s %s' % (i, a, b, '' if a == b else '<<'))
