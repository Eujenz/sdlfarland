"""V3-V5 scenario builder: turns a port-written battle save (FARLAND_STOP_AT_BATTLE) into a test layout and writes the step list
that BOTH sides run (port: FARLAND_TEST_SEQ, original: v3drive.py).

  python v3scen.py 1 out/fs1_ev12_SAVE30.DAT out/v3/fs1     -> out/v3/fs1_SAVE30.DAT, fs1_seq.txt, fs1_steps.json
  python v3scen.py 2 out/fs2_ev9_SAVE30.DAT  out/v3/fs2

Layout: every party member keeps its tile; for each step a dummy enemy (copy of the first enemy record, slots 20..49) is put at the
wanted distance from the actor (free tile, S/E/W/N).  Casters get exactly the spells under test as their learned list, MaxMP 99,
inventory slot 0 = item 1 x 9.  Step record (steps.json): name, actor slot, actor id, kind (w/s/i), id, target (x, y), sets, rng.
"""
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v3tables  # noqa: E402

REC = 0x7c

# (name, actor unit id, kind, id, distance, sets as (target 'T' | 'A' | slot, field, value))
STEPS = {
    1: [
        ('w-id1', 1, 'w', 0, 1, []), ('w-id2', 2, 'w', 0, 1, []), ('w-id4', 4, 'w', 0, 1, []), ('w-id6', 6, 'w', 0, 1, []),
        ('w-id5', 5, 'w', 0, 1, []), ('w-id3', 3, 'w', 0, 1, []), ('w-id8', 8, 'w', 0, 1, []), ('w-id9', 9, 'w', 0, 1, []),
        ('w-id7', 7, 'w', 0, 1, []),
        ('s60-id1', 1, 's', 60, 1, []), ('s62-id2', 2, 's', 62, 1, []), ('s65-id4', 4, 's', 65, 2, []),
        ('s1-id3', 3, 's', 1, 3, []), ('s4-id3', 3, 's', 4, 2, []),
        ('s20-id5', 5, 's', 20, 2, []), ('s29-id5', 5, 's', 29, 3, []),
        ('s30-id9', 9, 's', 30, 2, []), ('s35-id9', 9, 's', 35, 3, []),
        ('s11-id8', 8, 's', 11, 2, []), ('s12-id8', 8, 's', 12, 3, []),
        ('s40-id6', 6, 's', 40, 0, []), ('s53-id8', 8, 's', 53, 2, []), ('s34-id9', 9, 's', 34, 2, []), ('s24-id5', 5, 's', 24, 2, []),
        ('i1-id6', 6, 'i', 1, 0, [('A', 'hp', 20)]),
        ('kill-id1', 1, 'w', 0, 1, [('T', 'hp', 1)]),
        ('lvup-id2', 2, 'w', 0, 1, [('T', 'hp', 1), ('A', 'exp', 1195)]),
        ('killspell-id3', 3, 's', 1, 3, [('T', 'hp', 1)]),
    ],
    2: [
        ('w-id1', 1, 'w', 0, 1, []), ('w-id2', 2, 'w', 0, 1, []), ('w-id3', 3, 'w', 0, 1, []), ('w-id4', 4, 'w', 0, 1, []),
        ('w-id5', 5, 'w', 0, 1, []), ('w-id6', 6, 'w', 0, 1, []), ('w-id7', 7, 'w', 0, 1, []),
        ('s1-id1', 1, 's', 1, 3, []), ('s4-id1', 1, 's', 4, 2, []),
        ('s11-id6', 6, 's', 11, 2, []), ('s10-id6', 6, 's', 10, 0, []),
        ('s20-id5', 5, 's', 20, 2, []), ('s22-id5', 5, 's', 22, 0, []),
        ('s30-id7', 7, 's', 30, 2, []), ('s34-id7', 7, 's', 34, 2, []),
        ('s50-id4', 4, 's', 50, 2, []), ('s52-id4', 4, 's', 52, 2, []),
        ('s40-id3', 3, 's', 40, 0, []),
        ('i1-id3', 3, 'i', 1, 0, [('A', 'hp', 10)]),
        ('kill-id1', 1, 'w', 0, 1, [('T', 'hp', 1)]),
        ('lvup-id2', 2, 'w', 0, 1, [('T', 'hp', 1), ('A', 'exp', 195)]),
        ('killspell-id1', 1, 's', 1, 3, [('T', 'hp', 1)]),
    ],
}
# spell list of each caster (unit id -> spell ids); the popup index = position
CASTERS = {
    1: {1: [60], 2: [62], 4: [65], 3: [1, 4], 5: [20, 29, 22, 24], 9: [30, 35, 34], 8: [11, 12, 53], 6: [40]},
    2: {1: [1, 4], 6: [11, 10], 5: [20, 22], 7: [30, 34], 4: [50, 52], 3: [40]},
}
RANGE = {}


