"""V13: run the FS2 targeted-spell steps of v13scen.py in the ORIGINAL (served instance loaded from the injected layout save).

  python v13drive.py --inst 31 --steps out/v13/l14_steps.json --out out/v13/o14 [--only 1,3] [--probe]

The popup's WM_COMMAND (5000 + spell) is injected (v3lib.Orig.post_cmd); the guest then builds the spell's range map ([0x46290c], 21 x 21 dwords
around the caster, state-trace.md 11) and waits in UI state 3.  ENTER on a tile is accepted only when 0x4013f8 accepts it: the tile's range-map
word +2 is 1 (enemy side) / 2 (friend side) AND its map cell has attr0 == attr1 == 0 (the earlier --adapt run of v3drive.py ignored attr1, which
is why ENTER was refused).  Per step this driver therefore reads the range map and the map cells, picks a tile, moves the target (enemy dummy,
or a party member for friend spells) and the extras onto / around it by guest-memory pokes, sets the RNG words, and presses ENTER.
Output: <out>.log (SEQ lines like the port, `PLAN n {json}` with all positions placed), <out>_park.json (parking tiles of the dummy pool),
<out>.jsonl (30 Hz trace with a step key)."""
import argparse
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig as _Orig  # noqa: E402
from v3drive import seq_lines, wait_ui, sets_apply  # noqa: E402

MODEW = 0x47020c

import v3tables  # noqa: E402
MAG = {i: dict(rmin=v3tables.w(r, 0x1e), rmax=v3tables.w(r, 0x20), shape=v3tables.w(r, 0x32), side=v3tables.w(r, 0x30))
       for i, r in enumerate(v3tables.magic(2))}


class Orig(_Orig):
    """v3lib.Orig with a skip-if-zero command stub.  A busy host delivers the injected END key as typematic repeats, and every repeat posted the
    WM_COMMAND again (rebuilding the range map and zeroing the cursor words behind the driver's back).  The host therefore clears [var] as soon
    as the first command has taken effect (UI 3 / 4, or a popup).  The guest never writes into the code page (a self-modifying store crashed the
    game)."""
    def hook_install(self):
        h = self.HOOK[self.game]
        c = h['cave']
        code = bytes([0xA1]) + struct.pack('<I', h['var']) + bytes([0x85, 0xC0, 0x74, 0x11])
        code += bytes([0x6A, 0x00, 0x50, 0x68]) + struct.pack('<I', 0x111) + bytes([0xFF, 0x75, 0x08, 0xFF, 0x15]) + struct.pack('<I', h['post'])
        jmp = c + len(code)
        code += bytes([0xE9]) + struct.pack('<i', h['dflt'] - (jmp + 5))
        self.m.write(c, code)
        self.m.write(h['var'], bytes(4))
        self.m.write(h['jt'], struct.pack('<I', c))

    def post_cmd(self, cmd, want_ui=None, timeout=8.0):
        h = self.HOOK[self.game]
        self.m.write(h['var'], struct.pack('<I', cmd))
        self.d.keys('END')
        t = time.time()
        while time.time() - t < timeout:
            if not self.m.u16(MODEW) or (want_ui is not None and self.ui() == want_ui):
                break
            time.sleep(0.05)
        self.m.write(h['var'], bytes(4))


class Grid:
    """map cells of the running battle (FS2: 0x41aef6 / 0x41af39)"""
    def __init__(self, o):
        self.o = o
        self.a = o.m.u32(0x46f178)
        self.b = o.m.u32(0x46f17c)
        self.stride = self.a + self.b - 1
        self.tab = o.m.u32(0x46f120)
        self.base = o.m.u32(0x46f1a8)
        self.idxt = o.m.u32(0x46f1ac)
        self.cache = {}

    def cell(self, x, y):
        if x < 0 or y < 0 or x >= self.stride or y >= self.stride:
            return None
        k = (x, y)
        if k not in self.cache:
            k1 = self.o.m.u16(self.idxt + (y * self.stride + x) * 2) - 1      # 0x41af39
            if k1 < 0:
                return None
            p = self.base + self.o.m.u32(self.tab + k1 * 4)                  # 0x41aef6
            b = self.o.m.read(p, 4)
            h = struct.unpack_from('<h', b, 0)[0]
            self.cache[k] = (h, b[2], b[3])
        return self.cache[k]

    def free(self, x, y):
        c = self.cell(x, y)
        return c is not None and c[1] == 0 and c[2] == 0


