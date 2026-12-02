"""V15 comparison: original log (v15drive.py) vs the port's replay + live run (v13port.py, DRY / DRYB / DRYU / SEQ lines).

  python v15cmp.py <orig log> <port log> <port steps json> <layout SAVE30.DAT> [--md out.md] [--json out.json]

Per step, for every RNG offset k of the replay (v13cmp.py's idea), the port's end state of the actor and of every target is compared field by field with
the original's: HP, MP, state, max HP / MP, base STR DEF WIS MGR AGR (a level-up of the actor skips those: random gains), buff words, charged word,
persist counter, the actor's EXP gain and level change; and nobody else may change in the original.  The original's state after the step is its
baseline (the layout file + the PLAN sets) plus the SEQ lines.  From the port's live run (deterministic parts) the moved / acted / charged words and
the inventory lines (`SEQ n inv ..`) are compared too.  A step "matches" when some offset reproduces all of it."""
import collections
import json
import re
import struct
import sys

sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from v3cmp import parse_orig, parse_dry  # noqa: E402
from v13cmp import parse_buffs  # noqa: E402

XF = ('mhp', 'mmp', 'str', 'def', 'wis', 'mgr', 'agr', 'moved', 'acted', 'charged', 'persist')
UF = ('mp', 'mhp', 'mmp', 'str', 'def', 'wis', 'mgr', 'agr', 'charged', 'persist')


def parse_x(path):
    out = collections.defaultdict(dict)
    for ln in open(path):
        m = re.match(r'SEQ (\d+) x slot (\d+) mhp (-?\d+) mmp (-?\d+) str (-?\d+) def (-?\d+) wis (-?\d+) mgr (-?\d+) agr (-?\d+) moved (-?\d+) acted (-?\d+) '
                     r'charged (-?\d+) persist (-?\d+)', ln)
        if m:
            v = list(map(int, m.groups()))
            out[v[0]][v[1]] = dict(zip(XF, v[2:]))
    return out


def parse_inv(path):
    out = collections.defaultdict(list)
    for ln in open(path):
        m = re.match(r'SEQ (\d+) inv idx (\d+) item (-?\d+)>(-?\d+) count (-?\d+)>(-?\d+)', ln)
        if m:
            v = list(map(int, m.groups()))
            out[v[0]].append((v[1], v[2], v[3], v[4], v[5]))
    return out


def parse_dryu(path):
    out = collections.defaultdict(lambda: collections.defaultdict(dict))
    for ln in open(path):
        m = re.match(r'DRYU (\d+) k (\d+) slot (\d+) mp (-?\d+) mhp (-?\d+) mmp (-?\d+) str (-?\d+) def (-?\d+) wis (-?\d+) mgr (-?\d+) agr (-?\d+) '
                     r'charged (-?\d+) persist (-?\d+)(?: hp (-?\d+) st (-?\d+))?', ln)
        if m:
            v = [int(x) for x in m.groups() if x is not None]
            d = dict(zip(UF, v[3:13]))
            if len(v) > 13:
                d['hp'], d['st'] = v[13], v[14]
            out[v[0]][v[1]][v[2]] = d
    return out


def parse_plans(path):
    out = {}
    for ln in open(path):
        m = re.match(r'PLAN (\d+) (.*)', ln)
        if m:
            out[int(m.group(1))] = json.loads(m.group(2))
    return out


def parse_refused(path, tag):
    out = set()
    for ln in open(path):
        if tag == 'o':
            m = re.match(r'step (\d+)[: ].*(refused|no item target mode)', ln)
        else:
            m = re.match(r'SEQ (\d+) refused', ln)
        if m:
            out.add(int(m.group(1)))
    return out


def parse_nopopup(path):
    """steps where the original showed the greyed "no target" cast popup (the cast was given up with A)"""
    out, cur = set(), None
    for ln in open(path):
        m = re.match(r'# step (\d+) ', ln)
        if m:
            cur = int(m.group(1))
        if ln.startswith('# NOPOPUP-TARGET') and cur:
            out.add(cur)
    return out


