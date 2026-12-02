"""V16: the move-reach map of the ORIGINAL (FS2) for a selected unit under different states / equipment (levitate, state 11).

  python v16reach.py --inst 61 --out out/v16/o_map --mode map                  # dump the battle map (height, attr0, attr1, terrain) as json
  python v16reach.py --inst 61 --out out/v16/o_reach --cases out/v16/cases.json  # per case: place, poke, select the unit, read [0x46290c]

A case: {"name", "slot", "x", "y", "sets": ["slot:fld=val", ...], "units": {"slot": [x, y]}}.  Fields: hp mp exp lv st x y wp ar a1 a2 (equipment words +0x14..+0x1a).
Per case: restore every unit (state 0, buffs 0, moved / acted 0), move the listed units, apply the sets, cursor words := the unit's tile, real ENTER
(selects the unit: UI 1, the move range map is built), read the 21 x 21 range map around it (cell = {u16 reach value, u16 mark}, state-trace.md 11),
then ESC (right click: back to UI 0).  Writes <out>.json = {name: {"unit": [...], "rows": [[...21 values...] x 21], "marks": ...}}."""
import argparse
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402
from v3drive import wait_ui  # noqa: E402
from v13drive import Grid, settle, range_map  # noqa: E402

MODEW = 0x47020c
OFF = dict(hp=0x26, mp=0x2a, exp=0x2c, lv=0x04, st=0x10, x=0x08, y=0x0c, wp=0x14, ar=0x16, a1=0x18, a2=0x1a)


def apply_sets(o, sets):
    for s in sets:
        sl, rest = s.split(':')
        fld, val = rest.split('=')
        sl, val = int(sl), int(val)
        if fld in ('x', 'y'):
            o.uw(sl, OFF[fld], val, '<i')
        else:
            o.uw(sl, OFF[fld], val, '<H' if fld in ('lv', 'st', 'wp', 'ar', 'a1', 'a2') else '<h')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=61)
    ap.add_argument('--out', required=True)
    ap.add_argument('--mode', default='reach')
    ap.add_argument('--cases')
    ap.add_argument('--layout', default='out/v16/l14_SAVE30.DAT')
    ap.add_argument('--cancel', default='ESC', help='key that leaves the selection')
    a = ap.parse_args()
    o = Orig(a.inst, 2, out=a.out + '.jsonl')
    t0 = time.time()
    for _ in range(60):
        s = o.last.get('s')
        if s and s['mode'] == 'script':
            o.keys('ENTER')
            time.sleep(1.2)
        elif o.idle():
            break
        else:
            time.sleep(0.5)
    if not o.wait_idle(40, 1.5):
        print('battle never became idle')
        o.close()
        return
    grid = Grid(o)
    print('stride', grid.stride)
    if a.mode == 'map':
        rows = []
        for y in range(grid.stride):
            row = []
            for x in range(grid.stride):
                c = grid.cell(x, y)
                if c is None:
                    row.append(None)
                    continue
                k1 = o.m.u16(grid.idxt + (y * grid.stride + x) * 2) - 1
                p = grid.base + o.m.u32(grid.tab + k1 * 4)
                b = o.m.read(p, 6)
                row.append([c[0], b[2], b[3], b[4], b[5]])
            rows.append(row)
        json.dump(dict(stride=grid.stride, cells=rows), open(a.out + '.json', 'w'))
        print('map written')
        o.close()
        return
    cases = json.load(open(a.cases))
    # baseline restore from the layout file (HP / MP / level ... exactly like v13drive)
    d = open(a.layout, 'rb').read()
    hdr = struct.unpack_from('<I', d, 0)[0]
    o.exp0, o.base0 = {}, {}
    base = {}
    for k in range(50):
        b = bytearray(d[hdr + 0x7c * k: hdr + 0x7c * (k + 1)])
        if not struct.unpack_from('<H', b, 0)[0]:
            continue
        o.exp0[k] = struct.unpack_from('<h', b, 0x2c)[0]
        o.base0[k] = bytes(b[4:6]) + bytes(b[0x24:0x26]) + bytes(b[0x28:0x2a]) + bytes(b[0x2e:0x38])
        base[k] = (struct.unpack_from('<i', b, 8)[0], struct.unpack_from('<i', b, 0xc)[0], bytes(b[0x14:0x1c]))
    res = {}
    for ci, c in enumerate(cases):
        if not settle(o, 60, 2.0):
            print('not idle, aborting')
            break
        o.restore()
        for k, (x, y, eq) in base.items():
            o.uw(k, 8, x, '<i')
            o.uw(k, 0xc, y, '<i')
            o.m.write(o.a['units'] + 0x7c * k + 0x14, eq)
        for sl, (x, y) in c.get('units', {}).items():
            o.uw(int(sl), 8, x, '<i')
            o.uw(int(sl), 0xc, y, '<i')
        o.uw(c['slot'], 8, c['x'], '<i')
        o.uw(c['slot'], 0xc, c['y'], '<i')
        apply_sets(o, c.get('sets', []))
        time.sleep(1.0)
        for _try in range(4):          # a far cursor move scrolls the camera first: a too early ENTER is ignored
            o.cursor(c['x'], c['y'])
            time.sleep(1.0)
            o.keys('ENTER')
            if wait_ui(o, 1, 6.0):
                break
        if o.ui() != 1:
            print('case %s: unit not selected (ui %d)' % (c['name'], o.ui()))
            res[c['name']] = dict(error='ui %d' % o.ui())
            break
        time.sleep(0.3)
        rm = range_map(o)
        ub = o.unit(c['slot'])
        rows = [[rm[(dx, dy)][0] for dx in range(-10, 11)] for dy in range(-10, 11)]
        marks = [[rm[(dx, dy)][1] for dx in range(-10, 11)] for dy in range(-10, 11)]
        res[c['name']] = dict(unit=[struct.unpack_from('<H', ub, 0x10)[0], struct.unpack_from('<4H', ub, 0x14)], at=[c['x'], c['y']], rows=rows, marks=marks)
        print('case %-16s state %d reach cells %d  t=%.0f' % (c['name'], res[c['name']]['unit'][0], sum(1 for r in rows for v in r if v), time.time() - t0))
        json.dump(res, open(a.out + '.json', 'w'))
        o.keys(a.cancel)
        time.sleep(1.5)
        print('   after cancel ui', o.ui(), 'mode readable', bool(o.m.u16(MODEW)))
    json.dump(res, open(a.out + '.json', 'w'))
    o.close()


if __name__ == '__main__':
    main()
