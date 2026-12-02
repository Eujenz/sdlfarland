"""V16: make the ORIGINAL move a unit (real ENTER on the unit, then ENTER on a reachable tile) in the FS2 battle layout and look at what the
sprite code leaves behind: the body / shadow sprite words +0x2e..+0x38 (screen position + offsets, 0x43b67e writes +0x32 / +0x34 for a
levitating unit, 0x417xxx) and a Ctrl+F5 frame.

  python v16move.py --inst 61 --slot 0 --from 32,29 --to 34,29 --st 0 --out out/v16/img --tag mv_st0
"""
import argparse
import json
import os
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import inst as instmod  # noqa: E402
from v3lib import Orig  # noqa: E402
from v3drive import wait_ui  # noqa: E402
from v13drive import settle  # noqa: E402
from v16reach import apply_sets  # noqa: E402


def sprites(o, slot):
    sb = o.m.u32(0x4711bc)
    b = o.unit(slot)
    out = {}
    for nm, h in zip(('body', 'shadow', 'overlay'), struct.unpack_from('<3I', b, 0x70)):
        if 0 < h < 512:
            s = o.m.read(sb + h * 0x60, 0x60)
            out[nm] = dict(h=h, pos=struct.unpack_from('<2h', s, 0x2e), offs=struct.unpack_from('<4h', s, 0x32), flags=list(s[0x56:0x5a]), lvl=struct.unpack_from('<H', s, 0x24)[0])
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=61)
    ap.add_argument('--slot', type=int, default=0)
    ap.add_argument('--from', dest='frm', default='32,29')
    ap.add_argument('--to', required=True)
    ap.add_argument('--sets', nargs='*', default=[])
    ap.add_argument('--out', required=True)
    ap.add_argument('--tag', required=True)
    ap.add_argument('--confirm', default='ENTER', help='key sent after the move to leave the facing question')
    a = ap.parse_args()
    o = Orig(a.inst, 2, out='%s/%s.jsonl' % (a.out, a.tag))
    capdir = os.path.join(instmod.OUT, 'inst%d' % a.inst, 'capture')
    fx, fy = [int(v) for v in a.frm.split(',')]
    tx, ty = [int(v) for v in a.to.split(',')]
    if not settle(o, 30, 2.0):
        print('not idle')
        return
    o.restore()
    o.uw(a.slot, 8, fx, '<i')
    o.uw(a.slot, 0xc, fy, '<i')
    apply_sets(o, a.sets)
    time.sleep(1.0)
    for _try in range(4):
        o.cursor(fx, fy)
        time.sleep(1.0)
        o.keys('ENTER')
        if wait_ui(o, 1, 6.0):
            break
    print('selected ui', o.ui(), 'state', struct.unpack_from('<H', o.unit(a.slot), 0x10)[0])
    print('before', json.dumps(sprites(o, a.slot)))
    o.cursor(tx, ty)
    time.sleep(0.3)
    o.keys('ENTER')
    t0 = time.time()
    last = None
    while time.time() - t0 < 25:
        ui = o.ui()
        b = o.unit(a.slot)
        pos = struct.unpack_from('<2i', b, 8)
        cur = (ui, pos)
        if cur != last:
            print('t=%.1f ui %d tile %s' % (time.time() - t0, ui, pos))
            last = cur
        if pos == (tx, ty) and ui != 1:
            break
        time.sleep(0.2)
    time.sleep(1.5)
    print('after move ui', o.ui(), json.dumps(sprites(o, a.slot)))
    if o.ui() != 0:
        o.keys(a.confirm)
        time.sleep(2.5)
        print('after confirm ui', o.ui())
    settle(o, 30, 2.0)
    print('final', json.dumps(sprites(o, a.slot)), 'tile', struct.unpack_from('<2i', o.unit(a.slot), 8))
    before = set(os.listdir(capdir))
    o.d.key('C+F5')
    time.sleep(1.5)
    new = sorted(set(os.listdir(capdir)) - before)
    if new:
        os.makedirs(a.out, exist_ok=True)
        shutil.copy(os.path.join(capdir, new[-1]), os.path.join(a.out, a.tag + os.path.splitext(new[-1])[1]))
        print('capture ->', a.tag)
    o.close()


if __name__ == '__main__':
    main()
