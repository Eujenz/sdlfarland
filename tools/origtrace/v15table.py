"""V15: markdown table from the json rows of v15cmp.py (--json) and the steps file.

  python v15table.py <game> <steps.json> <cmp rows.json> [verdict-override.json] > table.md

Columns: step, id / name, shape / effect, caster -> targets, original (changed units after the action, the caster's changes), port (commonest outcome
over the 81 replay offsets), offsets matching every compared field, verdict.  Names are written as 'id NAME' using the game's own MAGIC / ITEM
tables (Big5 decoded); spell shapes / ranges come from MAGIC.DAT.  An override file {"<step name>": "verdict text"} replaces the verdict of
steps judged by hand (random multi-target rolls)."""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v3tables  # noqa: E402

def nice(name):
    """the monster-ability records hold Shift-JIS text that cp950 turns into latin-1 noise: show those as (unnamed)"""
    return name if name and all(ord(c) < 0x80 or ord(c) > 0x2000 for c in name) else '(unnamed)'


SHAPE = {3: 'ring around the caster', 4: 'whole map', 5: 'along the facing axis'}
SIDE = {0: 'enemies', 1: 'friends', 2: 'both'}


def main():
    game = int(sys.argv[1])
    steps = {i + 1: s for i, s in enumerate(json.load(open(sys.argv[2])))}
    rows = json.load(open(sys.argv[3]))
    over = json.load(open(sys.argv[4])) if len(sys.argv) > 4 else {}
    mg, it = v3tables.magic(game), v3tables.items(game)
    print('| step | id / name | shape / effect | original | port | offsets | verdict |')
    print('|---|---|---|---|---|---|---|')
    for r in rows:
        st = steps[r['n']]
        if st['kind'] == 'c':
            rec = mg[st['id']]
            nm = '%d %s' % (st['id'], nice(v3tables.big5(rec[:20])))
            sh = 'shape %d %s, side %s, range %d..%d' % (st['shape'], SHAPE[st['shape']], SIDE[st['side']], st['rng_min'], st['rng_max'])
        else:
            rec = it[st['item']]
            nm = 'item %d %s' % (st['item'], nice(v3tables.big5(rec[:20])))
            sh = 'hp %d mp %d code %d (%s)' % (v3tables.w(rec, 0x16), v3tables.w(rec, 0x18), v3tables.w(rec, 0x34), st['name'].split('-', 1)[1])
        o = r['orig'] + (' ; actor ' + r['orig_actor'] if r['orig_actor'] not in ('-', '') else '')
        p = ', '.join('#%s hp %s mp %s st %s' % (a, b, c, d) for a, b, c, d, *_ in r['port'] if isinstance(a, int)) if r['port'] and isinstance(r['port'][0], list) \
            else ' '.join(map(str, r['port']))
        p = (p or 'no target change') + ' ; exp %s' % r['port_exp']
        v = over.get(st['name'], r['verdict'])
        print('| %d | %s | %s | %s | %s | %d/%d | %s |' % (r['n'], nm, sh, o.replace('|', '/'), p.replace('|', '/'), r['nk'], r['ntot'], v))


if __name__ == '__main__':
    main()
