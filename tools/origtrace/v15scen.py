"""V15 scenario builder: self-centred spells (shapes 3 / 4 / 5) and battle items against the original, FS1 and FS2.

  python v15scen.py <game> <battle save SAVE30.DAT of a port run (FARLAND_STOP_AT_BATTLE=1)> <out prefix>
      -> <prefix>_SAVE30.DAT (layout), <prefix>_steps.json (declarative step list used by v15drive.py / v13port.py / v15cmp.py)

The layout is v13scen.py's: the event's enemies are removed, a pool of enemy dummies (slots 10..; copies of the first enemy, HP 500, MGR 20) that
v15drive.py moves to tiles it checks live, MaxMP 99 for the party, the spells of each caster = exactly the self-centred spells it casts, and an
inventory with every battle item x 9 (slot k = k-th item of ITEMS[game]).  Step kinds:
  kind 'c' (spell, nothing to choose): `place` = list of {d, dir} dummies relative to the caster (dir any / front / back / side / hi = a tile
           whose height differs by > 4 from the caster's / lo = 1..4 different), sets as 'who:fld=val' (C caster, F every party member,
           D<k> dummy k, E every dummy)
  kind 'i' (item): user = actor, `target` = self / party (a party member put on a free tile next to the user) / dummy (a dummy next to the user);
           sets with T = the target
"""
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v3tables  # noqa: E402

REC = 0x7c
NPOOL = 6
POOL = list(range(10, 10 + NPOOL))
POOL_MGR = 20
POOL_HP = 500

# battle items per game: the inventory popup lists every item with ITEM+0x30 (anim) != 0 and a count (FS2 0x41fa49); extra = ids the popup
# does not list (anim 0) that the resolve function still has a case for
ITEMS = {
    1: [1, 2, 3, 4, 5, 6, 7, 8, 9, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184],
    2: [1, 2, 3, 4, 5, 6, 7, 8, 9, 155, 156, 161, 162, 163, 157, 158, 159, 160, 164],
}
ST_NAMES = {0: 'ok', 1: 'dead', 2: 'poison', 3: 'sleep', 4: 'petrify', 5: 'frozen', 6: 'silence', 7: 'charm', 8: 'paralysis', 11: 'levitate'}


def spell_ids(game):
    """self-centred (shape 3 / 4 / 5) spell ids that make sense to cast"""
    out = []
    for i, r in enumerate(v3tables.magic(game)):
        sh = v3tables.w(r, 0x32)
        if sh in (3, 4, 5) and i > 0:
            out.append(i)
    return out


