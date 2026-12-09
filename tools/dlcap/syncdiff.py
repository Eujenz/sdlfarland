"""python syncdiff.py GOLDEN PORT SPEC K: show the sync point K (events around it, both sprite sets without SYSTEM shadows)"""
import io, json, sys
sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding='utf-8', errors='replace')
sys.path.insert(0, __file__.rsplit('syncdiff', 1)[0])
import dlcmp
spec = dict(dlcmp.DEFAULT_SPEC); spec.update(json.load(open(sys.argv[3])))
k = int(sys.argv[4])
g, p = dlcmp.load(sys.argv[1]), dlcmp.load(sys.argv[2])
out = []
for fr in (g, p):
    ev = dlcmp.events(fr, spec)
    ev = ev[next((i for i, x in enumerate(ev) if x[0][0] in spec['start_at_first']), 0):]
    sf = dlcmp.sync_frames(fr, ev)
    f = sf[k]
    first = [x for x in ev if x[1] == f][:2]
    print('frame', f, 'ms', fr[f]['t'], 'map', fr[f]['map'], 'events', [e[0][:3] for e in first])
    print('  ', sorted(dlcmp.sprites(fr[f], spec).items()))
