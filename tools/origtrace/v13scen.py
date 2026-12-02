"""V13 scenario builder: FS2 TARGETED spells (shape 0 single, 1 area at the target, 2 line) against the original.

  python v13scen.py <battle save SAVE30.DAT of FS2 ev14> <out prefix>
      -> <prefix>_SAVE30.DAT (layout), <prefix>_steps.json (declarative step list used by v13drive.py and v13port.py)

Layout: enemy placement removed; a pool of 4 enemy dummies (slots 10..13, copies of the first enemy, HP 300) that every step moves
next to the chosen target tile; every party member gets MaxMP 99 and the spells it casts.  The target tile itself is chosen at run
time by v13drive.py from the range map the original builds (state-trace.md 11 / verify v13): it has to satisfy 0x4013f8, i.e. be a
flagged tile of the range map whose map cell has attr0 == attr1 == 0.  Step kinds: e = enemy dummy (+ extras around it), f = friend
(+ party extras around it, all hurt first), s = self (rng min 0), l = line (dummy + extras further along the line).
"""
import json
import os
import struct
import sys

REC = 0x7c
POOL = [10, 11, 12, 13]
POOL_MGR = 20      # the dummies' MGR (the event 14 enemies resist almost everything down to 1 damage)

# (name, caster id, spell, kind, extras, wanted distance, sets: list of 'T:fld=val' / 'X:fld=val' (T = main target, X = every extra))
STEPS = [
    ('s1-e', 5, 1, 'e', 2, 4, []),
    ('s1-e-lv30', 5, 1, 'e', 2, 4, ['C:lv=30']),
    ('s1-e-lv5', 5, 1, 'e', 2, 4, ['C:lv=5']),
    ('s5-e', 3, 5, 'e', 0, 3, []),
    ('s20-e', 5, 20, 'e', 2, 3, []),
    ('s30-e', 7, 30, 'e', 2, 3, []),
    ('s23-e', 4, 23, 'e', 0, 3, []),
    ('s24-e', 4, 24, 'e', 0, 3, []),
    ('s34-e', 7, 34, 'e', 2, 3, []),
    ('s50-e', 4, 50, 'e', 2, 3, []),
    ('s51-e', 4, 51, 'e', 0, 3, []),
    ('s52-e', 4, 52, 'e', 0, 3, []),
    ('s11-e', 4, 11, 'e', 2, 3, []),
    ('s79-e', 6, 79, 'e', 2, 3, []),
    ('s80-e', 6, 80, 'e', 0, 3, []),
    ('s81-e', 6, 81, 'e', 0, 3, []),
    ('s55-e', 3, 55, 'e', 0, 3, []),
    ('s40-f', 3, 40, 'f', 2, 3, []),
    ('s10-f', 6, 10, 'f', 2, 3, ['T:st=2']),
    ('s13-f', 3, 13, 'f', 2, 3, ['T:st=6']),
    ('s45-f', 3, 45, 'f', 2, 3, ['T:st=3']),
    ('s2-f', 1, 2, 'f', 0, 3, []),
    ('s3-f', 1, 3, 'f', 0, 3, []),
    ('s21-f', 5, 21, 'f', 0, 3, []),
    ('s22-f', 5, 22, 'f', 0, 3, []),
    ('s25-f', 5, 25, 'f', 0, 3, []),
    ('s32-f', 3, 32, 'f', 0, 3, []),
    ('s33-f', 3, 33, 'f', 0, 3, []),
    ('s35-f', 7, 35, 'f', 0, 3, []),
    ('s44-f', 3, 44, 'f', 0, 3, []),
    ('s41-f', 3, 41, 'f', 0, 3, ['T:st=1', 'T:hp=0']),
    ('s71-l', 4, 71, 'l', 1, 2, []),
    ('s72-l', 4, 72, 'l', 1, 2, []),
    ('s73-l', 4, 73, 'l', 1, 2, []),
    ('s74-l', 4, 74, 'l', 1, 2, []),
    ('s75-l', 4, 75, 'l', 1, 2, []),
    ('s76-l', 4, 76, 'l', 1, 2, []),
    ('s77-l', 4, 77, 'l', 1, 2, []),
    # 39..: more coverage (V13 second batch)
    ('s2-thaw-f', 1, 2, 'f', 0, 3, ['T:st=5']),
    ('s1-thaw-e', 5, 1, 'e', 1, 4, ['T:st=5']),
    ('s40-self', 3, 40, 'f', 1, 0, []),
    ('s71-l2', 4, 71, 'l', 2, 2, []),
    ('s72-l2', 4, 72, 'l', 2, 2, []),
    ('s23-rep1', 4, 23, 'e', 0, 3, []), ('s23-rep2', 4, 23, 'e', 0, 3, []), ('s23-rep3', 4, 23, 'e', 0, 3, []),
    ('s23-rep4', 4, 23, 'e', 0, 3, []), ('s23-rep5', 4, 23, 'e', 0, 3, []), ('s23-rep6', 4, 23, 'e', 0, 3, []),
    ('s11-rep1', 4, 11, 'e', 0, 3, []), ('s11-rep2', 4, 11, 'e', 0, 3, []), ('s11-rep3', 4, 11, 'e', 0, 3, []),
    ('s11-rep4', 4, 11, 'e', 0, 3, []), ('s11-rep5', 4, 11, 'e', 0, 3, []), ('s11-rep6', 4, 11, 'e', 0, 3, []),
    ('s52-rep1', 4, 52, 'e', 0, 3, []), ('s52-rep2', 4, 52, 'e', 0, 3, []), ('s52-rep3', 4, 52, 'e', 0, 3, []),
    ('s52-rep4', 4, 52, 'e', 0, 3, []), ('s52-rep5', 4, 52, 'e', 0, 3, []), ('s52-rep6', 4, 52, 'e', 0, 3, []),
    ('s5-rep1', 3, 5, 'e', 0, 3, []), ('s5-rep2', 3, 5, 'e', 0, 3, []), ('s5-rep3', 3, 5, 'e', 0, 3, []),
    ('s5-rep4', 3, 5, 'e', 0, 3, []), ('s5-rep5', 3, 5, 'e', 0, 3, []), ('s5-rep6', 3, 5, 'e', 0, 3, []),
    # kills last: the exe frees a dead generic enemy's sprite, after which the slot can no longer be targeted ("no target" popup)
    ('s20-kill', 5, 20, 'e', 0, 3, ['T:hp=1', 'P:3']),
    ('s20-lvup', 5, 20, 'e', 0, 3, ['T:hp=1', 'C:exp=1195', 'P:2']),
    # third batch: more paralysis samples (the first 7 landed 6 times against an expected 2.8)
    ('s5-more1', 3, 5, 'e', 0, 3, []),
    ('s5-more2', 3, 5, 'e', 0, 3, []),
    ('s5-more3', 3, 5, 'e', 0, 3, []),
    ('s5-more4', 3, 5, 'e', 0, 3, []),
    ('s5-more5', 3, 5, 'e', 0, 3, []),
    ('s5-more6', 3, 5, 'e', 0, 3, []),
    ('s5-more7', 3, 5, 'e', 0, 3, []),
    ('s5-more8', 3, 5, 'e', 0, 3, []),
    ('s5-more9', 3, 5, 'e', 0, 3, []),
    ('s5-more10', 3, 5, 'e', 0, 3, []),
    ('s5-more11', 3, 5, 'e', 0, 3, []),
    ('s5-more12', 3, 5, 'e', 0, 3, []),
    ('s5-more13', 3, 5, 'e', 0, 3, []),
    ('s5-more14', 3, 5, 'e', 0, 3, []),
    ('s5-more15', 3, 5, 'e', 0, 3, []),
    ('s5-more16', 3, 5, 'e', 0, 3, []),
]


