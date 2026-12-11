"""V13: markdown result table from the original log and the port replay (docs/archive/verify/v13-fs2-targeted-spells.md).

  python v13table.py out/v13/o14.log out/v13/p14.log out/v13/p14_steps.json > table.md   (UTF-8)
One row per step: step, spell id / name, shape, side, caster -> target, original result (HP / state / buff of every changed unit, actor EXP), port result
(the commonest replay outcome and the number of RNG offsets that reproduce the original), verdict (match = at least one offset reproduces every number)."""
import collections
import json
import re
import sys

sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import v3tables  # noqa: E402
from v3cmp import parse_orig, parse_dry  # noqa: E402
from v13cmp import parse_buffs  # noqa: E402

STATE = {0: 'none', 1: 'dead', 2: 'poison', 3: 'sleep', 4: 'petrify', 5: 'frozen', 6: 'silence', 7: 'charm', 8: 'paralysis', 11: 'levitate'}
SHAPE = {0: '0 single', 1: '1 area', 2: '2 line'}
BUFF = ['STR', 'DEF', 'WIS', 'MGR', 'AGR']


def main():
    orig = parse_orig(sys.argv[1])
    dry = parse_dry(sys.argv[2])
    steps = json.load(open(sys.argv[3]))
    ob = parse_buffs(sys.argv[1], 'o')
    pb = parse_buffs(sys.argv[2], 'p')
    mags = v3tables.magic(2)
    print('| step | spell | shape / side | caster -> target | original | port (commonest replay outcome) | offsets | verdict |')
    print('|---|---|---|---|---|---|---|---|')
    for n in sorted(set(orig) & set(dry)):
        st = steps[n - 1]
        r = mags[st['id']]
        raw = r[:20].split(b'\0')[0]
        try:
            name = ('ability ' + r[0x22:0x2a].split(b'\0')[0].decode('latin1')) if st['id'] >= 67 else raw.decode('cp950')
        except Exception:
            name = raw.decode('latin1')
        o = orig[n]
        actor = st['actor']
        parts = []
        for s, u in sorted(o['units'].items()):
            if s == actor:
                continue
            bits = []
            if u['hp'][0] != u['hp'][1]:
                bits.append('HP %d>%d' % u['hp'])
            if u['st'][0] != u['st'][1]:
                bits.append('state %s>%s' % (STATE.get(u['st'][0], u['st'][0]), STATE.get(u['st'][1], u['st'][1])))
            if bits:
                parts.append('#%d %s' % (s, ' '.join(bits)))
        for s, b in sorted(ob[n].items()):
            parts.append('#%d buff %s' % (s, ' '.join('%s%+d' % (BUFF[i], v) for i, v in enumerate(b) if v)))
        ou = o['units'].get(actor)
        gain = ou['exp'][1] - ou['exp'][0] if ou else 0
        lvl = ' lv %d>%d' % ou['lv'] if ou and ou['lv'][0] != ou['lv'][1] else ''
        orig_s = '; '.join(parts) or 'no change'
        orig_s += ' ; EXP %+d%s' % (gain, lvl)
        # port
        sigs = collections.Counter()
        for k, d in dry[n].items():
            sigs[(tuple(sorted((t[0], t[1], t[2], t[3], t[4]) for t in d['tg'] if t[1] != t[2] or t[3] != t[4])), d['exp'])] += 1
        (sig, ex), c = sigs.most_common(1)[0]
        pp = []
        for s, hb, ha, sb, sa in sig:
            if s == actor:
                continue
            bits = []
            if hb != ha:
                bits.append('HP %d>%d' % (hb, ha))
            if sb != sa:
                bits.append('state %s>%s' % (STATE.get(sb, sb), STATE.get(sa, sa)))
            pp.append('#%d %s' % (s, ' '.join(bits)))
        k0 = min(dry[n])
        for s, b in sorted(pb[n].get(k0, {}).items()):
            if any(b):
                pp.append('#%d buff %s' % (s, ' '.join('%s%+d' % (BUFF[i], v) for i, v in enumerate(b) if v)))
        port_s = '; '.join(pp) or 'no change'
        main = st['pool'][st.get('pool_main', 0)] if st['tkind'] == 'e' else None
        if main is not None:
            ch = sum(1 for d in dry[n].values() if any(t[0] == main and t[3] != t[4] for t in d['tg']))
            if ch:
                port_s += ' [state change in %d/%d offsets]' % (ch, len(dry[n]))
        port_s += ' ; EXP %+d' % ex
        # verdict: reuse the strict comparison
        obs = {s: (u['hp'][1], u['st'][1]) for s, u in o['units'].items() if s != actor and (u['hp'][0] != u['hp'][1] or u['st'][0] != u['st'][1])}
        lvd = (ou['lv'][0], ou['lv'][1]) if ou else None
        okk = 0
        for k, d in dry[n].items():
            got = {t[0]: (t[2], t[4]) for t in d['tg'] if t[0] != actor and (t[1] != t[2] or t[3] != t[4])}
            if got != obs:
                continue
            if d['exp'] != gain and not (d['lv'][1] > d['lv'][0]):
                continue
            if lvd and (d['lv'][1] - d['lv'][0]) != (lvd[1] - lvd[0]):
                continue
            if {s: b for s, b in pb[n].get(k, {}).items() if any(b)} != {s: b for s, b in ob[n].items() if any(b)}:
                continue
            okk += 1
        who = 'self' if st['tkind'] == 'f' and any('self' in st['name'] for _ in [0]) else ('friend' if st['tkind'] == 'f' else 'enemy')
        print('| %d | %d %s | %s / %d | %s | %s | %s | %d/%d | %s |' % (
            n, st['id'], name, SHAPE.get(r[0x32] if False else v3tables.w(r, 0x32), '?'), v3tables.w(r, 0x30), 'id%d -> %s' % (st['actor'] + 1, who), orig_s, port_s,
            okk, len(dry[n]), 'match' if okk else 'DIFF'))


if __name__ == '__main__':
    main()
