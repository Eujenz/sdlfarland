"""V35: enumerate every spell / battle item with an effect from the game tables and write the farm job files (tools/origfarm/jobs_v35_*.json).

  python tools/origfarm/mkjobs_v35.py            # needs the layouts' step files (out/origfarm/lay/, mklayout.py / mkt1.py)

A spell has an effect when its MAGIC record has an animation name or a wave id (the empty records 6 - 8, 14 - 18 ... have neither); an item when ITEM +0x30 (anim) != 0
or the record is a stat item the resolve function handles (FS2 155 - 164).  Self-centred spells (shape 3 / 4 / 5) are `c` steps of the l1 / l2 layouts, targeted spells
(shape 0 / 1 / 2) are `s` steps of the t2 (FS2) / t1 (FS1) layouts; items are `i` steps of l1 / l2.
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, 'tools', 'origtrace'))
import v3tables as T                        # noqa: E402

LAY = 'out/origfarm/lay'
SNAPS = {
    'fs1-battle': {'game': 1, 'layout': LAY + '/l1_SAVE30.DAT', 'steps': LAY + '/l1_steps.json'},
    'fs2-battle': {'game': 2, 'layout': LAY + '/l2_SAVE30.DAT', 'steps': LAY + '/l2_steps.json', 'conf': {'__nocd': 1}},
    'fs2-t2': {'game': 2, 'layout': LAY + '/t2_SAVE30.DAT', 'steps': LAY + '/t2_steps.json', 'conf': {'__nocd': 1}},
    'fs1-t1': {'game': 1, 'layout': LAY + '/t1_SAVE30.DAT', 'steps': LAY + '/t1_steps.json'},
}


def has_effect(rec):
    return rec[0x22:0x2a].split(b'\0')[0] not in (b'', b'0') or T.w(rec, 0x2e) != 0


def spells(game):
    """{id: (shape, side)} of the spells with an effect (id 0 excluded)"""
    return {i: (T.w(r, 0x32), T.w(r, 0x30)) for i, r in enumerate(T.magic(game)) if i and has_effect(r)}


def step_names(path):
    return [s['name'] for s in json.load(open(os.path.join(REPO, path)))] if os.path.exists(os.path.join(REPO, path)) else []


WATCH = {1: {'clk': ['u32', '0x45d4cc'], 'cnt': ['u32', '0x45de50']},          # FS1: the effect clock word, the last-pattern word (-1 at the effect loop start)
         2: {'sq': ['u32', '0x470108']}}                                         # FS2: the last-pattern word (-1 at the effect loop start, 35 - 52 ms before the effect clock)


def job(name, snaps, steps, doc):
    for st in steps:
        st['record'] = ['length', {'watch': WATCH[1 if st['id'].startswith('fs1') else 2]}]
    return {'name': name, '_doc': doc, 'defaults': {'repeat': 3, 'fast': False, 'record': ['length']},
            'snapshots': {k: SNAPS[k] for k in snaps}, 'steps': steps}


def main():
    out = {}
    for game, pre, sn, tsn in ((1, 'fs1', 'fs1-battle', 'fs1-t1'), (2, 'fs2', 'fs2-battle', 'fs2-t2')):
        names = set(step_names(SNAPS[sn]['steps']))
        tnames = set(step_names(SNAPS[tsn]['steps']))
        sp = spells(game)
        selfc, targ = [], []
        for i, (shape, side) in sorted(sp.items()):
            if shape in (3, 4, 5):
                if 'c%d-a' % i in names:
                    selfc.append(dict(id='%s-c%d' % (pre, i), snapshot=sn, step='c%d-a' % i))
            else:
                cand = [n for n in sorted(tnames) if n.startswith('s%d-' % i) and not any(x in n for x in ('rep', 'more', 'kill', 'lvup', 'thaw', 'lv5', 'lv30', '-l2', 'self'))]
                if cand:
                    targ.append(dict(id='%s-s%d' % (pre, i), snapshot=tsn, step=cand[0]))
        items = []
        for n in sorted(names):
            if n.startswith('i') and n.split('-')[1] in ('hurt', 'dead'):
                it = int(n[1:].split('-')[0])
                items.append(dict(id='%s-i%d%s' % (pre, it, '' if n.endswith('hurt') else 'd'), snapshot=sn, step=n))
        out[pre] = (selfc, targ, items)
    json.dump(job('v35-self-items', ['fs1-battle', 'fs2-battle'], out['fs1'][0] + out['fs1'][2] + out['fs2'][0] + out['fs2'][2],
                  'V35: every self-centred spell and battle item with an effect (l1 / l2 layouts), 3 runs'), open(os.path.join(HERE, 'jobs_v35_self.json'), 'w'), indent=1)
    json.dump(job('v35-fs2-targeted', ['fs2-t2'], out['fs2'][1], 'V35: every FS2 targeted spell with an effect (t2 layout), 3 runs'), open(os.path.join(HERE, 'jobs_v35_t2.json'), 'w'), indent=1)
    json.dump(job('v35-fs1-targeted', ['fs1-t1'], out['fs1'][1], 'V35: every FS1 targeted spell with an effect (t1 layout), 3 runs'), open(os.path.join(HERE, 'jobs_v35_t1.json'), 'w'), indent=1)
    for k, v in out.items():
        print(k, 'self', len(v[0]), 'targeted', len(v[1]), 'items', len(v[2]))
        print('  self', [x['id'] for x in v[0]])
        print('  targ', [x['id'] for x in v[1]])
        print('  items', [x['id'] for x in v[2]])


if __name__ == '__main__':
    main()