def build_steps(game, party):
    """party: {slot: (unit id, x, y)} -> step list (without rng / positions)"""
    steps = []
    mg = v3tables.magic(game)
    slots = sorted(party)
    for sid in spell_ids(game):
        r = mg[sid]
        mn, mx, side, shape = v3tables.w(r, 0x1e), v3tables.w(r, 0x20), v3tables.w(r, 0x30), v3tables.w(r, 0x32)
        # caster: the party member whose ring [mn, mx] holds some but not all of the others (friend / both side), else rotate
        best = None
        for k, sl in enumerate(slots):
            ax, ay = party[sl][1], party[sl][2]
            ds = [abs(party[o][1] - ax) + abs(party[o][2] - ay) for o in slots if o != sl]
            if shape == 4:
                inside = len(ds)
            elif shape == 5:
                inside = sum(1 for o in slots if o != sl and (party[o][1] == ax if True else 0))
            else:
                inside = sum(1 for d in ds if mn <= d <= mx)
            sc = (abs(inside - len(ds) / 2.0), k)
            if best is None or sc < best[0]:
                best = (sc, sl)
        caster = best[1]
        if side == 0:
            caster = slots[(sid * 3) % len(slots)]
        mid = (mn + mx) // 2
        if shape == 3:
            ds = sorted({d for d in (mn - 1, mn, mid, mx, mx + 1) if d >= 1})
            place_a = [dict(d=d, dir='any') for d in ds]
            place_b = [dict(d=mn, dir='hi'), dict(d=mx, dir='hi'), dict(d=mid, dir='lo'), dict(d=mx + 1, dir='hi')]
        elif shape == 4:
            place_a = [dict(d=1, dir='any'), dict(d=5, dir='any'), dict(d=12, dir='any'), dict(d=20, dir='any')]
            place_b = [dict(d=2, dir='hi'), dict(d=9, dir='lo'), dict(d=16, dir='any')]
        else:   # shape 5: along the facing axis (front / back) and off it
            place_a = [dict(d=mn, dir='front'), dict(d=mid, dir='back'), dict(d=mx, dir='front'), dict(d=mx + 1, dir='back'), dict(d=2, dir='side')]
            place_b = [dict(d=1, dir='back'), dict(d=3, dir='side'), dict(d=mx, dir='back')]
        hurt = ['F:hp=10'] if side in (1, 2) else []
        base = dict(kind='c', id=sid, actor=caster, shape=shape, side=side, rng_min=mn, rng_max=mx)
        steps.append(dict(base, name='c%d-a' % sid, place=place_a, sets=hurt))
        steps.append(dict(base, name='c%d-b' % sid, place=place_b, sets=hurt + (['E:hp=250'] if side != 1 else [])))
        # friend-side spells again with a dead party member (revive spells) and a dummy next to nothing
        if side in (1, 2):
            other = slots[-1] if slots[-1] != caster else slots[0]
            steps.append(dict(base, name='c%d-dead' % sid, place=place_a[:2], sets=['F:hp=10', '%d:hp=0' % other, '%d:st=1' % other]))
    return steps


def item_steps(game):
    """item id -> list of (suffix, target kind, target sets).  Target states: hurt (hp 10), full, dead, and each status (hp 10)."""
    il = v3tables.items(game)
    steps = []
    SIMPLE = [('hurt', 'self', ['T:hp=10', 'T:mp=10']), ('full', 'party', [])]
    for it in ITEMS[game]:
        rec = il[it]
        code = v3tables.w(rec, 0x34)
        hp, mp = v3tables.w(rec, 0x16), v3tables.w(rec, 0x18)
        special = it in ((6, 7, 8, 9, 183) if game == 1 else (6, 7, 8, 9, 163))
        variants = [('hurt', 'self', ['T:hp=10', 'T:mp=10']), ('full', 'party', []), ('dead', 'party', ['T:hp=0', 'T:st=1'])]
        if special or code:
            sts = (1, 2, 3, 4, 5, 6, 8) if special else tuple({code, 2, 3} - {1})
            for s_ in sts:
                if s_ == 1:
                    continue
                variants.append(('st%d' % s_, 'party', ['T:hp=10', 'T:st=%d' % s_]))
        if it in (1, 3, 4, 5):
            variants = variants[:2] + [('dummy', 'dummy', ['T:hp=10'])]     # an item on an enemy next to the user
        if it in (175, 176, 177, 178, 179, 180, 155, 156, 157, 158, 159, 160):
            variants = variants[:2]
        if it in (181, 182, 161, 162):
            variants = [('hurt', 'self', ['T:hp=10', 'T:mp=10']), ('full', 'party', [])]
        for suf, tk, sets in variants:
            steps.append(dict(kind='i', id=1000 + it, item=it, name='i%d-%s' % (it, suf), tkind=tk, sets=sets))
    return steps


