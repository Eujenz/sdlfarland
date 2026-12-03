"""V30: FS2 loot pickup, live in the original (served instance with the v15scen / v13scen layout of FS2 event 14, see v28boot.py).

  python v30loot.py --inst N --out DIR --tag T --chest 43,23 [--item 8 | --gold 77] [--slot 10] [--unit 2] [--stay] [--fillpack] [--wait 12]

A pool dummy (slot --slot, id 8) is turned into a loot object by memory writes (mode word +0x12 = 7, state +0x10 = 0, loot item +0x1c, loot gold +0x1e,
tile +8 / +0xc: exactly what the exe leaves behind when an enemy with loot dies, FS2 0x43f208 / 0x41fff1).  Then party unit --unit is selected with the
cursor words (v16move.py), moved onto the tile (or, with --stay, ends its turn on the tile next to it) and everything the exe does is logged:
gold, the unit's pack words, the shared inventory (0x4752c0, 80 x (item, count)), the object's record, the UI word, frames (Ctrl+F5) at 1, 5 and --wait s
(is the message box still there: modal wait without a timer), and after one key press."""
import argparse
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

GOLD, INV = 0x46018c, 0x4752c0


def state(o, slot, unit):
    gold = struct.unpack('<i', o.m.read(GOLD, 4))[0]
    inv = struct.unpack('<160h', o.m.read(INV, 320))
    inv = {inv[2 * k]: inv[2 * k + 1] for k in range(80) if inv[2 * k]}
    u = o.unit(unit)
    c = o.unit(slot)
    return dict(gold=gold, inv=inv, pack=struct.unpack_from('<4h', u, 0x1c), tile=struct.unpack_from('<2i', u, 8), flags=struct.unpack_from('<2i', u, 0x5c),
                chest=dict(id=struct.unpack_from('<H', c, 0)[0], mode=struct.unpack_from('<H', c, 0x12)[0], st=struct.unpack_from('<H', c, 0x10)[0],
                           loot=struct.unpack_from('<2h', c, 0x1c), tile=struct.unpack_from('<2i', c, 8)), ui=o.ui())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--tag', required=True)
    ap.add_argument('--chest', required=True)
    ap.add_argument('--item', type=int, default=0)
    ap.add_argument('--gold', type=int, default=0)
    ap.add_argument('--slot', type=int, default=10)
    ap.add_argument('--unit', type=int, default=2)
    ap.add_argument('--stay', action='store_true', help='the unit does not move (it stands next to the object)')
    ap.add_argument('--fillpack', action='store_true')
    ap.add_argument('--wait', type=float, default=12)
    ap.add_argument('--confirm', default='ENTER')
    ap.add_argument('--avi', action='store_true', help='record the whole test with DOSBox AVI capture (Ctrl+Alt+F5); no Ctrl+F5 frames (every key ends the exe modal wait)')
    a = ap.parse_args()
    o = Orig(a.inst, 2)
    cap = os.path.join(instmod.OUT, 'inst%d' % a.inst, 'capture')
    os.makedirs(a.out, exist_ok=True)

    def shot(name):
        if a.avi:
            return
        before = set(os.listdir(cap))
        o.d.key('C+F5')
        time.sleep(1.2)
        new = sorted(set(os.listdir(cap)) - before)
        if new:
            shutil.copy(os.path.join(cap, new[-1]), os.path.join(a.out, '%s_%s.png' % (a.tag, name)))

    cx, cy = [int(v) for v in a.chest.split(',')]
    if not settle(o, 30, 2.0):
        print('not idle')
        return
    u = a.unit
    ux, uy = struct.unpack_from('<2i', o.unit(u), 8)
    # the object
    o.uw(a.slot, 0, 8, '<H')
    o.uw(a.slot, 0x10, 0, '<H')
    o.uw(a.slot, 0x12, 7, '<H')
    o.uw(a.slot, 0x1c, a.item, '<H')
    o.uw(a.slot, 0x1e, a.gold, '<H')
    o.uw(a.slot, 8, cx, '<i')
    o.uw(a.slot, 0xc, cy, '<i')
    if a.fillpack:
        for k in range(4):
            o.uw(u, 0x1c + 2 * k, 1 + k, '<H')    # four non-equipment ids would not fill the pack: ids 10 .. are weapons below
        for k in range(4):
            o.uw(u, 0x1c + 2 * k, 10 + k, '<H')
    o.uw(u, 0x5c, 0, '<i')
    o.uw(u, 0x60, 0, '<i')
    time.sleep(1.0)
    print('before', state(o, a.slot, u))
    if a.avi:
        o.d.key('C+A+F5')
        time.sleep(1.0)
        tavi = time.time()
    for _try in range(4):
        o.cursor(ux, uy)
        time.sleep(1.0)
        o.keys('ENTER')
        if wait_ui(o, 1, 6.0):
            break
    print('selected ui', o.ui())
    tx, ty = (ux, uy) if a.stay else (cx, cy)
    o.cursor(tx, ty)
    time.sleep(0.3)
    o.keys('ENTER')
    t0 = time.time()
    n = 0
    seen = set()
    while time.time() - t0 < 14:   # no further key: what does the exe do on its own (pickup before or after the facing question, modal or not)?
        r = o.readable(0.05)
        st = state(o, a.slot, u) if r else None
        key = (r, st and (st['ui'], st['gold'], tuple(sorted(st['inv'].items())), st['pack'], st['chest']['id'], st['tile']))
        if key not in seen:
            seen.add(key)
            print('  +%.2f readable %s %s' % (time.time() - t0, r, key[1]))
            shot('m%02d' % n)
            n += 1
        if st and st['ui'] == 2:
            break
        time.sleep(0.1)
    if o.readable(1) and o.ui() != 0:
        o.keys(a.confirm)
    t1 = time.time()
    t_poll = time.time()
    while time.time() - t_poll < 3.0:   # fast poll right after the confirm: is there a modal (memory reads as zeros), when does the item move
        r = o.readable(0.05)
        print('  +%.2f readable %s %s' % (time.time() - t1, r, (lambda st: (st['ui'], st['gold'], st['inv'], st['pack'], st['chest']['id']))(state(o, a.slot, u)) if r else ''))
        time.sleep(0.1)
    shot('t1')
    time.sleep(max(0, 5 - (time.time() - t1)))
    shot('t5')
    print('t=5 readable', o.readable(0.5), state(o, a.slot, u) if o.readable(0.5) else '')
    time.sleep(max(0, a.wait - (time.time() - t1)))
    shot('twait')
    print('t=%.0f readable' % a.wait, o.readable(0.5), state(o, a.slot, u) if o.readable(0.5) else '')
    tkey = time.time() - (tavi if a.avi else 0)
    o.keys('SPACE')
    print('key at +%.1f s of the recording' % tkey)
    time.sleep(1.5)
    shot('after_key')
    if not o.readable(3):
        o.keys('ENTER')
        time.sleep(1.5)
    settle(o, 15, 1.0)
    print('final', state(o, a.slot, u))
    if a.avi:
        o.d.key('C+A+F5')
        time.sleep(1.0)
    shot('final')
    o.close()


if __name__ == '__main__':
    main()
