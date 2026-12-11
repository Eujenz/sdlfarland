"""V31 (O12): the depth key of a WALKING unit in the ORIGINAL (FS1 battle move).

Walks one unit of a served instance (serve.py, FS1 battle save) in chosen directions (real ENTER on the unit, ENTER on the target tile)
and polls the WHOLE sprite table (128 x 0x60 bytes at [0x45ee14]) as fast as the host reads guest RAM.  A battle move is not drawn by the
unit's own sprite: a separate walker sprite plays the step anims (docs/archive/verify/v18-fs1-anim-equip.md), so every sprite whose screen position
(+0x2e / +0x30), tile (+0x42 / +0x44) or sort key (+0x46) changes is logged: one JSON line per change
{t, h (handle), pos, tile, key, pri (+0x58 byte candidates kept in raw), raw}.

  python v31walk.py --inst 31 --game 1 --slot 0 --out out/v31/walk.jsonl --moves 3,0 -3,0 0,3 0,-3
"""
import argparse
import json
import os
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402
from v3drive import wait_ui  # noqa: E402

SPRTAB = {1: 0x45ee14, 2: 0x4711bc}


def settle(o, timeout=30, stable=2.0):
    modew = 0x47020c if o.game == 2 else 0x45de6c
    t0, t_ok = time.time(), None
    while time.time() - t0 < timeout:
        ok = False
        try:
            ok = bool(o.m.u16(modew)) and o.ui() == 0
        except Exception:
            pass
        if ok:
            t_ok = t_ok or time.time()
            if time.time() - t_ok >= stable:
                return True
        else:
            t_ok = None
        time.sleep(0.2)
    return False


def poll(o, t0, log, stop):
    sb = o.m.u32(SPRTAB[o.game])
    last = {}
    while not stop.is_set():
        try:
            tab = o.m.read(sb, 128 * 0x60)
        except Exception:
            continue
        t = round(time.time() - t0, 3)
        for h in range(128):
            s = tab[h * 0x60:(h + 1) * 0x60]
            if not any(s):
                continue
            pos = struct.unpack_from('<2h', s, 0x2e)
            tile = struct.unpack_from('<3h', s, 0x42)
            cur = (pos, tile, s[0x56:0x5a])
            if last.get(h) != cur:
                last[h] = cur
                log.write(json.dumps(dict(t=t, h=h + 1, pos=pos, tile=tile, raw=s.hex())) + '\n')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=31)
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('--slot', type=int, default=0)
    ap.add_argument('--out', required=True)
    ap.add_argument('--moves', nargs='+', default=['3,0', '-3,0', '0,3', '0,-3'])
    a = ap.parse_args()
    os.makedirs(os.path.dirname(a.out) or '.', exist_ok=True)
    o = Orig(a.inst, a.game)
    if not settle(o, 40, 2.0):
        print('not idle')
        return
    log = open(a.out, 'w')
    for mv in a.moves:
        dx, dy = [int(v) for v in mv.split(',')]
        x0, y0 = struct.unpack_from('<2i', o.unit(a.slot), 8)
        tx, ty = x0 + dx, y0 + dy
        for _try in range(3):
            o.cursor(x0, y0)
            time.sleep(0.8)
            o.keys('ENTER')
            if wait_ui(o, 1, 5.0):
                break
        o.cursor(tx, ty)
        time.sleep(0.3)
        t0 = time.time()
        log.write(json.dumps(dict(move=[dx, dy], frm=[x0, y0])) + '\n')
        stop = threading.Event()
        th = threading.Thread(target=poll, args=(o, t0, log, stop))
        th.start()
        o.keys('ENTER')                      # destination chosen: the unit record already holds it, the facing question is up
        time.sleep(1.0)
        o.keys('ENTER')                      # facing confirmed: the walk plays now
        for _ in range(150):
            time.sleep(0.2)
            if o.ui() == 0 and struct.unpack_from('<2i', o.unit(a.slot), 8) == (tx, ty):
                break
        time.sleep(1.5)
        stop.set()
        th.join()
        settle(o, 30, 2.0)
        print('move', mv, 'from', (x0, y0), 'now', struct.unpack_from('<2i', o.unit(a.slot), 8))
        log.flush()
        o.m.write(o.a['units'] + 0x7c * a.slot + 0x5c, bytes(8))
    log.close()
    o.close()


if __name__ == '__main__':
    main()