def main():
    game = int(sys.argv[1])
    src, outp = sys.argv[2], sys.argv[3]
    mode = sys.argv[4] if len(sys.argv) > 4 else 'all'          # all / spells / items
    d = bytearray(open(src, 'rb').read())
    hdr = struct.unpack_from('<I', d, 0)[0]
    inv_off = 0x70 if game == 2 else 0x50
    recs = [bytearray(d[hdr + REC * i: hdr + REC * (i + 1)]) for i in range(50)]

    def g(i, off, fmt='<h'):
        return struct.unpack_from(fmt, recs[i], off)[0]

    def s(i, off, v, fmt='<h'):
        struct.pack_into(fmt, recs[i], off, v)
    by_id = {g(i, 0, '<H'): i for i in range(10) if g(i, 0, '<H')}
    base = None
    for i in range(10, 50):
        if g(i, 0, '<H') and g(i, 0x12, '<H') not in (1, 7) and g(i, 0x10, '<H') == 0:
            base = i
            break
    basecopy = bytearray(recs[base])
    for i in range(10, 50):
        recs[i][:] = bytes(REC)
    party = {i: (g(i, 0, '<H'), g(i, 8, '<i'), g(i, 0xc, '<i')) for i in range(10) if g(i, 0, '<H')}
    ax, ay = max(x for _, x, _ in party.values()) + 1, min(y for _, _, y in party.values())
    for k, sl in enumerate(POOL):
        recs[sl][:] = basecopy
        s(sl, 8, ax + k, '<i')
        s(sl, 0xc, ay, '<i')
        s(sl, 0x24, POOL_HP)
        s(sl, 0x26, POOL_HP)
        s(sl, 0x34, POOL_MGR)
    steps = []
    if mode in ('all', 'spells'):
        steps += build_steps(game, party)
    if mode in ('all', 'items'):
        # user: a party member with a gap to the others; target kinds resolved live
        ist = item_steps(game)
        slots = sorted(party)
        sacr = slots[-1]          # the unit that plays the dead target: the exe frees a dead unit's sprite after the action, so it is never an actor
        acts = [k for k in slots if k != sacr]
        for n, st in enumerate(ist):
            st['actor'] = acts[(n * 2 + 1) % len(acts)]
            others = [k for k in acts if k != st['actor']]
            if st['tkind'] == 'party':
                st['target_slot'] = sacr if 'T:st=1' in st['sets'] else others[(n * 3) % len(others)]
        steps += ist
    # spell lists
    lists = {}
    for st in steps:
        if st['kind'] == 'c':
            lists.setdefault(st['actor'], [])
            if st['id'] not in lists[st['actor']]:
                lists[st['actor']].append(st['id'])
    for i in party:
        lst = lists.get(i, [])[:10]
        for k in range(10):
            s(i, 0x38 + 2 * k, lst[k] if k < len(lst) else 0)
        s(i, 0x28, 99)
        s(i, 0x2a, 99)
    for i in range(50):
        d[hdr + REC * i: hdr + REC * (i + 1)] = recs[i]
    # inventory: every battle item x 9, the rest empty
    for k in range(80):
        struct.pack_into('<HH', d, inv_off + 4 * k, ITEMS[game][k] if k < len(ITEMS[game]) else 0, 9 if k < len(ITEMS[game]) else 0)
    os.makedirs(os.path.dirname(os.path.abspath(outp)), exist_ok=True)
    open(outp + '_SAVE30.DAT', 'wb').write(d)
    out = []
    rx, ry, rz = 1111, 2222, 3333
    for st in steps:
        rx, ry, rz = (rx * 7 + 101) % 30000 + 5, (ry * 11 + 203) % 30000 + 7, (rz * 13 + 307) % 30000 + 9
        a = st['actor']
        out.append(dict(st, actor_id=party[a][0], rng=[rx, ry, rz], pool=POOL, pool_mgr=POOL_MGR, game=game,
                        inv=[ITEMS[game][k] for k in range(len(ITEMS[game]))],
                        base={str(i): [party[i][1], party[i][2]] for i in party}))
    json.dump(out, open(outp + '_steps.json', 'w'), indent=1)
    print('wrote', len(out), 'steps (', sum(1 for x in out if x['kind'] == 'c'), 'spell,', sum(1 for x in out if x['kind'] == 'i'), 'item )')


if __name__ == '__main__':
    main()
