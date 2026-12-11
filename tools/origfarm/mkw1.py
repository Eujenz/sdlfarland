"""V37: weapon steps on the t1 / t2 layouts (out/origfarm/lay/t<g>_steps.json -> w<g>_steps.json): every party slot attacks the dummy
(pool slot 0) at distance 1 and 2, one RNG triple per step.  Record / replay with tools/dlcap/dlbatch.py [--game 2] --steps-file w<g>_steps.json.

  python tools/origfarm/mkw1.py [--game 2]"""
import json
import os
import random
import sys

LAY = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'out', 'origfarm', 'lay')


def main():
    g = 2 if '--game' in sys.argv and sys.argv[sys.argv.index('--game') + 1] == '2' else 1
    t = json.load(open(os.path.join(LAY, 't%d_steps.json' % g)))
    base = t[0]
    random.seed(37 if g == 1 else 237)
    out = []
    for ai in sorted(int(k) for k in base['base']):
        for td in (1, 2):
            st = {k: base[k] for k in ('pool', 'pool_mgr', 'base')}
            st.update(name='w%d-d%d' % (ai, td), actor=ai, actor_id=None, kind='w', id=0, tkind='dummy', tdist=td, sets=[],
                      rng=[random.randint(1, 30000) for _ in range(3)])
            out.append(st)
    if g == 2:
        # the t2 party carries no bow, and the original loads the Missile APD at the battle start only when a unit holds one (0x425d65): a bow
        # injected later crashes the guest.  Layout t2b = t2 with item 170 (class 3) on slots 0 and 1 in the save; w2b_steps.json shoots from them
        import shutil
        import struct
        d = bytearray(open(os.path.join(LAY, 't2_SAVE30.DAT'), 'rb').read())
        hdr = struct.unpack_from('<I', d, 0)[0]
        for sl in (0, 1):
            struct.pack_into('<H', d, hdr + 0x7c * sl + 0x14, 170)
        open(os.path.join(LAY, 't2b_SAVE30.DAT'), 'wb').write(d)
        shutil.copyfile(os.path.join(LAY, 't2_steps.json'), os.path.join(LAY, 't2b_steps.json'))
        bow = []
        for ai in (0, 1):
            for td in (1, 2, 3):
                st = {k: base[k] for k in ('pool', 'pool_mgr', 'base')}
                st.update(name='w%d-bow-d%d' % (ai, td), actor=ai, actor_id=None, kind='w', id=0, tkind='dummy', tdist=td, sets=[],
                          rng=[random.randint(1, 30000) for _ in range(3)])
                bow.append(st)
        json.dump(bow, open(os.path.join(LAY, 'w2b_steps.json'), 'w'))
        print(len(bow), 'bow steps (layout t2b)')
        # the t2 save leaves slots 2 - 6 unarmed (weapon 0): the original and the port refuse their attacks, so their ATTACKn were never seen.
        # Layout t2w = t2 with one weapon each that the slot may equip (ITEM +0x36 bit id - 1), spread over ITEM +0x30 = the ATTACKn played
        d = bytearray(open(os.path.join(LAY, 't2_SAVE30.DAT'), 'rb').read())
        arm = {2: 50, 3: 25, 4: 41, 5: 76, 6: 60}   # ATTACK1 / 3 / 2 / 4 (class 2) / 1
        for sl, it in arm.items():
            struct.pack_into('<H', d, hdr + 0x7c * sl + 0x14, it)
        open(os.path.join(LAY, 't2w_SAVE30.DAT'), 'wb').write(d)
        shutil.copyfile(os.path.join(LAY, 't2_steps.json'), os.path.join(LAY, 't2w_steps.json'))
        arms = []
        for ai in sorted(arm):
            for td in (1, 2):
                st = {k: base[k] for k in ('pool', 'pool_mgr', 'base')}
                st.update(name='w%d-arm%d-d%d' % (ai, arm[ai], td), actor=ai, actor_id=None, kind='w', id=0, tkind='dummy', tdist=td, sets=[],
                          rng=[random.randint(1, 30000) for _ in range(3)])
                arms.append(st)
        json.dump(arms, open(os.path.join(LAY, 'w2w_steps.json'), 'w'))
        print(len(arms), 'armed steps (layout t2w)')
    json.dump(out, open(os.path.join(LAY, 'w%d_steps.json' % g), 'w'))
    print(len(out), 'steps')


if __name__ == '__main__':
    main()