def baseline(layout):
    d = open(layout, 'rb').read()
    hdr = struct.unpack_from('<I', d, 0)[0]
    base = {}
    for k in range(50):
        b = d[hdr + 0x7c * k: hdr + 0x7c * (k + 1)]
        if not struct.unpack_from('<H', b, 0)[0]:
            continue
        mhp, hp, mmp, mp, exp = struct.unpack_from('<5h', b, 0x24)
        base[k] = dict(mhp=mhp, hp=mhp, mmp=mmp, mp=mmp, st=0, exp=exp, **dict(zip(('str', 'def', 'wis', 'mgr', 'agr'), struct.unpack_from('<5h', b, 0x2e))),
                       charged=0, persist=0, moved=0, acted=0, lv=struct.unpack_from('<H', b, 4)[0])
        if k >= 10:
            base[k]['mgr'] = 20
    return base


def apply_sets(base, sets):
    for s_ in sets:
        sl, rest = s_.split(':')
        f, v = rest.split('=')
        sl, v = int(sl), int(v)
        if sl in base and f in ('hp', 'mp', 'st', 'mhp', 'mmp', 'per', 'lv', 'exp'):
            base[sl]['persist' if f == 'per' else f] = v


def short(d, base):
    return ' '.join('%s %s>%s' % (f, base[f], d[f]) for f in d if base.get(f) != d[f])


