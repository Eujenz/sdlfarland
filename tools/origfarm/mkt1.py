"""V35: the FS1 targeted-spell layout (`t1`): v13scen.py's builder with a step list generated from FS1's MAGIC table.

  python tools/origfarm/mkt1.py            # needs out/origfarm/lay/sv1/SAVE30.DAT (mklayout.py); writes out/origfarm/lay/t1_SAVE30.DAT + t1_steps.json

Every FS1 spell with shape 0 / 1 / 2 (single target, area at the target, line) and an animation or a wave gets one step; the casters get the spells round robin
(at most 10 each), MaxMP 99, one enemy-dummy pool.  kind e = enemy target (+2 extras for area spells), f = friend target, l = line.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, 'tools', 'origtrace'))
import v13scen                              # noqa: E402
import v3tables as T                        # noqa: E402

CURE = {10: 'T:st=2', 13: 'T:st=6', 45: 'T:st=3', 41: 'T:st=1'}


def main():
    src = os.path.join(REPO, 'out', 'origfarm', 'lay', 'sv1', 'SAVE30.DAT')
    d = open(src, 'rb').read()
    hdr = struct.unpack_from('<I', d, 0)[0]
    uids = [struct.unpack_from('<H', d, hdr + 0x7c * i)[0] for i in range(10)]
    uids = [u for u in uids if u]
    steps = []
    k = 0
    for i, r in enumerate(T.magic(1)):
        shape, side = T.w(r, 0x32), T.w(r, 0x30)
        if not i or shape not in (0, 1, 2) or i in (67, 68, 69, 70):
            continue
        if r[0x22:0x2a].split(b'\0')[0] in (b'', b'0') and T.w(r, 0x2e) == 0:
            continue
        uid = uids[k % len(uids)]
        k += 1
        if shape == 2:
            steps.append(('s%d-l' % i, uid, i, 'l', 1, 2, []))
        elif side == 1:
            sets = [CURE[i]] if i in CURE else []
            if i == 41:
                sets.append('T:hp=0')
            steps.append(('s%d-f' % i, uid, i, 'f', 2 if shape == 1 else 0, 3, sets))
        else:
            steps.append(('s%d-e' % i, uid, i, 'e', 2 if shape == 1 else 0, 3, []))
    v13scen.STEPS = steps
    v13scen.POOL = [10, 11, 12, 13]
    out = os.path.join(REPO, 'out', 'origfarm', 'lay', 't1')
    sys.argv = ['v13scen', src, out]
    v13scen.main()
    print(len(steps), 'FS1 targeted steps')


if __name__ == '__main__':
    main()