def main():
    src, outp = sys.argv[1], sys.argv[2]
    d = bytearray(open(src, 'rb').read())
    hdr = struct.unpack_from('<I', d, 0)[0]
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
    occ = {(g(i, 8, '<i'), g(i, 0xc, '<i')) for i in range(10) if g(i, 0, '<H')}
    # pool: copies of the first enemy, far from the party for now (v13drive parks them on tiles it checks live)
    ax, ay = max(x for x, y in occ) + 1, min(y for x, y in occ)
    for k, sl in enumerate(POOL):
        recs[sl][:] = basecopy
        s(sl, 8, ax + k, '<i')
        s(sl, 0xc, ay, '<i')
        s(sl, 0x24, 300)
        s(sl, 0x26, 300)
        s(sl, 0x34, POOL_MGR)
    # casters
    spells = {}
    for name, uid, sid, *_ in STEPS:
        spells.setdefault(uid, [])
        if sid not in spells[uid]:
            spells[uid].append(sid)
    for uid, i in by_id.items():
        lst = spells.get(uid, [])[:10]
        for k in range(10):
            s(i, 0x38 + 2 * k, lst[k] if k < len(lst) else 0)
        s(i, 0x28, 99)
        s(i, 0x2a, 99)
    for i in range(50):
        d[hdr + REC * i: hdr + REC * (i + 1)] = recs[i]
    os.makedirs(os.path.dirname(os.path.abspath(outp)), exist_ok=True)
    open(outp + '_SAVE30.DAT', 'wb').write(d)
    steps = []
    rx, ry, rz = 1111, 2222, 3333
    for n, (name, uid, sid, kind, nex, dist, sets) in enumerate(STEPS):
        if uid not in by_id:
            print('skip', name)
            continue
        rx, ry, rz = (rx * 7 + 101) % 30000 + 5, (ry * 11 + 203) % 30000 + 7, (rz * 13 + 307) % 30000 + 9
        steps.append(dict(name=name, actor=by_id[uid], actor_id=uid, kind='s', id=sid, tkind=kind, nex=nex, dist=dist, sets=[x for x in sets if not x.startswith('P:')],
                          pool_main=next((int(x[2:]) for x in sets if x.startswith('P:')), 0), rng=[rx, ry, rz], pool=POOL, pool_mgr=POOL_MGR, base={str(i): [g(i, 8, '<i'), g(i, 0xc, '<i')] for i in range(10)
                                                              if g(i, 0, '<H')}))
    json.dump(steps, open(outp + '_steps.json', 'w'), indent=1)
    print('wrote', len(steps), 'steps')


if __name__ == '__main__':
    main()