def pick_friend(grid, base, st, magic):
    """friend-side spells: keep every party member where it is (moving party units around crashed / confused the cast sequence); pick the
    (caster, target) pair whose Manhattan distance fits the spell's range and whose target tile is free of attr0 / attr1 (0x4013f8), and as
    extras the party members closest to the target"""
    rmin, rmax = magic['rmin'], magic['rmax']
    order = [st['actor']] + [k for k in sorted(base) if k != st['actor']]
    best = None
    for ai in order:
        ax, ay = base[ai]
        for tj in sorted(base):
            if tj == ai and rmin > 0:
                continue
            tx, ty = base[tj]
            d = abs(tx - ax) + abs(ty - ay)
            if not (rmin <= d <= rmax) or not grid.free(tx, ty):
                continue
            near = sorted((abs(base[k][0] - tx) + abs(base[k][1] - ty), k) for k in base if k not in (ai, tj))
            ex = [k for dd, k in near if dd <= 2][:st['nex']]
            sc = (0 if ai == st['actor'] else 1, 0 if len(ex) == st['nex'] else 1, abs(d - st['dist']))
            if best is None or sc < best[0]:
                best = (sc, ai, tj, ex)
        if best is not None and best[0][0] == 0 and best[0][1] == 0:
            break
    return best


def settle(o, timeout=90, stable=6.5):
    """idle = UI 0 and the guest memory readable (it reads as zeros while a popup menu / dialog runs) for `stable` seconds"""
    t0, t_ok = time.time(), None
    while time.time() - t0 < timeout:
        ok = False
        try:
            ok = bool(o.m.u16(MODEW)) and o.ui() == 0 and struct.unpack_from('<H', o.unit(0), 0)[0] != 0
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


def snapb(o):
    out = {}
    for k in range(50):
        b = o.unit(k)
        if struct.unpack_from('<H', b, 0)[0]:
            out[k] = struct.unpack_from('<5h', b, 0x4c)
    return out


def units_at(o):
    out = {}
    for k in range(50):
        b = o.unit(k)
        uid = struct.unpack_from('<H', b, 0)[0]
        if not uid:
            continue
        x, y = struct.unpack_from('<2i', b, 8)
        out[k] = (x, y)
    return out


def park_tiles(o, grid, party, n=4):
    """n tiles on the map at least 14 away from the whole party, spread out"""
    px = [p for p in party.values()]
    cand = []
    for y in range(grid.stride):
        for x in range(grid.stride):
            if not grid.free(x, y):
                continue
            if min(abs(x - qx) + abs(y - qy) for qx, qy in px) < 14:
                continue
            cand.append((x, y))
    out = []
    for c in cand:
        if all(abs(c[0] - d[0]) + abs(c[1] - d[1]) >= 4 for d in out):
            out.append(c)
        if len(out) == n:
            break
    return out


RANGE_PTR = {1: 0x4509b4, 2: 0x46290c}      # FS1 = the result block base (v15drive.G nres 0x450990) + 0x24, as FS2 0x4628e8 + 0x24 (V35: checked live, farm t1 layout)