def main():
    argv = [x for x in sys.argv[1:] if not x.startswith('--')]
    opts = dict(zip([x for x in sys.argv[1:] if x.startswith('--')], [None] * 9))
    orig_p, port_p, steps_p, layout_p = argv[:4]
    orig, dry = parse_orig(orig_p), parse_dry(port_p)
    ob, pb = parse_buffs(orig_p, 'o'), parse_buffs(port_p, 'p')
    ox, pxl = parse_x(orig_p), parse_x(port_p)
    oinv, pinv = parse_inv(orig_p), parse_inv(port_p)
    dryu = parse_dryu(port_p)
    plans = parse_plans(orig_p)
    orefused, prefused, nopop = parse_refused(orig_p, 'o'), parse_refused(port_p, 'p'), parse_nopopup(orig_p)
    live = parse_orig(port_p)
    steps = json.load(open(steps_p))
    lay = baseline(layout_p)
    rows = []
    nm = nt = 0
    for n in sorted((set(orig) | orefused | nopop) & set(dry)):
        st = steps[n - 1]
        o = orig[n]
        actor = st['actor']
        base = {k: dict(v) for k, v in lay.items()}
        apply_sets(base, plans[n]['sets'] if n in plans else [])
        # original post state of every slot in the layout
        post = {}
        for k, b0 in base.items():
            p = dict(b0)
            u = o['units'].get(k)
            if u:
                p['hp'], p['mp'], p['st'], p['exp'], p['lv'] = u['hp'][1], u['mp'][1], u['st'][1], u['exp'][1], u['lv'][1]
            if k in ox[n]:
                p.update(ox[n][k])
            post[k] = p
        ou = o['units'].get(actor)
        gain = ou['exp'][1] - ou['exp'][0] if ou else 0
        lvup = bool(ou and ou['lv'][1] != ou['lv'][0])
        ochg = {k: short(post[k], base[k]) for k in post if short(post[k], base[k]) and k != actor}
        okk, why = [], collections.Counter()
        sigs = collections.Counter()
        if n in orefused or n in nopop:
            ok_ref = (n in prefused) if n in orefused else True
            verdict = 'match' if ok_ref and not ochg and not gain else 'DIFF'
            nt += 1
            nm += verdict == 'match'
            rows.append(dict(n=n, name=st['name'], id=st['id'], orig='refused by the original' if n in orefused else 'no-target popup', orig_actor='-', gain=0,
                             nk=0, ntot=0, verdict=verdict, why={}, extra=[], port=['refused' if n in prefused else 'executed'], port_exp=0))
            print('%3d %-10s %-6s refused (original: %s, port refused: %s)' % (n, st['name'], verdict, 'target' if n in orefused else 'no target', n in prefused))
            continue
        for k, d in sorted(dry[n].items()):
            res = []
            got = {t[0]: t for t in d['tg']}
            sim = {}
            for s_, uf in dryu[n][k].items():
                p = dict(base[s_])
                p.update(uf)
                if s_ in got:
                    p['hp'], p['st'] = got[s_][2], got[s_][4]
                elif 'st' in uf:
                    p['hp'], p['st'] = uf['hp'], uf['st']
                sim[s_] = p
            for s_ in set(sim) | set(post):
                if s_ == actor:
                    continue
                a, b = post.get(s_), sim.get(s_, base.get(s_))
                if a is None or b is None:
                    continue
                for f in ('hp', 'mp', 'st') + UF[1:]:
                    if a[f] != b[f]:
                        res.append('%s' % f)
                if s_ in sim:
                    bf = {i: v for i, v in enumerate(pb[n].get(k, {}).get(s_, (0,) * 5)) if v}
                    of = {i: v for i, v in enumerate(ob[n].get(s_, (0,) * 5)) if v}
                    if bf != of:
                        res.append('buff')
                elif any(ob[n].get(s_, (0,) * 5)):
                    res.append('buff')
            # the actor
            a = post[actor]
            b = sim.get(actor, base[actor])
            for f in ('mp', 'charged', 'persist', 'st') + (() if lvup else ('hp', 'mhp', 'mmp', 'str', 'def', 'wis', 'mgr', 'agr')):
                if a[f] != b[f]:
                    res.append('actor.' + f)
            if d['exp'] != gain and not (lvup and d['lv'][1] > d['lv'][0]):
                res.append('exp')
            if (d['lv'][1] - d['lv'][0]) != (ou['lv'][1] - ou['lv'][0] if ou else 0):
                res.append('level')
            if res:
                why.update(set(res))
            else:
                okk.append(k)
            sigs[(tuple(sorted((s_, p['hp'], p['mp'], p['st'], p['mhp'], p['mmp']) for s_, p in sim.items() if s_ != actor and short(p, base[s_]))), d['exp'])] += 1
        # deterministic parts of the live run: flags and inventory
        extra = []
        lx = pxl[n]
        for k in set(post) | set(lx):
            for f in ('moved', 'acted', 'charged'):
                av = post[k][f] if k in post else 0
                bv = lx[k][f] if k in lx else (base[k][f] if k in base else 0)
                if av != bv:
                    extra.append('live %s slot %d: orig %s port %s' % (f, k, av, bv))
        if sorted(oinv[n]) != sorted(pinv[n]):
            extra.append('inventory: orig %s port %s' % (sorted(oinv[n]), sorted(pinv[n])))
        verdict = 'match' if okk and not extra else 'DIFF'
        nt += 1
        nm += verdict == 'match'
        (sig, ex), c = sigs.most_common(1)[0]
        ostr = '; '.join('#%d %s' % (k, v) for k, v in sorted(ochg.items())) or 'no target change'
        oa = short(post[actor], base[actor])
        rows.append(dict(n=n, name=st['name'], id=st['id'], orig=ostr, orig_actor=oa, gain=gain, nk=len(okk), ntot=len(dry[n]), verdict=verdict,
                         why=dict(why), extra=extra, port=[list(x) for x in sig], port_exp=ex))
        print('%3d %-10s %-6s %2d/%d | orig: %s | actor: %s exp %+d | port: %s exp %d | %s %s' % (
            n, st['name'], verdict, len(okk), len(dry[n]), ostr, oa, gain, [(s_, h, m_, s2) for s_, h, m_, s2, _, _ in sig] or 'none', ex,
            dict(why) if not okk else '', extra or ''))
    print('matched %d / %d' % (nm, nt))
    if '--json' in sys.argv:
        json.dump(rows, open(sys.argv[sys.argv.index('--json') + 1], 'w'), indent=1)


if __name__ == '__main__':
    main()