def weapon_range(game, item):
    r = v3tables.items(game)[item]
    return v3tables.w(r, 0x2a), v3tables.w(r, 0x2c)


def main():
    game = int(sys.argv[1])
    src, outp = sys.argv[2], sys.argv[3]
    d = bytearray(open(src, 'rb').read())
    hdr = struct.unpack_from('<I', d, 0)[0]
    inv = 0x70 if game == 2 else 0x50
    recs = [bytearray(d[hdr + REC * i: hdr + REC * (i + 1)]) for i in range(50)]

    def g(i, off, fmt='<h'):
        return struct.unpack_from(fmt, recs[i], off)[0]

    def s(i, off, v, fmt='<h'):
        struct.pack_into(fmt, recs[i], off, v)
    by_id = {}
    for i in range(10):
        if g(i, 0, '<H'):
            by_id[g(i, 0, '<H')] = i
    occ = {(g(i, 8, '<i'), g(i, 0xc, '<i')) for i in range(50) if g(i, 0, '<H')}
    base = None
    for i in range(10, 50):
        if g(i, 0, '<H') and g(i, 0x12, '<H') not in (1, 7) and g(i, 0x10, '<H') == 0:
            base = i
            break
    basecopy = bytearray(recs[base])
    for i in range(10, 50):          # drop the original enemy placement: only the dummies fight
        recs[i][:] = bytes(REC)
    free = list(range(10, 50))
    occ = {(g(i, 8, '<i'), g(i, 0xc, '<i')) for i in range(10) if g(i, 0, '<H')}
    # casters
    for uid, spells in CASTERS[game].items():
        if uid not in by_id:
            continue
        i = by_id[uid]
        for k in range(10):
            s(i, 0x38 + 2 * k, spells[k] if k < len(spells) else 0)
        s(i, 0x28, 99)
        s(i, 0x2a, 99)
    # inventory
    struct.pack_into('<HH', d, inv, 1, 9)
    steps, seq = [], []
    rx, ry, rz = 1111, 2222, 3333
    for n, (name, uid, kind, sid, dist, sets) in enumerate(STEPS[game]):
        if uid not in by_id:
            print('skip', name, 'no unit id', uid)
            continue
        ai = by_id[uid]
        ax, ay = g(ai, 8, '<i'), g(ai, 0xc, '<i')
        if kind == 'i' or (kind == 's' and dist == 0):
            tx, ty, ti = ax, ay, ai          # self-target (heal / item)
        else:
            if kind == 'w':
                wp = g(ai, 0x14, '<H')
                rmin, rmax = weapon_range(game, wp)
                dist = max(rmin, 1)
            tx = ty = None
            for dx, dy in ((0, 1), (1, 0), (-1, 0), (0, -1)):
                x, y = ax + dx * dist, ay + dy * dist
                if x >= 0 and y >= 0 and (x, y) not in occ:
                    tx, ty = x, y
                    break
            if tx is None:
                print('no free tile for', name)
                continue
            ti = free.pop(0)
            recs[ti][:] = basecopy
            s(ti, 8, tx, '<i')
            s(ti, 0xc, ty, '<i')
            occ.add((tx, ty))
        # sets: T = target slot, A = actor slot
        so = []
        for who, fld, val in sets:
            sl = ti if who == 'T' else ai if who == 'A' else who
            so.append('%d:%s=%d' % (sl, fld, val))
        rx, ry, rz = (rx * 7 + 101) % 30000 + 5, (ry * 11 + 203) % 30000 + 7, (rz * 13 + 307) % 30000 + 9
        act = 0 if kind == 'w' else sid if kind == 's' else 1000 + sid
        seq.append('%d %d %d %d %d %d %d %s' % (rx, ry, rz, ai, act, tx, ty, ' '.join(so)))
        spell_idx = CASTERS[game].get(uid, []).index(sid) if kind == 's' else None
        steps.append(dict(name=name, rng=[rx, ry, rz], actor=ai, actor_id=uid, ax=ax, ay=ay, kind=kind, id=sid, act=act,
                          tx=tx, ty=ty, tslot=ti, sets=so, spell_idx=spell_idx))
    for i in range(50):
        d[hdr + REC * i: hdr + REC * (i + 1)] = recs[i]
    os.makedirs(os.path.dirname(outp), exist_ok=True)
    open(outp + '_SAVE30.DAT', 'wb').write(d)
    open(outp + '_seq.txt', 'w').write('\n'.join(seq) + '\n')
    json.dump(steps, open(outp + '_steps.json', 'w'), indent=1)
    print('wrote', len(steps), 'steps;', len(free), 'free slots left')


if __name__ == '__main__':
    main()