def range_map(o, game=2):
    rp = o.m.u32(RANGE_PTR[game])
    if not rp:
        return None
    w = struct.unpack('<882H', o.m.read(rp, 0x6e4))
    return {(i % 21 - 10, i // 21 - 10): (w[2 * i], w[2 * i + 1]) for i in range(441)}


def choose(o, grid, st, rm, ax, ay, occ, involved_slots, party_slots):
    """tile for the main target + extras tiles"""
    others = [occ[k] for k in party_slots if k not in involved_slots and k in occ]
    tkind, want, nex = st['tkind'], st['dist'], st['nex']
    taken = set(occ.values())
    cands = []
    for (dx, dy), (w0, fl) in rm.items():
        if fl not in (1, 2) or (dx, dy) == (0, 0):
            continue
        x, y = ax + dx, ay + dy
        if not grid.free(x, y) or (x, y) in taken:
            continue
        d = abs(dx) + abs(dy)
        near = min([abs(x - qx) + abs(y - qy) for qx, qy in others] or [99])
        cands.append((0 if near >= 4 else 1, abs(d - want), -near, dy, dx, x, y))
    cands.sort()
    for c in cands:
        x, y = c[5], c[6]
        ex = []
        if tkind == 'l':
            ddx = (x > ax) - (x < ax)
            ddy = (y > ay) - (y < ay)
            rt = abs(x - ax) + abs(y - ay)
            for r in range(1, 5):                      # the other tiles of the line (distance r from the caster), nearest to the caster first
                p = (ax + ddx * r, ay + ddy * r)
                if r != rt and len(ex) < nex and grid.free(*p) and p not in taken:
                    ex.append(p)
        else:
            for ox, oy in ((1, 0), (0, 2), (-1, 0), (0, -1), (1, 1), (2, 0), (-1, -1), (-2, 0)):
                p = (x + ox, y + oy)
                if len(ex) < nex and p != (ax, ay) and grid.free(*p) and p not in taken and p != (x, y):
                    ex.append(p)
        if len(ex) == nex:
            return (x, y), ex
    return None, []


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=31)
    ap.add_argument('--steps', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--layout', default='out/v13/l14_SAVE30.DAT')
    ap.add_argument('--only')
    ap.add_argument('--probe', action='store_true', help='print the range map / chosen tile and stop after the first step')
    a = ap.parse_args()
    steps = json.load(open(a.steps))
    only = {int(x) for x in a.only.split(',')} if a.only else None
    o = Orig(a.inst, 2, out=a.out + '.jsonl')
    o.hook_install()
    # restore baseline = the layout file (not whatever the guest holds now: earlier runs / sets may have changed it)
    d = open(a.layout, 'rb').read()
    hdr = struct.unpack_from('<I', d, 0)[0]
    o.exp0, o.base0 = {}, {}
    for k in range(50):
        b = bytearray(d[hdr + 0x7c * k: hdr + 0x7c * (k + 1)])
        if not struct.unpack_from('<H', b, 0)[0]:
            continue
        if k in steps[0]['pool']:
            struct.pack_into('<h', b, 0x34, steps[0]['pool_mgr'])
        o.exp0[k] = struct.unpack_from('<h', b, 0x2c)[0]
        o.base0[k] = bytes(b[4:6]) + bytes(b[0x24:0x26]) + bytes(b[0x28:0x2a]) + bytes(b[0x2e:0x38])
    log = open(a.out + '.log', 'a')

    def L(s):
        print(s)
        log.write(s + '\n')
        log.flush()
    t0 = time.time()
    for _ in range(40):
        s = o.last.get('s')
        if s and s['mode'] == 'script':
            o.keys('ENTER')
            time.sleep(1.2)
        elif o.idle():
            break
        else:
            time.sleep(0.5)
    if not o.wait_idle(40, 1.5):
        L('battle never became idle')
        o.close()
        return
    grid = Grid(o)
    base = {int(k): tuple(v) for k, v in steps[0]['base'].items()}
    pool = steps[0]['pool']
    parkf = a.out + '_park.json'
    if os.path.exists(parkf):
        park = [tuple(p) for p in json.load(open(parkf))]
    else:
        park = park_tiles(o, grid, base, len(pool))
        json.dump(park, open(parkf, 'w'))
    L('# park %s stride %d' % (park, grid.stride))
    party_slots = sorted(base)
    for n, st in enumerate(steps, 1):
        if only and n not in only:
            continue
        if not settle(o, 60, 2.0):
            L('step %d: not idle, aborting' % n)
            break
        o.step = 0
        o.restore()
        for k, (x, y) in base.items():
            o.uw(k, 8, x, '<i')
            o.uw(k, 0xc, y, '<i')
        for sl, (x, y) in zip(pool, park):
            o.uw(sl, 8, x, '<i')
            o.uw(sl, 0xc, y, '<i')
        time.sleep(0.3)
        ai = st['actor']
        fr = None
        if st['tkind'] == 'f':
            fr = pick_friend(grid, base, st, MAG[st['id']])
            if fr is None:
                L('step %d %s: no friend pair in range' % (n, st['name']))
                continue
            _, ai, f_main, f_ex = fr
        ax, ay = base[ai]
        o.cursor(ax, ay)
        o.keys('ENTER')
        wait_ui(o, 1, 12.0)
        if o.ui() != 1:
            L('step %d %s: unit not selected (ui %d), stopping (no ESC: it would open the context menu)' % (n, st['name'], o.ui()))
            break
        o.post_cmd(5000 + st['id'], 3)
        time.sleep(1.5)
        if not (o.m.u16(MODEW) and o.ui() == 3):
            L('step %d %s: no target mode (ui %d, readable %s)' % (n, st['name'], o.ui(), bool(o.m.u16(MODEW))))
            break
        rm = range_map(o)
        occ = units_at(o)
        if fr:
            main_slot, ex_slots = f_main, f_ex
        else:
            main_slot = pool[st.get('pool_main', 0)]
            ex_slots = [x for x in pool if x != main_slot][:st['nex']]
        involved = {main_slot, *ex_slots, ai}
        if fr:
            tile, extras = tuple(base[main_slot]), [tuple(base[k]) for k in ex_slots]
        else:
            occ_wo = {k: v for k, v in occ.items() if k not in (main_slot, *ex_slots)}
            tile, extras = choose(o, grid, st, rm, ax, ay, occ_wo, involved, party_slots)
        if tile is None:
            L('step %d %s: no tile (%d flagged)' % (n, st['name'], sum(1 for v in rm.values() if v[1])))
            break
        place = {main_slot: tile}
        for sl, p in zip(ex_slots, extras):
            place[sl] = p
        if not fr:
            for sl, (x, y) in place.items():
                o.uw(sl, 8, x, '<i')
                o.uw(sl, 0xc, y, '<i')
        sets = []
        if st['tkind'] == 'f':
            for sl in place:
                sets.append('%d:hp=10' % sl)
            if main_slot == ai:
                sets.append('%d:hp=10' % ai)
        for s_ in st['sets']:
            who, rest = s_.split(':')
            sets.append('%d:%s' % (ai if who == 'C' else main_slot if who == 'T' else ex_slots[0] if ex_slots else main_slot, rest))
        # apply: a later set of the same field wins
        sets_apply(o, sets)
        pre = o.snap()
        preb = snapb(o)
        o.step = n
        L('# step %d %s t=%.1f' % (n, st['name'], time.time() - t0))
        L('PLAN %d %s' % (n, json.dumps(dict(actor=ai, id=st['id'], tx=tile[0], ty=tile[1], place={str(k): v for k, v in place.items()},
                                              sets=sets, rng=st['rng'], flag=rm[(tile[0] - ax, tile[1] - ay)]))))
        if a.probe:
            for dy in range(-7, 8):
                L(''.join('%d' % rm.get((dx, dy), (0, 0))[1] if rm.get((dx, dy), (0, 0))[1] else '.' for dx in range(-7, 8)))
        o.cursor(tile[0], tile[1])
        o.rng_set(*st['rng'])
        o.keys('ENTER')
        t1 = time.time()
        while time.time() - t1 < 30 and o.m.u16(MODEW) and o.ui() == 3:     # the cast question can take a few seconds when the host is busy
            time.sleep(0.2)
        if not o.m.u16(MODEW):
            L('(popup open: C)')
            o.keys('C')
            time.sleep(3.0)
        elif o.ui() == 3:
            L('step %d: ENTER refused (ui 3)' % n)
        time.sleep(2.0)
        done = settle(o, 90, 6.5)
        post = o.snap()
        postb = snapb(o)
        for ln in seq_lines(n, pre, post, o.rng_get()):
            if ln.startswith('SEQ %d rng' % n):
                for k in sorted(postb):
                    if preb.get(k) != postb[k]:
                        L('SEQ %d buff slot %d %d %d %d %d %d' % ((n, k) + postb[k]))
            L(ln)
        for k in range(50):
            if k in pre and k in post and pre[k][4] != post[k][4]:
                b = o.unit(k)
                mhp, = struct.unpack_from('<h', b, 0x24)
                mmp, = struct.unpack_from('<h', b, 0x28)
                st5 = struct.unpack_from('<5h', b, 0x2e)
                L('SEQ %d stats slot %d mhp %d mmp %d str %d def %d wis %d mgr %d agr %d' % ((n, k, mhp, mmp) + st5))
        o.step = 0
        if not done:
            L('step %d: did not return to idle' % n)
            break
        if a.probe:
            break
    o.close()


if __name__ == '__main__':
    main()
