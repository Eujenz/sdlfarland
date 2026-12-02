"""V23 (from v16cam.py): see-through dither and ground shadow with an ODD camera, option EnablePermiation (0x46f198) poked on / off.  Original (served instance, FS2 battle layout): poke the scroll words (0x46f0e0 / 0x46f0e4),
wait for a redraw, Ctrl+F5 capture.  Writes out/v16/img/o_cam_<dx>_<dy>.png (dx / dy = offset from the camera the battle had) and a json with the words.

  python v23seecam.py --inst 181 --out out/v16/img [--offs 0,0 1,0 0,1 1,1 3,2]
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

SCROLL = 0x46f0e0
SEEOPT = 0x46f198


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=61)
    ap.add_argument('--out', required=True)
    ap.add_argument('--offs', nargs='*', default=['0,0', '1,0', '0,1', '1,1', '3,2'])
    ap.add_argument('--prefix', default='o_see')
    ap.add_argument('--see', nargs='*', type=int, default=[1, 0])
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    o = Orig(a.inst, 2, out=None)
    capdir = os.path.join(instmod.OUT, 'inst%d' % a.inst, 'capture')
    cx0, cy0 = struct.unpack('<2i', o.m.read(SCROLL, 8))
    sbase = o.m.u32(0x4711bc)
    handles = []                      # body / shadow / overlay sprite handles of every unit: their screen position words (+0x2e / +0x30) are
    for k in range(50):               # only recomputed by the exe's own scroll routine, a raw poke of the scroll words leaves them behind
        b = o.unit(k)
        if struct.unpack_from('<H', b, 0)[0]:
            handles += [h for h in struct.unpack_from('<3I', b, 0x70) if 0 < h < 512]
    cur = [0, 0]                      # offset already applied to the sprites
    print('camera words', cx0, cy0, 'ui', o.ui())
    log = {}
    for off in a.offs:
        dx, dy = [int(v) for v in off.split(',')]
        o.m.write(SCROLL, struct.pack('<2i', cx0 + dx, cy0 + dy))
        for h in handles:
            xy = struct.unpack('<2h', o.m.read(sbase + h * 0x60 + 0x2e, 4))
            o.m.write(sbase + h * 0x60 + 0x2e, struct.pack('<2h', xy[0] - (dx - cur[0]), xy[1] - (dy - cur[1])))
        cur = [dx, dy]
        for see in a.see:
            o.m.write(SEEOPT, struct.pack('<I', see))
            time.sleep(1.2)
            got = struct.unpack('<2i', o.m.read(SCROLL, 8))
            before = set(os.listdir(capdir))
            o.d.key('C+F5')
            time.sleep(1.2)
            new = sorted(set(os.listdir(capdir)) - before)
            if not new:
                print('no capture for', off)
                continue
            dst = os.path.join(a.out, '%s%d_%d_%d%s' % (a.prefix, see, dx, dy, os.path.splitext(new[-1])[1]))
            shutil.copy(os.path.join(capdir, new[-1]), dst)
            log['%d,%d,%d' % (see, dx, dy)] = dict(cam=[cx0 + dx, cy0 + dy], read_back=list(got))
            print(off, 'see', see, 'cam', cx0 + dx, cy0 + dy, 'read back', got, '->', dst)
    json.dump(log, open(os.path.join(a.out, a.prefix + '.json'), 'w'))
    # leave the camera and the sprites as they were
    o.m.write(SCROLL, struct.pack('<2i', cx0, cy0))
    for h in handles:
        xy = struct.unpack('<2h', o.m.read(sbase + h * 0x60 + 0x2e, 4))
        o.m.write(sbase + h * 0x60 + 0x2e, struct.pack('<2h', xy[0] + cur[0], xy[1] + cur[1]))


if __name__ == '__main__':
    main()
